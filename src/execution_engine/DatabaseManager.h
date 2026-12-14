#ifndef DATABASE_MANAGER_H
#define DATABASE_MANAGER_H

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>
#include <fcntl.h>
#include <unistd.h>
#include <nlohmann/json.hpp>

#include "QueryService.h"

// Protege el registro de bases y, por separado, la vida del catalogo/servicio
// de cada base. Orden: registro (liberado), base, tabla, IndexManager.
class DatabaseManager {
  struct Database {
    std::string schema, data;
    mutable std::shared_mutex mutex;
    std::unique_ptr<QueryService> service;
    Database(std::string s, std::string d, int degree, bool useIndex)
        : schema(std::move(s)), data(std::move(d)),
          service(std::make_unique<QueryService>(schema, data, degree)) {
      service->setUseIndexes(useIndex);
    }
  };
  Grammar grammar_;
  FirstFollow first_{grammar_};
  ParsingTable table_{grammar_, first_};
  std::string root_;
  int degree_;
  bool useIndex_;
  std::mutex registryMutex_;
  std::unordered_map<std::string, std::shared_ptr<Database>> databases_;

  static std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
  }
  static std::string upper(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::toupper(c); });
    return s;
  }
  static void writeAll(int fd, const char* data, std::size_t size) {
    while (size) {
      ssize_t n = ::write(fd, data, size);
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) throw std::runtime_error("Error al escribir archivo");
      data += n; size -= static_cast<std::size_t>(n);
    }
  }
  // El temporal se crea en el mismo directorio para que rename sea atomico.
  static std::string writeTemporary(const std::string& target, const std::string& content) {
    std::string pattern = target + ".tmp.XXXXXX";
    std::vector<char> name(pattern.begin(), pattern.end()); name.push_back('\0');
    int fd = ::mkstemp(name.data());
    if (fd < 0) throw std::runtime_error("No se pudo crear catalogo temporal");
    std::string path(name.data());
    try {
      writeAll(fd, content.data(), content.size());
      int rc = ::close(fd); fd = -1;
      if (rc != 0) throw std::runtime_error("No se pudo cerrar catalogo temporal");
    } catch (...) {
      if (fd >= 0) ::close(fd);
      std::error_code ignored; std::filesystem::remove(path, ignored);
      throw;
    }
    return path;
  }
  static void replaceFile(const std::string& temporary, const std::string& target) {
    if (::rename(temporary.c_str(), target.c_str()) != 0)
      throw std::runtime_error("No se pudo reemplazar el catalogo");
  }
  std::shared_ptr<Database> database(const std::string& input) {
    const auto name = lower(input);
    std::lock_guard<std::mutex> lock(registryMutex_);
    auto it = databases_.find(name);
    if (it != databases_.end()) return it->second;
    const auto base = std::filesystem::path(root_) / name;
    if (!std::filesystem::is_regular_file(base / "schema.json") ||
        !std::filesystem::is_directory(base / "data"))
      throw std::runtime_error("Base de datos inexistente: " + input);
    auto db = std::make_shared<Database>((base / "schema.json").string(), (base / "data").string(), degree_, useIndex_);
    databases_.emplace(name, db);
    return db;
  }
  void createDatabase(const DDLStmtNode& stmt) {
    const auto name = lower(stmt.name.lexeme);
    std::lock_guard<std::mutex> lock(registryMutex_);
    if (name == "default" || databases_.count(name)) throw std::runtime_error("Base de datos ya existe: " + name);
    std::filesystem::create_directories(root_);
    const auto path = std::filesystem::path(root_) / name;
    if (!std::filesystem::create_directory(path)) throw std::runtime_error("Base de datos ya existe: " + name);
    try {
      if (!std::filesystem::create_directory(path / "data")) throw std::runtime_error("No se pudo crear directorio de datos");
      const std::string target = (path / "schema.json").string();
      std::string temp = writeTemporary(target, "{\"tables\": []}\n");
      try { replaceFile(temp, target); } catch (...) { std::filesystem::remove(temp); throw; }
      auto db = std::make_shared<Database>(target, (path / "data").string(), degree_, useIndex_);
      databases_.emplace(name, std::move(db));
    } catch (...) {
      std::error_code ignored; std::filesystem::remove_all(path, ignored);
      throw;
    }
  }
  void createTable(const std::shared_ptr<Database>& db, const DDLStmtNode& stmt) {
    std::unique_lock<std::shared_mutex> lock(db->mutex);
    CatalogManager catalog;
    if (!catalog.loadFromFile(db->schema)) throw std::runtime_error("Catalogo: " + catalog.getLastError());
    SemanticResult semantic = SemanticAnalyzer(catalog).analyze(stmt);
    if (!semantic.valid) throw SemanticFailure{QueryService::semanticError(semantic)};

    std::ifstream input(db->schema);
    if (!input) throw std::runtime_error("No se pudo abrir catalogo");
    nlohmann::json doc; input >> doc;
    nlohmann::json def = {{"name", lower(stmt.name.lexeme)},
                          {"storage", "logical://" + lower(stmt.name.lexeme)},
                          {"columns", nlohmann::json::array()}};
    uint32_t recordSize = 0;
    for (std::size_t i = 0; i < stmt.columns.size(); ++i) {
      const auto& c = stmt.columns[i];
      auto type = upper(c.type.lexeme);
      recordSize += static_cast<uint32_t>(tbl::columnSize(dataTypeFromString(type)));
      def["columns"].push_back({{"name", lower(c.name.lexeme)}, {"type", type},
                                {"ordinal", i + 1}, {"primary_key", c.primaryKey}, {"nullable", false}});
    }
    doc["tables"].push_back(def);
    const std::string heap = (std::filesystem::path(db->data) / (lower(stmt.name.lexeme) + ".tbl")).string();
    int fd = ::open(heap.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (fd < 0) throw std::runtime_error("No se pudo crear archivo de tabla (ya existe o sin permisos): " + heap);
    std::string temp;
    try {
      storage::HeapHeader header; header.recordSize = recordSize;
      std::vector<char> page(storage::PAGE_SIZE, 0);
      std::memcpy(page.data(), &header, sizeof(header));
      writeAll(fd, page.data(), page.size());
      int rc = ::close(fd); fd = -1;
      if (rc != 0) throw std::runtime_error("No se pudo cerrar tabla nueva");
      temp = writeTemporary(db->schema, doc.dump(2) + "\n");
      auto candidate = std::make_unique<QueryService>(temp, db->data, degree_);
      candidate->setUseIndexes(useIndex_);
      candidate->warmUp({lower(stmt.name.lexeme)});
      replaceFile(temp, db->schema);
      temp.clear();
      db->service.swap(candidate); // bajo mutex exclusivo: sin lectores antiguos
    } catch (...) {
      if (fd >= 0) ::close(fd);
      std::error_code ignored;
      if (!temp.empty()) std::filesystem::remove(temp, ignored);
      std::filesystem::remove(heap, ignored);
      throw;
    }
  }
  struct SemanticFailure { std::string message; };
public:
  struct Session { std::string selected = "default"; };
  DatabaseManager(const std::string& schema, const std::string& data, int degree = 128, bool useIndex = true)
      : root_((std::filesystem::path(data) / "databases").string()), degree_(degree), useIndex_(useIndex) {
    if (!first_.isLL1() || !table_.isValid()) throw std::runtime_error("La gramatica no es LL(1)");
    databases_.emplace("default", std::make_shared<Database>(schema, data, degree, useIndex));
  }
  std::string run(Session& session, const std::string& sql) {
    try {
      Lexer lexer(sql); auto tokens = lexer.tokenize();
      Parser parser(tokens, table_, grammar_); auto parsed = parser.parse(false, false);
      if (!parsed.accepted) return "ERROR\n" + QueryService::parseError(parsed);
      if (!parsed.ddlAst) {
        auto db = database(session.selected);
        std::shared_lock<std::shared_mutex> lock(db->mutex);
        return db->service->run(sql);
      }
      const auto& stmt = *parsed.ddlAst;
      CatalogManager emptyCatalog;
      // CREATE TABLE se valida con el catalogo vigente bajo el mutex de base.
      if (stmt.kind != DDLStmtNode::Kind::CreateTable) {
        auto sem = SemanticAnalyzer(emptyCatalog).analyze(stmt);
        if (!sem.valid) return "ERROR\n" + QueryService::semanticError(sem);
      }
      if (stmt.kind == DDLStmtNode::Kind::CreateDatabase) {
        createDatabase(stmt); return "OK\nBase de datos creada.\n";
      }
      if (stmt.kind == DDLStmtNode::Kind::Use) {
        database(stmt.name.lexeme); session.selected = lower(stmt.name.lexeme);
        return "OK\nBase de datos seleccionada: " + session.selected + "\n";
      }
      createTable(database(session.selected), stmt);
      return "OK\nTabla creada.\n";
    } catch (const SemanticFailure& e) {
      return "ERROR\n" + e.message;
    } catch (const std::exception& e) {
      return std::string("ERROR\nError de ejecucion: ") + e.what();
    }
  }
};
#endif
