#ifndef QUERY_EXECUTOR_H
#define QUERY_EXECUTOR_H

// Motor de ejecucion: orquesta la lectura de la tabla, el filtro WHERE, la
// proyeccion SELECT y la medicion del tiempo. Se crea uno por consulta (o por
// sesion); no guarda estado entre ejecuciones, y cada ejecucion abre su propio
// TableScanner (cursor independiente), asi que es seguro usarlo desde varios hilos.
//
// Eleccion del metodo de acceso:
//   - Index Scan: si el WHERE es una conjuncion de comparaciones y alguna restringe
//     la clave primaria INT con un literal (=, <, <=, >, >=), se pide el rango al B+
//     Tree y se leen solo esas tuplas por RowID.
//   - Seq Scan: en cualquier otro caso (sin WHERE, OR, <>, columnas sin indice).
// En ambos casos se vuelve a evaluar el WHERE completo sobre cada tupla, por lo que
// el resultado es identico; el indice solo reduce las lecturas.

#include <chrono>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "ExpressionEvaluator.h"
#include "TableScanner.h"
#include "../ast/ASTNode.h"
#include "../catalog/CatalogManager.h"
#include "../storage/IndexManager.h"

struct QueryResult {
  std::vector<std::string> header;
  std::vector<tbl::Tuple> rows;
  double ms = 0;                     // tiempo de ejecucion en milisegundos
  std::string access = "Seq Scan";   // metodo de acceso usado
  uint64_t pagesRead = 0;            // paginas leidas del archivo (I/O)
  std::size_t indexNodes = 0;        // nodos del B+ Tree visitados
};

class QueryExecutor {
private:
  const CatalogManager& catalog;
  std::string dataDir;
  IndexManager* indexes;   // nullptr = indices desactivados (siempre Seq Scan)

  // Calcula el rango [lo, hi] de la clave indexada que cubre todas las filas que
  // pueden cumplir el WHERE. Devuelve false si el WHERE no restringe esa clave.
  // El rango es solo una condicion necesaria (el WHERE se reevalua despues).
  static bool extractKeyRange(const ExpressionNode& e, const std::string& key,
                              int64_t& lo, int64_t& hi) {
    auto* bin = dynamic_cast<const BinaryExprNode*>(&e);
    if (!bin) return false;
    if (bin->op == TokenType::KEYWORD_AND) {
      bool l = extractKeyRange(*bin->left, key, lo, hi);
      bool r = extractKeyRange(*bin->right, key, lo, hi);
      return l || r;
    }
    // La gramatica solo admite "columna OP literal".
    auto* id = dynamic_cast<const IdentifierNode*>(bin->left.get());
    auto* lit = dynamic_cast<const LiteralNode*>(bin->right.get());
    if (!id || !lit || ExpressionEvaluator::lower(id->name) != key ||
        lit->inferredType != DataType::INT)
      return false;
    const int64_t v = std::stoll(lit->value);
    switch (bin->op) {
      case TokenType::OP_EQUAL:         lo = std::max(lo, v);     hi = std::min(hi, v);     return true;
      case TokenType::OP_LESS:          hi = std::min(hi, v - 1); return true;
      case TokenType::OP_LESS_EQUAL:    hi = std::min(hi, v);     return true;
      case TokenType::OP_GREATER:       lo = std::max(lo, v + 1); return true;
      case TokenType::OP_GREATER_EQUAL: lo = std::max(lo, v);     return true;
      default: return false;
    }
  }

public:
  QueryExecutor(const CatalogManager& cat, std::string dir, IndexManager* idx = nullptr)
      : catalog(cat), dataDir(std::move(dir)), indexes(idx) {}

  QueryResult execute(const SelectStmtNode& stmt) const {
    const auto t0 = std::chrono::steady_clock::now();
    TableScanner scanner(catalog, stmt.tableName, dataDir);   // cursor propio de esta consulta

    ColumnIndex columnIndex;
    const auto& schema = scanner.schema();
    for (std::size_t i = 0; i < schema.size(); ++i)
      columnIndex[ExpressionEvaluator::lower(schema[i]->name)] = i;

    QueryResult result;
    std::vector<std::size_t> projection;   // el semantico ya expandio SELECT *
    for (auto& item : stmt.projection) {
      auto* col = dynamic_cast<ColumnNode*>(item.get());
      if (!col) throw std::runtime_error("Proyeccion no expandida");
      result.header.push_back(col->name);
      projection.push_back(columnIndex.at(ExpressionEvaluator::lower(col->name)));
    }

    // Filtro WHERE + proyeccion SELECT sobre una tupla.
    auto consume = [&](const tbl::Tuple& tuple) {
      if (stmt.whereCondition &&
          !ExpressionEvaluator::evaluateCondition(*stmt.whereCondition, tuple, columnIndex))
        return;
      tbl::Tuple row;
      row.reserve(projection.size());
      for (auto i : projection) row.push_back(tuple[i]);
      result.rows.push_back(std::move(row));
    };

    const TableIndex* index =
        (indexes && stmt.whereCondition) ? indexes->get(stmt.tableName) : nullptr;
    int64_t lo = std::numeric_limits<int64_t>::min();
    int64_t hi = std::numeric_limits<int64_t>::max();
    const bool useIndex =
        index && extractKeyRange(*stmt.whereCondition, index->column, lo, hi);

    tbl::Tuple tuple;
    if (useIndex) {
      result.access = "Index Scan (B+ Tree sobre '" + index->column + "')";
      std::vector<storage::RowID> rowIds;
      index->tree->rangeSearch(lo, hi, rowIds, &result.indexNodes);
      for (auto& rid : rowIds)
        if (scanner.fetch(rid, tuple)) consume(tuple);
    } else {
      while (scanner.next(tuple)) consume(tuple);
    }

    result.pagesRead = scanner.pagesRead();
    result.ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - t0).count();
    return result;
  }
};

#endif
