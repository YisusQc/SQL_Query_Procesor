// Pruebas de red: protocolo, lectura fragmentada, desconexiones abruptas,
// aislamiento de errores y exactitud con varios clientes simultaneos.
// Se ejecuta desde la raiz del repo (usa catalog/schema.json).
#include <netinet/tcp.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <sstream>
#include <thread>
#include <vector>

#include "TestSupport.h"
#include "../src/execution_engine/QueryService.h"
#include "../src/network/TCPServer.h"
#include "../src/storage/DataGenerator.h"

using TestSupport::check;

static int connectTo(int port) {
  int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(static_cast<uint16_t>(port));
  inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
  if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) { ::close(fd); return -1; }
  proto::tune(fd);
  return fd;
}

static std::string ask(int fd, const std::string& sql) {
  std::string resp;
  if (!proto::sendFrame(fd, sql) || !proto::recvFrame(fd, resp)) return "<<conexion perdida>>";
  return resp;
}

// Quita las dos ultimas lineas (tiempo y metodo de acceso/paginas), que cambian
// entre ejecuciones, y deja la tabla completa con todos sus valores.
static std::string body(const std::string& resp) {
  if (resp.rfind("OK\n", 0) != 0) return resp;
  std::vector<std::string> lines;
  std::istringstream is(resp);
  for (std::string l; std::getline(is, l);) lines.push_back(l);
  std::string out;
  for (std::size_t i = 0; i + 2 < lines.size(); ++i) out += lines[i] + "\n";
  return out;
}

static bool waitFor(const std::function<bool()>& cond, int ms = 3000) {
  for (int i = 0; i < ms / 10; ++i) {
    if (cond()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return cond();
}

int main() {
  std::string dir = (std::filesystem::temp_directory_path() / "network_test_data").string();
  CatalogManager cat;
  if (!cat.loadFromFile("catalog/schema.json")) { std::cerr << "no se pudo cargar el catalogo\n"; return 1; }
  datagen::generateAll(cat, dir);

  QueryService svc("catalog/schema.json", dir, 8);
  svc.warmUp({"estudiantes", "cursos", "matriculas"});

  TCPServer server(0, [&svc](const std::string& sql) { return svc.run(sql); });
  server.setVerbose(false);
  const int port = server.start();
  std::thread serverThread([&] { server.serve(); });

  // ---- 1. Consulta basica y formato de la respuesta
  {
    int fd = connectTo(port);
    check(fd >= 0, "el cliente se conecta al servidor");
    std::string r = ask(fd, "SELECT id, nombre FROM cursos WHERE id <= 3;");
    check(r.rfind("OK\n", 0) == 0 && r.find("3 fila(s) recuperada(s)") != std::string::npos,
          "respuesta OK con tabla, total de filas y tiempo");
    check(r.find("Acceso: Index Scan") != std::string::npos, "la respuesta informa el metodo de acceso");
    ::close(fd);
  }

  // ---- 2. Lectura fragmentada: cabecera y cuerpo llegan en pedacitos
  {
    const std::string sql = "SELECT id, edad FROM estudiantes WHERE id >= 10 AND id <= 14;";
    const std::string expected = body(svc.run(sql));
    int fd = connectTo(port);
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));   // un send() = un segmento
    uint32_t len = htonl(static_cast<uint32_t>(sql.size()));
    const char* hdr = reinterpret_cast<const char*>(&len);
    for (int i = 0; i < 4; ++i) {                                   // cabecera byte a byte
      proto::sendAll(fd, hdr + i, 1);
      std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    for (std::size_t i = 0; i < sql.size(); i += 5) {               // cuerpo de 5 en 5 bytes
      proto::sendAll(fd, sql.data() + i, std::min<std::size_t>(5, sql.size() - i));
      std::this_thread::sleep_for(std::chrono::milliseconds(3));
    }
    std::string resp;
    check(proto::recvFrame(fd, resp) && body(resp) == expected,
          "peticion recibida en fragmentos (1 y 5 bytes) -> respuesta exacta");

    // dos tramas pegadas en un solo send(): se atienden ambas por separado
    const std::string a = "SELECT id FROM cursos WHERE id = 1;", b = "SELECT id FROM cursos WHERE id = 2;";
    std::string both;
    for (auto* q : {&a, &b}) {
      uint32_t l = htonl(static_cast<uint32_t>(q->size()));
      both.append(reinterpret_cast<char*>(&l), 4);
      both += *q;
    }
    proto::sendAll(fd, both.data(), both.size());
    std::string r1, r2;
    bool ok = proto::recvFrame(fd, r1) && proto::recvFrame(fd, r2);
    check(ok && body(r1) == body(svc.run(a)) && body(r2) == body(svc.run(b)),
          "dos tramas en un mismo paquete se responden en orden y sin mezclarse");
    ::close(fd);
  }

  // ---- 3. Respuesta grande (varios paquetes TCP): SELECT * de 10000 filas
  {
    int fd = connectTo(port);
    std::string r = ask(fd, "SELECT * FROM matriculas;");
    check(r.find("10000 fila(s) recuperada(s)") != std::string::npos && body(r) == body(svc.run("SELECT * FROM matriculas;")),
          "respuesta de 10000 filas (cientos de KB) llega completa y exacta");
    ::close(fd);
  }

  // ---- 4. Consultas sin coincidencias y errores: la conexion sigue viva
  {
    int fd = connectTo(port);
    std::string r0 = ask(fd, "SELECT * FROM estudiantes WHERE edad > 100;");
    check(r0.rfind("OK\n", 0) == 0 && r0.find("0 fila(s) recuperada(s)") != std::string::npos, "0 filas -> OK, sin error");
    std::string e1 = ask(fd, "SELECT * FROM estudiantes WHERE id = #;");
    check(e1.rfind("ERROR\n", 0) == 0 && e1.find("ERROR LEXICO") != std::string::npos, "error lexico -> ERROR");
    std::string e2 = ask(fd, "SELEC * FROM estudiantes;");
    check(e2.rfind("ERROR\n", 0) == 0 && e2.find("ERROR SINTACTICO") != std::string::npos, "error sintactico -> ERROR");
    std::string e3 = ask(fd, "SELECT zzz FROM estudiantes;");
    check(e3.rfind("ERROR\n", 0) == 0 && e3.find("ERROR SEMANTICO") != std::string::npos, "error semantico -> ERROR");
    std::string e4 = ask(fd, "");
    check(e4.rfind("ERROR\n", 0) == 0, "trama vacia -> ERROR sin cortar la conexion");
    std::string ok = ask(fd, "SELECT id FROM cursos WHERE id = 5;");
    check(ok.rfind("OK\n", 0) == 0 && ok.find("1 fila(s)") != std::string::npos,
          "la misma conexion sigue funcionando tras 0 filas y 4 errores");
    ::close(fd);
  }

  // ---- 5. Desconexiones abruptas: el servidor y los demas clientes siguen
  {
    int survivor = connectTo(port);       // cliente que debe seguir funcionando
    check(ask(survivor, "SELECT id FROM cursos WHERE id = 1;").rfind("OK", 0) == 0, "cliente testigo conectado");
    // Linea base: solo el testigo. Se espera a que terminen de cerrarse las sesiones
    // de las pruebas anteriores (su hilo puede tardar unos ms en liberar el recurso).
    check(waitFor([&] { return server.activeSessions() == 1; }), "linea base: solo el cliente testigo esta activo");

    int c1 = connectTo(port);             // (a) cierra con la trama a medias
    uint32_t len = htonl(100);
    proto::sendAll(c1, reinterpret_cast<char*>(&len), 4);
    proto::sendAll(c1, "SELECT", 6);
    ::close(c1);

    int c2 = connectTo(port);             // (b) envia consulta grande y cierra sin leer
    proto::sendFrame(c2, "SELECT * FROM matriculas;");
    ::close(c2);

    int c3 = connectTo(port);             // (c) cierre forzado con RST (como Ctrl+C / kill -9)
    proto::sendFrame(c3, "SELECT * FROM estudiantes;");
    linger lg{1, 0};
    setsockopt(c3, SOL_SOCKET, SO_LINGER, &lg, sizeof(lg));
    ::close(c3);

    int c4 = connectTo(port);             // (d) longitud absurda (4 GB): se rechaza esa conexion
    uint32_t huge = htonl(0xFFFFFFF0u);
    proto::sendAll(c4, reinterpret_cast<char*>(&huge), 4);
    std::string dummy;
    check(!proto::recvFrame(c4, dummy), "trama con longitud absurda: el servidor corta solo esa conexion");
    ::close(c4);

    check(waitFor([&] { return server.activeSessions() == 1; }),
          "las sesiones abruptas se cierran y liberan su hilo");
    check(ask(survivor, "SELECT id FROM cursos WHERE id = 2;").rfind("OK\n", 0) == 0,
          "el cliente testigo sigue operando tras 4 desconexiones abruptas");
    int fresh = connectTo(port);
    check(fresh >= 0 && ask(fresh, "SELECT id FROM cursos WHERE id = 3;").rfind("OK\n", 0) == 0,
          "el servidor acepta clientes nuevos tras las desconexiones");
    ::close(fresh);
    ::close(survivor);
  }

  // ---- 6. Exactitud con 8 clientes simultaneos (misma tabla, consultas distintas)
  {
    const int CLIENTS = 8, ROUNDS = 25;
    std::atomic<int> wrong{0};
    std::vector<std::thread> threads;
    for (int c = 0; c < CLIENTS; ++c) {
      threads.emplace_back([&, c] {
        int fd = connectTo(port);
        if (fd < 0) { ++wrong; return; }
        for (int i = 0; i < ROUNDS; ++i) {
          const int lo = 1 + c * 500 + i * 7;
          std::string sql;
          switch (i % 5) {
            case 0: sql = "SELECT id, nombre, edad FROM estudiantes WHERE id >= " + std::to_string(lo) +
                          " AND id <= " + std::to_string(lo + 20) + ";"; break;
            case 1: sql = "SELECT nombre, promedio FROM estudiantes WHERE edad = " + std::to_string(16 + (c + i) % 25) + ";"; break;
            case 2: sql = "SELECT * FROM cursos WHERE id = " + std::to_string(1 + (c * 97 + i) % 1000) + ";"; break;
            case 3: sql = "SELECT id FROM matriculas WHERE aprobada = true AND nota >= " + std::to_string(15 + c % 5) + ".5;"; break;
            default: sql = "SELECT id FROM estudiantes WHERE id = " + std::to_string(c * 100000) + ";"; break;   // 0 filas
          }
          if (i % 9 == 8) sql = "SELEC basura " + std::to_string(c) + ";";                                       // error
          if (body(ask(fd, sql)) != body(svc.run(sql))) ++wrong;   // comparacion de TODO el contenido
        }
        ::close(fd);
      });
    }
    for (auto& t : threads) t.join();
    check(wrong == 0, "8 clientes x 25 consultas simultaneas: cada tabla devuelta es identica a la esperada");
  }

  // ---- 7. Apagado limpio
  check(waitFor([&] { return server.activeSessions() == 0; }), "al desconectarse todos, no quedan hilos activos");
  int idle = connectTo(port);
  check(idle >= 0 && waitFor([&] { return server.activeSessions() == 1; }),
        "cliente inactivo conectado antes de stop");
  server.stop();
  serverThread.join();
  std::string idleResponse;
  check(!proto::recvFrame(idle, idleResponse) && server.activeSessions() == 0,
        "stop cierra el cliente inactivo y espera su hilo");
  ::close(idle);

  std::filesystem::remove_all(dir);
  TestSupport::summary();
  return TestSupport::failed == 0 ? 0 : 1;
}
