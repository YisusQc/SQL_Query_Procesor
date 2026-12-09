#ifndef TCP_SERVER_H
#define TCP_SERVER_H

#include <netinet/in.h>

#include <atomic>
#include <csignal>
#include <functional>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <thread>

#include "Protocol.h"

// Un std::thread por cliente. El handler corre en el hilo del cliente.
class TCPServer {
public:
  using Handler = std::function<std::string(const std::string&)>;

  TCPServer(int port, Handler h) : port_(port), handler_(std::move(h)) {}

  void run() {
    std::signal(SIGPIPE, SIG_IGN);
    int listenFd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listenFd < 0) throw std::runtime_error("socket() fallo");
    int opt = 1;
    setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(static_cast<uint16_t>(port_));
    if (::bind(listenFd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0)
      throw std::runtime_error("bind() fallo (puerto ocupado?)");
    if (::listen(listenFd, 64) < 0) throw std::runtime_error("listen() fallo");
    log("escuchando en puerto " + std::to_string(port_));

    while (true) {
      int fd = ::accept(listenFd, nullptr, nullptr);
      if (fd < 0) continue;
      proto::noSigPipe(fd);
      int id = ++nextId_;
      std::thread(&TCPServer::session, this, fd, id).detach();
    }
  }

private:
  void log(const std::string& s) {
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
  }

  int port_;
  Handler handler_;
  std::atomic<int> nextId_{0};
  std::mutex logMtx_;
};

#endif
