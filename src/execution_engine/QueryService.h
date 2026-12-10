#ifndef QUERY_SERVICE_H
#define QUERY_SERVICE_H

// Pipeline completo Lexer -> Parser LL(1) -> Semantico -> Ejecutor.
// Gramatica, FIRST/FOLLOW, tabla predictiva y catalogo se construyen UNA vez
// y despues solo se leen (const) desde todos los hilos. Lexer, tokens y AST
// son locales a cada llamada, asi que no hay estado mutable compartido.

#include <algorithm>
#include <atomic>
#include <iomanip>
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
  QueryService(const std::string& schemaPath, const std::string& dataDirectory, int btreeDegree = 128)
      : grammar(), firstFollow(grammar), parsingTable(grammar, firstFollow),
        dataDir(dataDirectory), indexes(catalog, dataDirectory, btreeDegree) {
    if (!firstFollow.isLL1()) throw std::runtime_error("La gramatica no es LL(1)");
    if (!parsingTable.isValid()) throw std::runtime_error("Tabla predictiva invalida");
    if (!catalog.loadFromFile(schemaPath))
      throw std::runtime_error("Catalogo: " + catalog.getLastError());
  }

  void setUseIndexes(bool on) { useIndexes = on; }

  // Construye los indices al iniciar el servidor (si no, se crean en la 1a consulta).
  void warmUp(const std::vector<std::string>& tables) { indexes.warmUp(tables); }

  // Devuelve "OK\n<tabla>" o "ERROR\n<mensaje>". Nunca lanza.
  std::string run(const std::string& sql) const {
    try {
      Lexer lexer(sql);
      auto tokens = lexer.tokenize();

      Parser parser(tokens, parsingTable, grammar);
      ParseResult parsed = parser.parse(false, false);   // sin imprimir en consola
      if (!parsed.accepted || !parsed.ast) {
        return "ERROR\n" + formatParseError(parsed);
      }

      SemanticAnalyzer analyzer(catalog);
      SemanticResult sem = analyzer.analyze(*parsed.ast);
      if (!sem.valid) {
        return "ERROR\n" + formatSemanticErrors(sem);
      }

      QueryExecutor executor(catalog, dataDir, useIndexes ? &indexes : nullptr);
      QueryResult res = executor.execute(*parsed.ast);
      return "OK\n" + render(res);
    } catch (const std::exception& e) {
      return std::string("ERROR\nError de ejecucion: ") + e.what();
    }
  }
};

#endif
