#ifndef PROTOCOL_H
#define PROTOCOL_H

// Trama: [4 bytes longitud, big-endian][payload]
// Respuesta: 1a linea "OK" o "ERROR"; el resto es el cuerpo.

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdint>
#include <cstring>
#include <string>

// macOS no define MSG_NOSIGNAL: se usa SO_NOSIGPIPE en el socket (ver tune).
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

namespace proto {

// Ajustes de cada socket:
//  - TCP_NODELAY: sin retardo de Nagle, para que una respuesta corta no espere ~40 ms.
//  - SO_NOSIGPIPE (macOS/BSD): escribir en un socket cerrado no mata el proceso con SIGPIPE.
inline void tune(int fd) {
  int one = 1;
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
#ifdef SO_NOSIGPIPE
  setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
}

inline bool sendAll(int fd, const char* data, std::size_t n) {
  std::size_t sent = 0;
  while (sent < n) {
    ssize_t r = ::send(fd, data + sent, n - sent, MSG_NOSIGNAL);
    if (r <= 0) return false;
    sent += static_cast<std::size_t>(r);
  }
  return true;
}

// Bucle de recv: soporta lecturas fragmentadas.
inline bool recvAll(int fd, char* data, std::size_t n) {
  std::size_t got = 0;
  while (got < n) {
    ssize_t r = ::recv(fd, data + got, n - got, 0);
    if (r <= 0) return false;   // 0 = desconexion, <0 = error
    got += static_cast<std::size_t>(r);
  }
  return true;
}

// La cabecera y el cuerpo se envian en UN solo send(): dos envios separados
// disparan la interaccion Nagle + ACK retardado y anaden decenas de ms.
inline bool sendFrame(int fd, const std::string& msg) {
  std::string frame(4 + msg.size(), '\0');
  uint32_t len = htonl(static_cast<uint32_t>(msg.size()));
  std::memcpy(&frame[0], &len, 4);
  std::memcpy(&frame[4], msg.data(), msg.size());
  return sendAll(fd, frame.data(), frame.size());
}

inline bool recvFrame(int fd, std::string& out) {
  uint32_t len = 0;
  if (!recvAll(fd, reinterpret_cast<char*>(&len), 4)) return false;
  len = ntohl(len);
  if (len > 16u * 1024 * 1024) return false;
  out.assign(len, '\0');
  return len == 0 || recvAll(fd, &out[0], len);
}

}  // namespace proto

#endif
