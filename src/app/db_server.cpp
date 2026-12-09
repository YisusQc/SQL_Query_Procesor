// Uso: ./db_server [puerto=5432] [schema=catalog/schema.json] [data_dir=data] [t=128]
// Variable de entorno DB_NO_INDEX=1 fuerza Seq Scan (para comparar en la demo).
#include <cstdlib>
#include <iostream>

#include "../execution_engine/QueryService.h"
#include "../network/TCPServer.h"

int main(int argc, char* argv[]) {
  int port = argc > 1 ? std::stoi(argv[1]) : 5432;
  std::string schema = argc > 2 ? argv[2] : "catalog/schema.json";
  std::string dataDir = argc > 3 ? argv[3] : "data";
  int degree = argc > 4 ? std::stoi(argv[4]) : 128;

  try {
    QueryService service(schema, dataDir, degree);   // se inicializa una sola vez
    if (std::getenv("DB_NO_INDEX")) {
      service.setUseIndexes(false);
      std::cout << "[server] indices DESACTIVADOS (solo Seq Scan)\n";
    } else {
      try {
        service.warmUp({"estudiantes", "cursos", "matriculas"});   // bulk load de los B+ Tree
        std::cout << "[server] indices B+ construidos (t=" << degree << ")\n";
      } catch (const std::exception& e) {
        std::cerr << "[server] aviso: no se pudieron precargar indices: " << e.what() << "\n";
      }
    }
    TCPServer server(port, [&service](const std::string& sql) { return service.run(sql); });
    server.run();
  } catch (const std::exception& e) {
    std::cerr << "Fatal: " << e.what() << "\n";
    return 1;
  }
}
