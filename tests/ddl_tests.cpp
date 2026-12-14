#include <atomic>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>
#include <unistd.h>
#include "TestSupport.h"
#include "../src/execution_engine/DatabaseManager.h"
#include "../src/network/TCPServer.h"
#include "../src/storage/DataGenerator.h"

using TestSupport::check;
static bool ok(const std::string& r) { return r.rfind("OK\n", 0) == 0; }
static int connectTo(int port) {
  int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(port);
  inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
  if (::connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) < 0) { ::close(fd); return -1; }
  return fd;
}
static std::string ask(int fd, const std::string& q) {
  std::string r;
  if (fd < 0 || !proto::sendFrame(fd, q) || !proto::recvFrame(fd, r)) return "conexion perdida";
  return r;
}
static TCPServer::SessionFactory factory(DatabaseManager& db) {
  return [&db] {
    auto session = std::make_shared<DatabaseManager::Session>();
    return [&db, session](const std::string& sql) { return db.run(*session, sql); };
  };
}
int main() {
  char pattern[] = "/tmp/sql_ddl_XXXXXX";
  char* path = ::mkdtemp(pattern); if (!path) return 1;
  const std::string root = path;
  const std::string schema = root + "/schema.json", data = root + "/data";
  std::filesystem::copy_file("catalog/schema.json", schema);
  CatalogManager cat; if (!cat.loadFromFile(schema)) return 1;
  datagen::Sizes sizes; sizes.estudiantes = 3; sizes.cursos = 2; sizes.matriculas = 2;
  datagen::generateAll(cat, data, sizes);
  {
    DatabaseManager manager(schema, data, 2);
    TCPServer server(0, factory(manager)); server.setVerbose(false);
    int port = server.start(); std::thread serving([&] { server.serve(); });
    int a = connectTo(port), b = connectTo(port);
    check(ok(ask(a, "CREATE DATABASE universidad;")), "CREATE DATABASE valido");
    check(!ok(ask(a, "CREATE DATABASE Universidad;")), "base duplicada sin distinguir mayusculas");
    check(!ok(ask(a, "USE ausente;")), "USE base inexistente");
    check(!ok(ask(a, "CREATE DATABASE " + std::string(64, 'x') + ";")), "nombre demasiado largo");
    check(!ok(ask(a, "CREATE DATABASE a/b;")), "nombre con simbolo invalido");
    check(ok(ask(a, "USE universidad;")), "USE selecciona base");
    check(ok(ask(b, "SELECT * FROM estudiantes WHERE id = 1;")) && !ok(ask(a, "SELECT * FROM estudiantes;")), "USE independiente por cliente");
    check(ok(ask(b, "CREATE TABLE local (id INT PRIMARY KEY);")) &&
          ok(ask(b, "INSERT INTO local VALUES (42);")), "DDL en base predeterminada");
    { std::ofstream orphan(data + "/no_sobrescribir.tbl"); orphan << "datos existentes"; }
    check(!ok(ask(b, "CREATE TABLE no_sobrescribir (id INT);")), "archivo previo impide crear tabla");
    { std::ifstream orphan(data + "/no_sobrescribir.tbl"); std::string text; std::getline(orphan, text);
      check(text == "datos existentes", "CREATE TABLE no sobrescribe archivo previo"); }
    check(ok(ask(a, "CREATE TABLE alumnos (id INT PRIMARY KEY, nombre VARCHAR, edad INT);")), "CREATE TABLE valido");
    check(!ok(ask(a, "CREATE TABLE alumnos (id INT);")), "tabla duplicada");
    check(!ok(ask(a, "CREATE TABLE mala (id INT, ID VARCHAR);")), "columnas duplicadas");
    check(!ok(ask(a, "CREATE TABLE mala (id IMAGINARIO);")), "tipo invalido");
    check(!ok(ask(a, "CREATE TABLE mala (id VARCHAR PRIMARY KEY);")), "clave no INT rechazada");
    check(!ok(ask(a, "CREATE TABLE mala (id INT PRIMARY KEY, otra INT PRIMARY KEY);")), "clave compuesta rechazada");
    std::string wide = "CREATE TABLE enorme (";
    for (int i = 0; i < 129; ++i) { if (i) wide += ","; wide += "c" + std::to_string(i) + " VARCHAR"; }
    wide += ");";
    check(!ok(ask(a, wide)), "registro demasiado grande rechazado");
    check(ok(ask(a, "INSERT INTO alumnos VALUES (1, 'Ana', 22);")), "INSERT en tabla creada");
    auto r = ask(a, "SELECT * FROM alumnos WHERE id = 1;");
    check(ok(r) && r.find("Ana") != std::string::npos && r.find("Index Scan") != std::string::npos, "consulta con indice en tabla nueva");
    check(ok(ask(a, "CREATE TABLE notas (nombre VARCHAR, nota FLOAT, activo BOOLEAN);")) &&
          ok(ask(a, "INSERT INTO notas VALUES ('Eva', 18.5, TRUE);")), "tabla sin PK acepta INSERT");
    r = ask(a, "SELECT * FROM notas WHERE nota = 18.5;");
    check(ok(r) && r.find("Eva") != std::string::npos && r.find("Seq Scan") != std::string::npos, "tabla sin indice usa Seq Scan");
    check(ok(ask(b, "CREATE DATABASE otra;")) && ok(ask(b, "USE otra;")) &&
          ok(ask(b, "CREATE TABLE alumnos (id INT PRIMARY KEY, nombre VARCHAR, edad INT);")) &&
          ok(ask(b, "INSERT INTO alumnos VALUES (1, 'Otra', 30);")), "mismo nombre de tabla en otra base");
    check(ask(a, "SELECT * FROM alumnos WHERE id = 1;").find("Ana") != std::string::npos &&
          ask(b, "SELECT * FROM alumnos WHERE id = 1;").find("Otra") != std::string::npos, "datos aislados entre bases");
    std::atomic<int> createOK{0}, insertErrors{0};
    std::vector<std::thread> clients;
    for (int t = 0; t < 2; ++t) clients.emplace_back([&, t] {
      int fd = connectTo(port);
      if (!ok(ask(fd, "USE universidad;"))) ++insertErrors;
      if (ok(ask(fd, "CREATE TABLE carrera (id INT PRIMARY KEY, nombre VARCHAR);"))) ++createOK;
      ::close(fd);
    });
    for (auto& t : clients) t.join(); clients.clear();
    check(createOK == 1 && insertErrors == 0, "creacion concurrente de una misma tabla");
    for (int t = 0; t < 2; ++t) clients.emplace_back([&, t] {
      int fd = connectTo(port);
      if (!ok(ask(fd, "USE universidad;"))) ++insertErrors;
      for (int i = 0; i < 20; ++i) {
        auto sql = "INSERT INTO carrera VALUES (" + std::to_string(t*20+i) + ", 'x');";
        if (!ok(ask(fd, sql))) ++insertErrors;
      }
      ::close(fd);
    });
    for (auto& t : clients) t.join();
    check(insertErrors == 0 && ask(a, "SELECT * FROM carrera;").find("40 fila(s)") != std::string::npos,
          "inserciones concurrentes sobre tabla creada");
    ::close(a); ::close(b); server.stop(); serving.join();
  }
  {
    DatabaseManager manager(schema, data, 2);
    TCPServer server(0, factory(manager)); server.setVerbose(false);
    int port = server.start(); std::thread serving([&] { server.serve(); });
    int fd = connectTo(port);
    check(ask(fd, "SELECT * FROM local WHERE id = 42;").find("42") != std::string::npos,
          "tabla en catalogo predeterminado persiste");
    check(ok(ask(fd, "USE universidad;")) && ask(fd, "SELECT * FROM alumnos WHERE id = 1;").find("Ana") != std::string::npos &&
          ask(fd, "SELECT * FROM carrera;").find("40 fila(s)") != std::string::npos,
          "base, tabla y registros persisten tras reiniciar servidor");
    check(ok(ask(fd, "USE otra;")) && ask(fd, "SELECT * FROM alumnos WHERE id = 1;").find("Otra") != std::string::npos,
          "segunda base persiste tras reinicio");
    ::close(fd); server.stop(); serving.join();
  }
  std::filesystem::remove_all(root);
  TestSupport::summary();
  return TestSupport::failed == 0 ? 0 : 1;
}
