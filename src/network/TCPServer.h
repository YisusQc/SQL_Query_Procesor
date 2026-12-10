#ifndef TCP_SERVER_H
#define TCP_SERVER_H

#include <arpa/inet.h>
#include <netinet/in.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <functional>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <thread>

#include "Protocol.h"

// Servidor TCP concurrente: un std::thread por cliente conectado.
//
// El handler recibe una sentencia SQL y devuelve la respuesta completa
// ("OK\n..." o "ERROR\n..."); se ejecuta en el hilo del cliente. Cada sesion
// esta aislada: una excepcion, una trama invalida o una desconexion abrupta
// solo terminan ESA sesion (se cierra su socket y termina su hilo); el resto de
// clientes y el servidor siguen funcionando.
class TCPServer {
public:
  using Handler = std::function<std::string(const std::string&)>;

  TCPServer(int port, Handler h) : port_(port), handler_(std::move(h)) {}
  ~TCPServer() { stop(); }
  TCPServer(const TCPServer&) = delete;
  TCPServer& operator=(const TCPServer&) = delete;

  void setVerbose(bool v) { verbose_ = v; }

  // Abre el socket de escucha. Devuelve el puerto real (util cuando port = 0).
  int start() {
    std::signal(SIGPIPE, SIG_IGN);
    listenFd_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listenFd_ < 0) throw std::runtime_error("socket() fallo");
    int opt = 1;
    setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(static_cast<uint16_t>(port_));
    if (::bind(listenFd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0)
      throw std::runtime_error("bind() fallo (puerto ocupado?)");
    if (::listen(listenFd_, 64) < 0) throw std::runtime_error("listen() fallo");

    socklen_t len = sizeof(addr);
    getsockname(listenFd_, reinterpret_cast<sockaddr*>(&addr), &len);
    port_ = ntohs(addr.sin_port);
    log("escuchando en puerto " + std::to_string(port_));
    return port_;
  }

  // Bucle de aceptacion: bloquea hasta que otro hilo llama a stop().
  void serve() {
    while (!stopping_) {
      int fd = ::accept(listenFd_, nullptr, nullptr);
      if (stopping_) { if (fd >= 0) ::close(fd); break; }
      if (fd < 0) continue;
      proto::tune(fd);
      int id = ++nextId_;
      ++active_;
      std::thread(&TCPServer::session, this, fd, id).detach();
    }
    if (listenFd_ >= 0) { ::close(listenFd_); listenFd_ = -1; }
  }

  void run() { start(); serve(); }

  // Detiene el servidor: deja de aceptar y espera (max. 5 s) a que terminen las sesiones.
  void stop() {
    if (listenFd_ < 0 && active_ == 0) return;
    if (!stopping_.exchange(true) && listenFd_ >= 0) {
      int wake = ::socket(AF_INET, SOCK_STREAM, 0);   // conexion ficticia para despertar accept()
      sockaddr_in addr{};
      addr.sin_family = AF_INET;
      addr.sin_port = htons(static_cast<uint16_t>(port_));
      inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
      ::connect(wake, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
      ::close(wake);
    }
    for (int i = 0; i < 500 && active_ > 0; ++i)
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }

  int port() const { return port_; }
  int activeSessions() const { return active_; }

private:
  void log(const std::string& s) {
    if (!verbose_) return;
    std::lock_guard<std::mutex> lk(logMtx_);   // evita mezclar lineas de log
    std::cout << "[server] " << s << std::endl;
  }

  void session(int fd, int id) {
    log("cliente " + std::to_string(id) + " conectado");
    std::string sql;
    while (proto::recvFrame(fd, sql)) {
      std::string resp;
      try {
        resp = handler_(sql);
      } catch (const std::exception& e) {          // aislamiento de fallos por sesion
        resp = std::string("ERROR\n") + e.what();
      } catch (...) {
        resp = "ERROR\nerror interno";
      }
      if (!proto::sendFrame(fd, resp)) break;      // cliente caido
    }
    ::close(fd);                                   // libera el recurso del hilo
    log("cliente " + std::to_string(id) + " desconectado");
    --active_;                                     // siempre lo ultimo que toca el hilo
  }

  int port_;
  int listenFd_ = -1;
  Handler handler_;
  bool verbose_ = true;
  std::atomic<bool> stopping_{false};
  std::atomic<int> nextId_{0};
  std::atomic<int> active_{0};
  std::mutex logMtx_;
};

#endif
