// Uso: ./db_server [puerto=5432] [schema=catalog/schema.json] [data_dir=data] [t=128]
// Variable de entorno DB_NO_INDEX=1 fuerza Seq Scan (para comparar en la demo).
#include <cstdlib>
#include <iostream>

#include "../execution_engine/DatabaseManager.h"
#include "../network/TCPServer.h"

int main(int argc, char* argv[]) {
  int port = argc > 1 ? std::stoi(argv[1]) : 5432;
  std::string schema = argc > 2 ? argv[2] : "catalog/schema.json";
  std::string dataDir = argc > 3 ? argv[3] : "data";
  int degree = argc > 4 ? std::stoi(argv[4]) : 128;

  try {
    DatabaseManager manager(schema, dataDir, degree, std::getenv("DB_NO_INDEX") == nullptr);
    TCPServer server(port, TCPServer::SessionFactory([&manager] {
      auto session = std::make_shared<DatabaseManager::Session>();
      return [&manager, session](const std::string& sql) { return manager.run(*session, sql); };
    }));
    server.run();
  } catch (const std::exception& e) {
    std::cerr << "Fatal: " << e.what() << "\n";
    return 1;
  }
}
