// Exactitud del evaluador WHERE y de la proyeccion: cada consulta se compara,
// valor por valor, contra el resultado calculado de forma independiente en C++
// a partir de las mismas filas generadas (semilla fija). Se ejecuta con y sin
// indices para comprobar que ambos metodos de acceso dan lo mismo.
// Se ejecuta desde la raiz del repo (usa catalog/schema.json).
#include <filesystem>
#include <functional>
#include <random>
#include <sstream>

#include "TestSupport.h"
#include "../src/execution_engine/QueryService.h"
#include "../src/storage/DataGenerator.h"

using TestSupport::check;

struct Est { int32_t id; std::string nombre; int32_t edad; double promedio; bool activo; };

static std::string str(const Est& e, const std::string& col) {
  std::ostringstream os;
  if (col == "id") os << e.id;
  else if (col == "nombre") os << e.nombre;
  else if (col == "edad") os << e.edad;
  else if (col == "promedio") os << e.promedio;
  else os << (e.activo ? "true" : "false");
  return os.str();
}

// Extrae las filas de la tabla renderizada por el servidor (sin cabecera ni bordes).
static std::vector<std::vector<std::string>> parseRows(const std::string& resp) {
  std::vector<std::vector<std::string>> rows;
  std::istringstream is(resp);
  std::string line;
  int separators = 0;
  while (std::getline(is, line)) {
    if (!line.empty() && line[0] == '+') { ++separators; continue; }
    if (separators != 2 || line.empty() || line[0] != '|') continue;   // filas: entre el 2o y el 3er borde
    std::vector<std::string> cells;
    std::istringstream ls(line.substr(1));
    for (std::string cell; std::getline(ls, cell, '|');) {
      auto b = cell.find_first_not_of(' '), e = cell.find_last_not_of(' ');
      if (b != std::string::npos) cells.push_back(cell.substr(b, e - b + 1));
      else if (!cell.empty()) cells.push_back("");
    }
    rows.push_back(cells);
  }
  return rows;
}

int main() {
  std::string dir = (std::filesystem::temp_directory_path() / "executor_test_data").string();
  CatalogManager cat;
  if (!cat.loadFromFile("catalog/schema.json")) { std::cerr << "no se pudo cargar el catalogo\n"; return 1; }
  datagen::generateAll(cat, dir);

  // Las mismas filas, regeneradas de forma independiente (misma semilla y orden).
  std::vector<Est> est;
  { std::mt19937 rng(42);
    for (int i = 1; i <= 5000; ++i) {
      tbl::Tuple t = datagen::estudiante(i, rng);
      est.push_back({std::get<int32_t>(t[0]), std::get<std::string>(t[1]), std::get<int32_t>(t[2]),
                     std::get<double>(t[3]), std::get<bool>(t[4])});
    } }

  QueryService svc("catalog/schema.json", dir, 4);

  struct Case {
    std::string where;                              // clausula WHERE en SQL
    std::function<bool(const Est&)> expected;       // lo mismo, en C++ puro
  };
  const std::vector<Case> cases = {
    {"edad = 20",                  [](const Est& e) { return e.edad == 20; }},
    {"edad <> 20",                 [](const Est& e) { return e.edad != 20; }},
    {"edad < 18",                  [](const Est& e) { return e.edad < 18; }},
    {"edad > 38",                  [](const Est& e) { return e.edad > 38; }},
    {"edad <= 17",                 [](const Est& e) { return e.edad <= 17; }},
    {"edad >= 39",                 [](const Est& e) { return e.edad >= 39; }},
    {"promedio > 19.5",            [](const Est& e) { return e.promedio > 19.5; }},
    {"promedio <= 0.5",            [](const Est& e) { return e.promedio <= 0.5; }},
    {"promedio >= 10",             [](const Est& e) { return e.promedio >= 10.0; }},     // FLOAT vs INT (promocion)
    {"activo = true",              [](const Est& e) { return e.activo; }},
    {"activo = false AND edad < 20", [](const Est& e) { return !e.activo && e.edad < 20; }},
    {"nombre = 'Ana Quispe'",      [](const Est& e) { return e.nombre == "Ana Quispe"; }},
    {"nombre <> 'Ana Quispe' AND activo = false",
                                   [](const Est& e) { return e.nombre != "Ana Quispe" && !e.activo; }},
    {"edad >= 18 AND promedio > 19.5 OR activo = true AND edad > 39",           // AND con mas precedencia que OR
                                   [](const Est& e) { return (e.edad >= 18 && e.promedio > 19.5) || (e.activo && e.edad > 39); }},
    {"edad < 17 OR edad > 39 OR promedio > 19.8",
                                   [](const Est& e) { return e.edad < 17 || e.edad > 39 || e.promedio > 19.8; }},
    {"id >= 100 AND id <= 130 AND edad > 25",                                    // Index Scan + filtro
                                   [](const Est& e) { return e.id >= 100 && e.id <= 130 && e.edad > 25; }},
    {"id = 4321",                  [](const Est& e) { return e.id == 4321; }},
    {"id > 4990",                  [](const Est& e) { return e.id > 4990; }},
    {"id < 4",                     [](const Est& e) { return e.id < 4; }},
    {"id = 77 OR id = 78",         [](const Est& e) { return e.id == 77 || e.id == 78; }},
    {"id = 999999",                [](const Est&) { return false; }},
  };

  const std::vector<std::vector<std::string>> projections = {
      {"id", "nombre", "edad", "promedio", "activo"},      // equivale a SELECT *
      {"promedio", "id"},                                  // subconjunto reordenado
      {"nombre"}};

  for (bool useIndex : {true, false}) {
    svc.setUseIndexes(useIndex);
    int wrong = 0;
    for (auto& proj : projections) {
      std::string cols;
      for (std::size_t i = 0; i < proj.size(); ++i) cols += (i ? ", " : "") + proj[i];
      for (auto& c : cases) {
        std::string sql = "SELECT " + cols + " FROM estudiantes WHERE " + c.where + ";";
        auto got = parseRows(svc.run(sql));
        std::vector<std::vector<std::string>> want;
        for (auto& e : est)
          if (c.expected(e)) {
            std::vector<std::string> row;
            for (auto& col : proj) row.push_back(str(e, col));
            want.push_back(row);
          }
        if (got != want) {
          ++wrong;
          std::cout << "  DIFERENCIA: " << sql << " (esperadas " << want.size() << ", obtenidas " << got.size() << ")\n";
        }
      }
    }
    check(wrong == 0, std::string("exactitud de ") + std::to_string(cases.size() * projections.size()) +
                          " consultas (valores y orden) " + (useIndex ? "con indice" : "solo Seq Scan"));
  }
  svc.setUseIndexes(true);

  // SELECT * devuelve todas las columnas en el orden del catalogo
  {
    auto rows = parseRows(svc.run("SELECT * FROM estudiantes WHERE id = 1;"));
    check(rows.size() == 1 && rows[0].size() == 5 && rows[0][0] == "1" && rows[0][1] == est[0].nombre &&
              rows[0][2] == std::to_string(est[0].edad),
          "SELECT * devuelve las 5 columnas en orden y con los valores correctos");
  }

  // Consistencia de tipos BOOLEAN/FLOAT guardados: aprobada <=> nota >= 10.5
  check(parseRows(svc.run("SELECT id FROM matriculas WHERE aprobada = true AND nota < 10.5;")).empty() &&
            parseRows(svc.run("SELECT id FROM matriculas WHERE aprobada = false AND nota >= 10.5;")).empty(),
        "BOOLEAN y FLOAT se leen de disco sin corrupcion (aprobada <=> nota >= 10.5)");

  std::filesystem::remove_all(dir);
  TestSupport::summary();
  return TestSupport::failed == 0 ? 0 : 1;
}
