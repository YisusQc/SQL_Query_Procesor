// Uso: ./db_client [ip=127.0.0.1] [puerto=5432]
#include <netinet/in.h>

#include <chrono>
#include <csignal>
#include <iostream>

#include "../network/Protocol.h"

#define GREEN_COLOR "\033[32m"
#define RESET_COLOR "\033[0m"

int main(int argc, char* argv[]) {
  std::string ip = argc > 1 ? argv[1] : "127.0.0.1";
  int port = argc > 2 ? std::stoi(argv[2]) : 5432;

  std::signal(SIGPIPE, SIG_IGN);
  int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  proto::tune(fd);
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(static_cast<uint16_t>(port));
  if (inet_pton(AF_INET, ip.c_str(), &addr.sin_addr) <= 0 ||
      ::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
    std::cerr << "No se pudo conectar a " << ip << ":" << port << "\n";
    return 1;
  }
  std::cout << "Conectado. Consultas terminadas en ';' (exit; para salir)\n";

  std::string buffer, line;
  while (true) {
    std::cout << GREEN_COLOR << (buffer.empty() ? "sql> " : "  -> ") << RESET_COLOR << std::flush;
    if (!std::getline(std::cin, line)) break;
    buffer += line + "\n";
    if (buffer.find(';') == std::string::npos) continue;
    if (buffer.find("exit;") != std::string::npos) break;

    auto t0 = std::chrono::steady_clock::now();
    std::string resp;
    if (!proto::sendFrame(fd, buffer) || !proto::recvFrame(fd, resp)) {
      std::cerr << "Conexion perdida con el servidor.\n";
      break;
    }
    double ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - t0).count();
    buffer.clear();

    auto nl = resp.find('\n');
    std::string status = resp.substr(0, nl);
    std::string body = nl == std::string::npos ? "" : resp.substr(nl + 1);
    if (status == "OK") std::cout << body;
    else                std::cout << "[ERROR]\n" << body << "\n";
    std::cout << "Tiempo de respuesta (ida y vuelta): " << ms << " ms\n";
  }
  ::close(fd);
  return 0;
}
