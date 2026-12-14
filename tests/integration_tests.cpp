// Pruebas de integracion: pipeline completo + indice + concurrencia.
// Se ejecuta desde la raiz del repo (usa catalog/schema.json).
#include <atomic>
#include <filesystem>
#include <sstream>
#include <thread>
#include <vector>

#include "TestSupport.h"
#include "../src/execution_engine/QueryService.h"
#include "../src/storage/DataGenerator.h"

using TestSupport::check;

struct Parsed {
  bool ok = false;
  std::size_t rows = 0;
  std::string body, access;
};

static Parsed parse(const std::string& resp) {
  Parsed p;
  p.ok = resp.rfind("OK\n", 0) == 0;
  if (!p.ok) { p.body = resp; return p; }
  std::vector<std::string> lines;
  std::istringstream is(resp.substr(3));
  for (std::string l; std::getline(is, l);) lines.push_back(l);
  p.access = lines.back();
  p.rows = std::stoul(lines[lines.size() - 2]);
  for (std::size_t i = 0; i + 2 < lines.size(); ++i) p.body += lines[i] + "\n";
  return p;
}

int main() {
  std::string dir = (std::filesystem::temp_directory_path() / "integration_data").string();
  CatalogManager cat;
  if (!cat.loadFromFile("catalog/schema.json")) { std::cerr << "no se pudo cargar el catalogo\n"; return 1; }
  datagen::Sizes sz;                       // 5000 / 1000 / 10000
  datagen::generateAll(cat, dir, sz);

  QueryService svc("catalog/schema.json", dir, 4);   // t=4: arbol de varios niveles
  svc.warmUp({"estudiantes", "cursos", "matriculas"});

  // 1. Index Scan == Seq Scan en los mismos filtros
  const std::vector<std::string> queries = {
    "SELECT * FROM estudiantes WHERE id = 77;",
    "SELECT id, nombre FROM estudiantes WHERE id >= 100 AND id <= 199;",
    "SELECT * FROM estudiantes WHERE id > 4990;",
    "SELECT * FROM estudiantes WHERE id < 10;",
    "SELECT id, edad FROM estudiantes WHERE id > 100 AND id < 300 AND edad >= 30;",
    "SELECT * FROM estudiantes WHERE id = 3 AND id = 4;",
    "SELECT * FROM estudiantes WHERE id > 200 AND id < 100;",
    "SELECT * FROM estudiantes WHERE id = 999999;",
    "SELECT * FROM cursos WHERE id = 500;",
    "SELECT nota FROM matriculas WHERE id >= 9990 AND aprobada = true;",
    "SELECT * FROM estudiantes WHERE id <= 5 OR id = 4000;",
  };
  bool same = true;
  for (auto& q : queries) {
    svc.setUseIndexes(true);  Parsed a = parse(svc.run(q));
    svc.setUseIndexes(false); Parsed b = parse(svc.run(q));
    bool eq = a.ok && b.ok && a.rows == b.rows && a.body == b.body;
    if (!eq) std::cout << "  DIFERENCIA en: " << q << "\n";
    same &= eq;
  }
  svc.setUseIndexes(true);
  check(same, "Index Scan y Seq Scan devuelven exactamente lo mismo en 11 consultas");

  // 2. Metodo de acceso elegido
  check(parse(svc.run("SELECT * FROM estudiantes WHERE id = 77;")).access.find("Index Scan") != std::string::npos,
        "WHERE id = c usa Index Scan");
  check(parse(svc.run("SELECT * FROM estudiantes WHERE id >= 10 AND edad > 20;")).access.find("Index Scan") != std::string::npos,
        "AND con una condicion sobre la PK usa Index Scan");
  check(parse(svc.run("SELECT * FROM estudiantes WHERE edad = 20;")).access.find("Seq Scan") != std::string::npos,
        "filtro sobre columna sin indice usa Seq Scan");
  check(parse(svc.run("SELECT * FROM estudiantes WHERE id = 1 OR edad = 20;")).access.find("Seq Scan") != std::string::npos,
        "OR no usa el indice (evita perder filas)");
  check(parse(svc.run("SELECT * FROM estudiantes WHERE id <> 5;")).access.find("Seq Scan") != std::string::npos,
        "<> no usa el indice");
  check(parse(svc.run("SELECT * FROM estudiantes;")).access.find("Seq Scan") != std::string::npos,
        "sin WHERE usa Seq Scan");

  // 3. Resultados esperados (conteos conocidos)
  check(parse(svc.run("SELECT * FROM estudiantes;")).rows == 5000, "SELECT * devuelve las 5000 filas");
  check(parse(svc.run("SELECT * FROM cursos;")).rows == 1000, "tabla cursos: 1000 filas");
  check(parse(svc.run("SELECT * FROM matriculas;")).rows == 10000, "tabla matriculas: 10000 filas");
  check(parse(svc.run("SELECT id FROM estudiantes WHERE id >= 100 AND id <= 199;")).rows == 100, "rango de 100 ids -> 100 filas");
  check(parse(svc.run("SELECT * FROM estudiantes WHERE edad > 100;")).rows == 0, "0 filas sin error");

  // 4. Index Scan lee muchas menos paginas que Seq Scan
  {
    std::string a = svc.run("SELECT * FROM estudiantes WHERE id = 2500;");
    svc.setUseIndexes(false);
    std::string b = svc.run("SELECT * FROM estudiantes WHERE id = 2500;");
    svc.setUseIndexes(true);
    auto pages = [](const std::string& r) {
      auto p = r.find("paginas leidas: ");
      return std::stoul(r.substr(p + 16));
    };
    check(pages(a) <= 2 && pages(b) > 50, "Index Scan lee 1-2 paginas; Seq Scan lee toda la tabla");
  }

  // 5. Errores no rompen el servicio
  check(svc.run("SELECT * FROM estudiantes WHERE 5 <= id;").rfind("ERROR", 0) == 0, "literal a la izquierda no esta en la gramatica -> ERROR");
  check(svc.run("SELEC * FROM estudiantes;").rfind("ERROR", 0) == 0, "error sintactico -> ERROR");
  check(svc.run("SELECT * FROM estudiantes WHERE id = #;").rfind("ERROR", 0) == 0, "error lexico -> ERROR");
  check(svc.run("SELECT zzz FROM estudiantes;").rfind("ERROR", 0) == 0, "error semantico (columna) -> ERROR");
  check(svc.run("SELECT * FROM fantasma;").rfind("ERROR", 0) == 0, "error semantico (tabla) -> ERROR");
  check(svc.run("SELECT * FROM estudiantes WHERE nombre > 5;").rfind("ERROR", 0) == 0, "error semantico (tipos) -> ERROR");
  check(parse(svc.run("SELECT id FROM estudiantes WHERE id = 5;")).ok, "el servicio sigue funcionando tras los errores");

  // Evita que la conversion a INT32 produzca resultados distintos con/sin indice.
  for (const auto* literal : {"4294967297", "9223372036854775807", "-2147483649"}) {
    const std::string query = std::string("SELECT id FROM estudiantes WHERE id = ") + literal + ";";
    svc.setUseIndexes(true); auto indexed = svc.run(query);
    svc.setUseIndexes(false); auto sequential = svc.run(query);
    check(indexed.find("ERROR SEMANTICO") != std::string::npos &&
          sequential.find("ERROR SEMANTICO") != std::string::npos,
          std::string("literal INT fuera de rango se rechaza con ambos accesos: ") + literal);
  }
  svc.setUseIndexes(true);

  // 6. Concurrencia: 8 hilos x 100 consultas, cada resultado se valida
  {
    std::atomic<int> bad{0};
    std::vector<std::thread> threads;
    for (int th = 0; th < 8; ++th) {
      threads.emplace_back([&, th] {
        for (int i = 0; i < 100; ++i) {
          int lo = 1 + ((th * 100 + i) % 4000);
          std::string q;
          std::size_t expect;
          switch (i % 4) {
            case 0: q = "SELECT id FROM estudiantes WHERE id >= " + std::to_string(lo) + " AND id <= " + std::to_string(lo + 9) + ";"; expect = 10; break;
            case 1: q = "SELECT * FROM cursos WHERE id = " + std::to_string(1 + (lo % 1000)) + ";"; expect = 1; break;
            case 2: q = "SELECT * FROM matriculas WHERE id > 9990;"; expect = 10; break;
            default: q = "SELECT id FROM estudiantes WHERE edad > 100;"; expect = 0; break;
          }
          Parsed p = parse(svc.run(q));
          if (!p.ok || p.rows != expect) ++bad;
          if (i % 25 == 0 && svc.run("SELEC basura").rfind("ERROR", 0) != 0) ++bad;
        }
      });
    }
    for (auto& t : threads) t.join();
    check(bad == 0, "8 hilos x 100 consultas concurrentes: todos los resultados exactos");
  }

  std::filesystem::remove_all(dir);
  TestSupport::summary();
  return TestSupport::failed == 0 ? 0 : 1;
}
