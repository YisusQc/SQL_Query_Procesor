#include <cassert>
#include <iostream>

#include "../src/catalog/CatalogManager.h"

int main() {
  CatalogManager catalog;

  // 1. Cargar catálogo.
  if (!catalog.loadFromFile("catalog/schema.json")) {
    std::cerr << "Error al cargar catálogo: "
              << catalog.getLastError() << '\n';
    return 1;
  }

  std::cout << "Catalogo cargado correctamente.\n";

  // 2. Verificar cantidad de tablas.
  assert(catalog.getTableCount() == 3);

  // 3. Verificar existencia de tablas.
  assert(catalog.tableExists("estudiantes"));
  assert(catalog.tableExists("ESTUDIANTES"));
  assert(catalog.tableExists("cursos"));
  assert(!catalog.tableExists("profesores"));

  // 4. Verificar existencia de columnas.
  assert(catalog.columnExists("estudiantes", "nombre"));
  assert(catalog.columnExists("ESTUDIANTES", "NOMBRE"));
  assert(!catalog.columnExists("estudiantes", "telefono"));

  // 5. Verificar tipos.
  const ColumnMetadata* edad =
    catalog.getColumn("estudiantes", "edad");

  assert(edad != nullptr);
  assert(edad->type == DataType::INT);

  const ColumnMetadata* promedio =
    catalog.getColumn("estudiantes", "promedio");

  assert(promedio != nullptr);
  assert(promedio->type == DataType::FLOAT);

  // 6. Verificar orden de columnas.
  auto columns =
    catalog.getColumnsInOrdinalOrder("estudiantes");

  assert(columns.size() == 5);
  assert(columns[0]->name == "id");
  assert(columns[1]->name == "nombre");
  assert(columns[2]->name == "edad");
  assert(columns[3]->name == "promedio");
  assert(columns[4]->name == "activo");

  std::cout << "\nColumnas de estudiantes:\n";

  for (const auto* column : columns) {
    std::cout << "  "
              << column->ordinal << ". "
              << column->name << " : "
              << dataTypeToString(column->type)
              << '\n';
  }

  std::cout << "\nTodas las pruebas del catalogo pasaron.\n";

  return 0;
}

