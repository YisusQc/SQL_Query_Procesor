// Genera data/estudiantes.tbl, cursos.tbl y matriculas.tbl (>= 1000 registros c/u)
// Uso: ./gen_data [data_dir=data] [schema=catalog/schema.json] [n_estudiantes=5000]
#include <iostream>

#include "../src/catalog/CatalogManager.h"
#include "../src/storage/DataGenerator.h"

int main(int argc, char* argv[]) {
  std::string dir = argc > 1 ? argv[1] : "data";
  std::string schema = argc > 2 ? argv[2] : "catalog/schema.json";
  CatalogManager catalog;
  if (!catalog.loadFromFile(schema)) {
    std::cerr << "Catalogo: " << catalog.getLastError() << "\n";
    return 1;
  }
  datagen::Sizes s;
  if (argc > 3) s.estudiantes = std::stoi(argv[3]);
  datagen::generateAll(catalog, dir, s);
  std::cout << "Generado en " << dir << "/: " << s.estudiantes << " estudiantes, "
            << s.cursos << " cursos, " << s.matriculas << " matriculas\n";
}
