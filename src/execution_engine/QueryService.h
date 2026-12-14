#ifndef QUERY_SERVICE_H
#define QUERY_SERVICE_H

// Pipeline completo Lexer -> Parser LL(1) -> Semantico -> Ejecutor.
// Gramatica, FIRST/FOLLOW, tabla predictiva y catalogo se construyen UNA vez
// y despues solo se leen desde todos los hilos. Lexer, tokens y AST son
// locales; los accesos al heap e indice se sincronizan por tabla.

#include <algorithm>
#include <atomic>
#include <iomanip>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <sstream>
#include <string>

#include "../lexer/Lexer.h"
#include "../parser/Grammar.h"
#include "../parser/FirstFollow.h"
#include "../parser/ParsingTable.h"
#include "../parser/Parser.h"
#include "../catalog/CatalogManager.h"
#include "../semantic/SemanticAnalyzer.h"
#include "QueryExecutor.h"

class QueryService {
private:
  Grammar grammar;
  FirstFollow firstFollow;
  ParsingTable parsingTable;
  CatalogManager catalog;
  std::string dataDir;
  mutable IndexManager indexes;        // lazy + shared_mutex interno
  std::atomic<bool> useIndexes{true};  // false = fuerza Seq Scan (para comparar)

  struct TableState { std::shared_mutex mutex; bool damaged = false; };
  mutable std::mutex statesMutex;
  mutable std::unordered_map<std::string, std::shared_ptr<TableState>> states;

  std::shared_ptr<TableState> tableState(std::string name) const {
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return std::tolower(c); });
    std::lock_guard<std::mutex> guard(statesMutex);
    auto& state = states[name];
    if (!state) state = std::make_shared<TableState>();
    return state;
  }

  static std::string lowerName(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return std::tolower(c); });
    return value;
  }

  static std::string fmt(const tbl::Value& v) {
    std::ostringstream os;
    if (auto* i = std::get_if<int32_t>(&v)) os << *i;
    else if (auto* d = std::get_if<double>(&v)) os << *d;
    else if (auto* s = std::get_if<std::string>(&v)) os << *s;
    else os << (std::get<bool>(v) ? "true" : "false");
    return os.str();
  }

  // Diagnosticos detallados (mismo formato que sql_processor / Parser::printError).
  static std::string formatParseError(const ParseResult& r) {
    std::ostringstream os;
    if (r.lexicalError) {
      os << "========== ERROR LEXICO ==========\n"
         << r.message << "\n"
         << "Linea: " << r.found.pos.line << ", columna: " << r.found.pos.column << "\n"
         << "Lexema: '" << r.found.lexeme << "'";
      return os.str();
    }
    os << "========== ERROR SINTACTICO ==========\n"
       << r.message << "\n"
       << "Linea: " << r.found.pos.line << ", columna: " << r.found.pos.column << "\n"
       << "Token encontrado: " << toString(Symbol::T(r.found.type));
    if (!r.found.lexeme.empty()) os << " ('" << r.found.lexeme << "')";
    os << "\nTokens esperados: ";
    if (r.expected.empty()) {
      os << "ninguno";
    } else {
      for (std::size_t i = 0; i < r.expected.size(); ++i) {
        os << toString(Symbol::T(r.expected[i]));
        if (i + 1 < r.expected.size()) os << ", ";
      }
    }
    return os.str();
  }

  static std::string formatSemanticErrors(const SemanticResult& sem) {
    std::ostringstream os;
    os << "========== ERROR SEMANTICO ==========\n"
       << "La consulta es sintacticamente correcta, pero no es valida segun el catalogo.\n";
    for (std::size_t i = 0; i < sem.errors.size(); ++i) {
      const auto& e = sem.errors[i];
      os << "Error semantico [" << e.pos.line << ":" << e.pos.column << "] " << e.message;
      if (i + 1 < sem.errors.size()) os << "\n";
    }
    return os.str();
  }

  static std::string render(const QueryResult& r) {
    std::vector<std::size_t> w;
    for (auto& h : r.header) w.push_back(h.size());
    std::vector<std::vector<std::string>> cells;
    cells.reserve(r.rows.size());
    for (auto& row : r.rows) {
      std::vector<std::string> line;
      for (std::size_t i = 0; i < row.size(); ++i) {
        line.push_back(fmt(row[i]));
        w[i] = std::max(w[i], line.back().size());
      }
      cells.push_back(std::move(line));
    }
    std::ostringstream os;
    auto sep = [&] {
      os << '+';
      for (auto x : w) os << std::string(x + 2, '-') << '+';
      os << '\n';
    };
    auto line = [&](const std::vector<std::string>& c) {
      os << '|';
      for (std::size_t i = 0; i < c.size(); ++i)
        os << ' ' << std::left << std::setw(static_cast<int>(w[i])) << c[i] << " |";
      os << '\n';
    };
    sep(); line(r.header); sep();
    for (auto& c : cells) line(c);
    sep();
    os << r.rows.size() << " fila(s) recuperada(s) en "
       << std::fixed << std::setprecision(3) << r.ms << " ms\n"
       << "Acceso: " << r.access << " | paginas leidas: " << r.pagesRead;
    if (r.indexNodes) os << " | nodos de indice visitados: " << r.indexNodes;
    os << "\n";
    return os.str();
  }

public:
  static std::string parseError(const ParseResult& result) { return formatParseError(result); }
  static std::string semanticError(const SemanticResult& result) { return formatSemanticErrors(result); }

  QueryService(const std::string& schemaPath, const std::string& dataDirectory, int btreeDegree = 128)
      : grammar(), firstFollow(grammar), parsingTable(grammar, firstFollow),
        dataDir(dataDirectory), indexes(catalog, dataDirectory, btreeDegree) {
    if (!firstFollow.isLL1()) throw std::runtime_error("La gramatica no es LL(1)");
    if (!parsingTable.isValid()) throw std::runtime_error("Tabla predictiva invalida");
    if (!catalog.loadFromFile(schemaPath))
      throw std::runtime_error("Catalogo: " + catalog.getLastError());
  }

  void setUseIndexes(bool on) { useIndexes = on; }

  // Diagnostico: instantanea de estadisticas bajo el bloqueo de tabla.
  BTreeStats indexStats(const std::string& table) const {
    auto state = tableState(table);
    std::shared_lock<std::shared_mutex> lock(state->mutex);
    const auto* meta = catalog.getTable(table);
    if (!meta || state->damaged || std::filesystem::exists(tbl::resolvePath(*meta, dataDir) + ".invalid"))
      throw std::runtime_error("Tabla inexistente o no disponible: " + table);
    const auto* idx = indexes.get(table);
    return idx ? idx->tree->stats() : BTreeStats{};
  }

  // Construye los indices al iniciar el servidor (si no, se crean en la 1a consulta).
  void warmUp(const std::vector<std::string>& tables) {
    for (const auto& name : tables) {
      auto state = tableState(name);
      std::shared_lock<std::shared_mutex> lock(state->mutex);
      if (const auto* table = catalog.getTable(name)) {
        if (state->damaged || std::filesystem::exists(tbl::resolvePath(*table, dataDir) + ".invalid"))
          throw std::runtime_error("Archivo heap marcado como inconsistente: " + name);
      }
      indexes.get(name);
    }
  }

  // Devuelve "OK\n<tabla>" o "ERROR\n<mensaje>". Nunca lanza.
  std::string run(const std::string& sql) const {
    try {
      Lexer lexer(sql);
      auto tokens = lexer.tokenize();

      Parser parser(tokens, parsingTable, grammar);
      ParseResult parsed = parser.parse(false, false);   // sin imprimir en consola
      if (!parsed.accepted) return "ERROR\n" + formatParseError(parsed);
      if (parsed.ddlAst)
        return "ERROR\nDDL requiere DatabaseManager y un contexto de sesion.";
      if (!parsed.ast && !parsed.insertAst)
        return "ERROR\nNo se pudo construir el AST.";

      SemanticAnalyzer analyzer(catalog);
      if (parsed.insertAst) {
        const auto& stmt = *parsed.insertAst;
        tbl::Tuple tuple;
        SemanticResult sem = analyzer.analyze(stmt, tuple);
        if (!sem.valid) return "ERROR\n" + formatSemanticErrors(sem);
        const auto* table = catalog.getTable(stmt.table.lexeme);
        auto cols = catalog.getColumnsInOrdinalOrder(table->name);
        tbl::TupleSerializer serializer(cols);
        std::vector<char> bytes(serializer.recordSize());
        serializer.serialize(tuple, bytes.data());
        auto state = tableState(table->name);
        std::unique_lock<std::shared_mutex> lock(state->mutex);
        const auto path = tbl::resolvePath(*table, dataDir);
        if (state->damaged || std::filesystem::exists(path + ".invalid"))
          throw std::runtime_error("Archivo heap marcado como inconsistente: " + table->name);
        const TableIndex* idx = indexes.get(table->name);
        for (std::size_t i = 0; i < cols.size(); ++i) {
          if (!cols[i]->primaryKey) continue;
          bool duplicate = false;
          if (idx && cols[i]->type == DataType::INT && idx->column == lowerName(cols[i]->name)) {
            storage::RowID found;
            duplicate = idx->tree->search(std::get<int32_t>(tuple[i]), found);
          } else {
            TableScanner scanner(catalog, table->name, dataDir);
            tbl::Tuple existing;
            while (scanner.next(existing)) if (existing[i] == tuple[i]) { duplicate = true; break; }
          }
          if (duplicate) return "ERROR\n========== ERROR SEMANTICO ==========\nClave primaria duplicada: " + cols[i]->name;
        }
        // El marcador se crea antes de tocar el heap; tras un fallo impide
        // accesos posteriores incluso al recrear QueryService.
        {
          std::ofstream marker(path + ".invalid", std::ios::out | std::ios::trunc);
          marker << "Operacion de escritura incompleta; revisar el archivo.\n";
          marker.flush();
          if (!marker) throw std::runtime_error("No se pudo crear marcador de seguridad: " + path);
          marker.close();
          if (!marker) throw std::runtime_error("No se pudo cerrar marcador de seguridad: " + path);
        }
        storage::RowID rid;
        try {
          rid = storage::HeapFileAppender::append(path, static_cast<uint32_t>(bytes.size()), bytes.data());
        } catch (...) {
          state->damaged = true;
          indexes.invalidate(table->name);
          throw;
        }
        if (idx) {
          for (std::size_t i = 0; i < cols.size(); ++i) {
            if (cols[i]->primaryKey && cols[i]->type == DataType::INT && idx->column == lowerName(cols[i]->name)) {
              try { indexes.insert(table->name, std::get<int32_t>(tuple[i]), rid); }
              catch (...) {
                // Tambien cubre fallos antes de entrar a BTree::insert. Si no
                // podemos invalidar, conservar el marcador y cerrar la tabla.
                try { indexes.invalidate(table->name); }
                catch (...) {
                  state->damaged = true;
                  return "ERROR\nRegistro persistido; tabla bloqueada porque no se pudo invalidar el indice.";
                }
                std::error_code ec;
                std::filesystem::remove(path + ".invalid", ec);
                if (ec) {
                  state->damaged = true;
                  return "ERROR\nRegistro persistido; indice invalidado, pero tabla bloqueada por marcador.";
                }
                return "ERROR\nRegistro persistido; indice invalidado para reconstruccion.";
              }
              break;
            }
          }
        }
        std::error_code ec;
        std::filesystem::remove(path + ".invalid", ec);
        if (ec) {
          state->damaged = true;
          return "ERROR\nRegistro persistido; no se pudo retirar el marcador de seguridad.";
        }
        return "OK\n1 fila insertada.\n";
      }
      SemanticResult sem = analyzer.analyze(*parsed.ast);
      if (!sem.valid) {
        return "ERROR\n" + formatSemanticErrors(sem);
      }

      const auto* table = catalog.getTable(parsed.ast->tableName);
      auto state = tableState(table->name);
      std::shared_lock<std::shared_mutex> lock(state->mutex);
      if (state->damaged || std::filesystem::exists(tbl::resolvePath(*table, dataDir) + ".invalid"))
        throw std::runtime_error("Archivo heap marcado como inconsistente: " + table->name);
      QueryExecutor executor(catalog, dataDir, useIndexes ? &indexes : nullptr);
      QueryResult res = executor.execute(*parsed.ast);
      return "OK\n" + render(res);
    } catch (const std::exception& e) {
      return std::string("ERROR\nError de ejecucion: ") + e.what();
    }
  }
};

#endif
