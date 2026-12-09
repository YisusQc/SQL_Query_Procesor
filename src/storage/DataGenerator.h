#ifndef DATA_GENERATOR_H
#define DATA_GENERATOR_H

// Genera archivos de datos reproducibles (semilla fija) para el esquema de
// catalog/schema.json: estudiantes, cursos y matriculas.

#include <filesystem>
#include <functional>
#include <stdexcept>
#include <random>
#include <string>
#include <vector>

#include "../catalog/CatalogManager.h"
#include "HeapFile.h"
#include "TupleSerializer.h"

namespace datagen {

struct Sizes {
  int estudiantes = 5000;
  int cursos = 1000;
  int matriculas = 10000;
};

inline void writeTable(const CatalogManager& catalog, const std::string& table,
                       const std::string& dir, int n,
                       const std::function<tbl::Tuple(int, std::mt19937&)>& makeRow,
                       unsigned seed = 42) {
  const TableMetadata* meta = catalog.getTable(table);
  if (!meta) throw std::runtime_error("Tabla desconocida: " + table);
  tbl::TupleSerializer ser(catalog.getColumnsInOrdinalOrder(table));
  std::filesystem::create_directories(dir);
  storage::HeapFileWriter writer(tbl::resolvePath(*meta, dir), static_cast<uint32_t>(ser.recordSize()));
  std::mt19937 rng(seed);
  std::vector<char> rec(ser.recordSize());
  for (int i = 1; i <= n; ++i) {
    ser.serialize(makeRow(i, rng), rec.data());
    writer.append(rec.data());
  }
  writer.close();
}

inline tbl::Tuple estudiante(int i, std::mt19937& rng) {
  static const char* nombres[] = {"Ana", "Luis", "Maria", "Carlos", "Sofia", "Jorge",
                                  "Lucia", "Pedro", "Valeria", "Diego", "Camila", "Mateo"};
  static const char* apellidos[] = {"Quispe", "Mamani", "Flores", "Rojas", "Vargas",
                                    "Torres", "Chavez", "Salas", "Paredes", "Medina"};
  auto r = [&](int a, int b) { return std::uniform_int_distribution<int>(a, b)(rng); };
  return {int32_t(i), std::string(nombres[r(0, 11)]) + " " + apellidos[r(0, 9)],
          int32_t(r(16, 40)), r(0, 200) / 10.0, bool(r(0, 1))};
}

inline void generateAll(const CatalogManager& catalog, const std::string& dir, Sizes s = {}) {
  static const char* cursos[] = {"Algoritmos", "Estructuras de Datos", "Bases de Datos", "Redes",
                                 "Sistemas Operativos", "Compiladores", "Calculo", "Fisica",
                                 "Estadistica", "Ingenieria de Software"};
  writeTable(catalog, "estudiantes", dir, s.estudiantes, estudiante);
  writeTable(catalog, "cursos", dir, s.cursos, [&](int i, std::mt19937& rng) -> tbl::Tuple {
    auto r = [&](int a, int b) { return std::uniform_int_distribution<int>(a, b)(rng); };
    return {int32_t(i), std::string(cursos[r(0, 9)]) + " " + std::to_string(i), int32_t(r(1, 6))};
  });
  writeTable(catalog, "matriculas", dir, s.matriculas, [&](int i, std::mt19937& rng) -> tbl::Tuple {
    auto r = [&](int a, int b) { return std::uniform_int_distribution<int>(a, b)(rng); };
    double nota = r(0, 200) / 10.0;
    return {int32_t(i), int32_t(r(1, s.estudiantes)), int32_t(r(1, s.cursos)), nota, bool(nota >= 10.5)};
  });
}

}  // namespace datagen

#endif
