#include <atomic>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>
#include <unistd.h>
#include "TestSupport.h"
#include "../src/execution_engine/QueryService.h"
#include "../src/network/TCPServer.h"
#include "../src/storage/DataGenerator.h"

using TestSupport::check;
static bool ok(const std::string& s) { return s.rfind("OK\n", 0) == 0; }
static std::string sql(int id) {
  return "INSERT INTO estudiantes VALUES (" + std::to_string(id) + ", 'Ana', 22, 18.5, TRUE);";
}
static int connectTo(int port) {
  int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in addr{}; addr.sin_family = AF_INET; addr.sin_port = htons(port);
  inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
  if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) { ::close(fd); return -1; }
  return fd;
}
static std::string ask(int fd, const std::string& q) {
  std::string out;
  if (fd < 0 || !proto::sendFrame(fd, q) || !proto::recvFrame(fd, out)) return "conexion perdida";
  return out;
}
int main() {
  char templ[] = "/tmp/sql_insert_XXXXXX";
  char* made = mkdtemp(templ);
  if (!made) return 1;
  std::string dir = made;
  CatalogManager cat; if (!cat.loadFromFile("catalog/schema.json")) return 1;
  datagen::Sizes sizes; sizes.estudiantes = 3; sizes.cursos = 2; sizes.matriculas = 2;
  datagen::generateAll(cat, dir, sizes);
  {
    QueryService svc("catalog/schema.json", dir, 2);
    svc.warmUp({"estudiantes"});
    auto original = svc.run("SELECT * FROM estudiantes WHERE id = 1;");
    check(ok(svc.run(sql(4))), "INSERT valido");
    check(ok(svc.run("INSERT INTO estudiantes (nombre, id, activo, promedio, edad) VALUES ('Claudia', 5, TRUE, 17.5, 23);")), "INSERT con columnas reordenadas");
    check(!ok(svc.run("INSERT INTO ausente VALUES (1);")), "tabla inexistente");
    check(!ok(svc.run("INSERT INTO estudiantes VALUES (7);")), "cantidad incorrecta");
    check(!ok(svc.run("INSERT INTO estudiantes (id, nombre, edad, promedio, z) VALUES (7, 'x', 22, 1.0, TRUE);")), "columna inexistente");
    check(!ok(svc.run("INSERT INTO estudiantes VALUES (7, 'x', 22, 1.0, #);")), "error lexico conservado");
    check(!ok(svc.run("INSERT INTO estudiantes VALUES (7, 'x', 22, 1.0, TRUE;")), "error sintactico conservado");
    check(!ok(svc.run("INSERT INTO estudiantes VALUES (6, 'x', 'edad', 1.0, TRUE);")), "tipo incompatible");
    check(!ok(svc.run("INSERT INTO estudiantes VALUES (2147483648, 'x', 22, 1.0, TRUE);")), "INT fuera de rango");
    check(!ok(svc.run("INSERT INTO estudiantes VALUES (6, '12345678901234567890123456789012', 22, 1.0, TRUE);")), "VARCHAR demasiado largo");
    check(!ok(svc.run("INSERT INTO estudiantes (id,id,edad,promedio,activo) VALUES (6,7,22,1.0,TRUE);")), "columna duplicada");
    check(!ok(svc.run(sql(4))), "clave duplicada con indice");
    svc.setUseIndexes(false);
    check(!ok(svc.run(sql(4))), "clave duplicada con Seq Scan forzado");
    svc.setUseIndexes(true);
    check(svc.run("SELECT * FROM estudiantes WHERE id = 1;").substr(0, original.find(" fila(s)")) == original.substr(0, original.find(" fila(s)")), "registro anterior conservado");
    // t=2, raiz inicialmente llena con tres claves: la primera insercion causa split.
    bool inserts = true;
    for (int i = 6; i < 36; ++i) inserts &= ok(svc.run(sql(i)));
    auto indexed = svc.run("SELECT * FROM estudiantes WHERE id = 35;");
    check(svc.indexStats("estudiantes").splits > 0, "INSERT produce split B+");
    check(inserts && indexed.find("Index Scan") != std::string::npos && indexed.find("| 35 ") != std::string::npos, "inserciones tras split B+ y busqueda indexada");
    svc.setUseIndexes(false);
    auto sequential = svc.run("SELECT * FROM estudiantes WHERE id = 35;");
    auto tableOnly = [](const std::string& s) { auto p = s.find("1 fila(s)"); return s.substr(0, p); };
    check(tableOnly(indexed) == tableOnly(sequential), "Index Scan y Seq Scan equivalentes");
    svc.setUseIndexes(true);
    TCPServer server(0, [&svc](const std::string& q) { return svc.run(q); });
    server.setVerbose(false); int port = server.start();
    std::thread serving([&] { server.serve(); });
    std::atomic<int> successes{0}, failures{0}, readFailures{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < 2; ++t) threads.emplace_back([&, t] {
      int fd = connectTo(port);
      for (int i = 0; i < 20; ++i) if (!ok(ask(fd, sql(100 + t * 20 + i)))) ++failures;
      if (ok(ask(fd, sql(500)))) ++successes;
      ::close(fd);
    });
    threads.emplace_back([&] {
      int fd = connectTo(port);
      for (int i = 0; i < 40; ++i) {
        auto r = ask(fd, "SELECT * FROM estudiantes WHERE id = 1;");
        if (!ok(r) || r.find("1 fila(s)") == std::string::npos) ++readFailures;
      }
      ::close(fd);
    });
    for (auto& t : threads) t.join();
    check(failures == 0, "dos clientes TCP insertan claves diferentes");
    check(successes == 1, "dos clientes compiten por la misma clave: solo uno gana");
    check(readFailures == 0, "lecturas TCP mientras se insertan registros");
    server.stop(); serving.join();
  }
  {
    QueryService reopened("catalog/schema.json", dir, 2);
    auto r = reopened.run("SELECT * FROM estudiantes WHERE id = 500;");
    check(ok(r) && r.find("1 fila(s)") != std::string::npos && r.find("Index Scan") != std::string::npos, "persistencia y reconstruccion del indice al recrear servicio");
    // Simula un marcador dejado por una operacion incompleta.
    std::ofstream(dir + "/estudiantes.tbl.invalid") << "incompleto";
    check(!ok(reopened.run("SELECT * FROM estudiantes;")) && !ok(reopened.run(sql(999))), "marcador bloquea lecturas y escrituras");
  }
  std::filesystem::remove_all(dir);
  TestSupport::summary();
  return TestSupport::failed == 0 ? 0 : 1;
}
