#ifndef PROTOCOL_H
#define PROTOCOL_H

// Trama: [4 bytes longitud, big-endian][payload]
// Respuesta: 1a linea "OK" o "ERROR"; el resto es el cuerpo.

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdint>
#include <string>

// macOS no define MSG_NOSIGNAL: se usa SO_NOSIGPIPE en el socket (ver noSigPipe).
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

namespace proto {

// Evita que escribir en un socket cerrado mate el proceso con SIGPIPE (macOS/BSD).
inline void noSigPipe(int fd) {
#ifdef SO_NOSIGPIPE
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#else
  (void)fd;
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

inline bool sendFrame(int fd, const std::string& msg) {
  uint32_t len = htonl(static_cast<uint32_t>(msg.size()));
  return sendAll(fd, reinterpret_cast<const char*>(&len), 4) &&
         sendAll(fd, msg.data(), msg.size());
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
