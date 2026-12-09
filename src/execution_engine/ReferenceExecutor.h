#ifndef REFERENCE_EXECUTOR_H
#define REFERENCE_EXECUTOR_H

// EJECUTOR DE REFERENCIA (stand-in): evalua el AST decorado sobre tuplas.
// Sirve para probar red + disco de punta a punta. Cuando el companero
// tenga su ExpressionEvaluator/QueryExecutor, solo hay que cambiar la
// llamada en QueryService.h. No tiene estado compartido (stateless).

#include <algorithm>
#include <cctype>
#include <chrono>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include <cstdint>
#include <limits>

#include "TableScanner.h"
#include "../ast/ASTNode.h"
#include "../storage/IndexManager.h"

namespace exec {

using ColIndex = std::unordered_map<std::string, std::size_t>;

inline std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return std::tolower(c); });
  return s;
}

inline tbl::Value literalValue(const LiteralNode& n) {
  switch (n.inferredType) {
    case DataType::INT:     return static_cast<int32_t>(std::stol(n.value));
    case DataType::FLOAT:   return std::stod(n.value);
    case DataType::BOOLEAN: return lower(n.value) == "true";
    case DataType::VARCHAR: return n.value.substr(1, n.value.size() - 2);  // sin comillas
    default: throw std::runtime_error("Literal de tipo desconocido");
  }
}

inline double asDouble(const tbl::Value& v) {
  if (auto* i = std::get_if<int32_t>(&v)) return *i;
  return std::get<double>(v);
}

inline bool isNum(const tbl::Value& v) {
  return std::holds_alternative<int32_t>(v) || std::holds_alternative<double>(v);
}

// Recorrido recursivo postorden: hijos primero, luego el operador.
inline tbl::Value eval(const ExpressionNode& e, const tbl::Tuple& t, const ColIndex& idx) {
  if (auto* lit = dynamic_cast<const LiteralNode*>(&e)) return literalValue(*lit);

  if (auto* id = dynamic_cast<const IdentifierNode*>(&e))
    return t[idx.at(lower(id->name))];

  if (auto* cast = dynamic_cast<const CastExprNode*>(&e)) {
    tbl::Value v = eval(*cast->expression, t, idx);
    if (cast->targetType == DataType::FLOAT && isNum(v)) return asDouble(v);
    return v;
  }

  if (auto* b = dynamic_cast<const BinaryExprNode*>(&e)) {
    tbl::Value l = eval(*b->left, t, idx);
    tbl::Value r = eval(*b->right, t, idx);

    if (b->op == TokenType::KEYWORD_AND) return std::get<bool>(l) && std::get<bool>(r);
    if (b->op == TokenType::KEYWORD_OR)  return std::get<bool>(l) || std::get<bool>(r);

    int cmp;  // <0, 0, >0
    if (isNum(l) && isNum(r)) {                       // promocion INT -> FLOAT
      double a = asDouble(l), c = asDouble(r);
      cmp = (a < c) ? -1 : (a > c) ? 1 : 0;
    } else if (std::holds_alternative<std::string>(l)) {
      cmp = std::get<std::string>(l).compare(std::get<std::string>(r));
    } else {
      cmp = static_cast<int>(std::get<bool>(l)) - static_cast<int>(std::get<bool>(r));
    }
    switch (b->op) {
      case TokenType::OP_EQUAL:         return cmp == 0;
      case TokenType::OP_NOT_EQUAL:     return cmp != 0;
      case TokenType::OP_LESS:          return cmp < 0;
      case TokenType::OP_GREATER:       return cmp > 0;
      case TokenType::OP_LESS_EQUAL:    return cmp <= 0;
      case TokenType::OP_GREATER_EQUAL: return cmp >= 0;
      default: throw std::runtime_error("Operador no soportado");
    }
  }
  throw std::runtime_error("Nodo de expresion no soportado");
}

struct QueryResult {
  std::vector<std::string> header;
  std::vector<tbl::Tuple> rows;
  double ms = 0;
  std::string access = "Seq Scan";   // metodo de acceso usado
  uint64_t pagesRead = 0;            // paginas leidas del archivo (I/O)
  std::size_t indexNodes = 0;        // nodos del B+ Tree visitados
};

// Si el WHERE (conjuncion de comparaciones) restringe la clave indexada con
// literales INT, calcula el rango [lo, hi] que cubre TODAS las filas posibles.
// Es una condicion necesaria: despues se vuelve a evaluar el WHERE completo.
inline bool collectRange(const ExpressionNode& e, const std::string& pk,
                         int64_t& lo, int64_t& hi) {
  auto* b = dynamic_cast<const BinaryExprNode*>(&e);
  if (!b) return false;
  if (b->op == TokenType::KEYWORD_AND) {
    bool l = collectRange(*b->left, pk, lo, hi);
    bool r = collectRange(*b->right, pk, lo, hi);
    return l || r;
  }
  const TokenType op = b->op;   // la gramatica solo admite "columna OP literal"
  auto* id = dynamic_cast<const IdentifierNode*>(b->left.get());
  auto* lit = dynamic_cast<const LiteralNode*>(b->right.get());
  if (!id || !lit || lower(id->name) != pk || lit->inferredType != DataType::INT) return false;
  int64_t v = std::stoll(lit->value);
  switch (op) {
    case TokenType::OP_EQUAL:         lo = std::max(lo, v);     hi = std::min(hi, v);     return true;
    case TokenType::OP_LESS:          hi = std::min(hi, v - 1); return true;
    case TokenType::OP_LESS_EQUAL:    hi = std::min(hi, v);     return true;
    case TokenType::OP_GREATER:       lo = std::max(lo, v + 1); return true;
    case TokenType::OP_GREATER_EQUAL: lo = std::max(lo, v);     return true;
    default: return false;
  }
}

inline QueryResult execute(const SelectStmtNode& stmt, const CatalogManager& catalog,
                           const std::string& dataDir, IndexManager* indexes = nullptr) {
  auto t0 = std::chrono::steady_clock::now();
  TableScanner scanner(catalog, stmt.tableName, dataDir);   // cursor propio

  ColIndex idx;
  const auto& schema = scanner.schema();
  for (std::size_t i = 0; i < schema.size(); ++i) idx[lower(schema[i]->name)] = i;

  QueryResult res;
  std::vector<std::size_t> proj;   // el semantico ya expandio SELECT *
  for (auto& item : stmt.projection) {
    auto* col = dynamic_cast<ColumnNode*>(item.get());
    if (!col) throw std::runtime_error("Proyeccion no expandida");
    res.header.push_back(col->name);
    proj.push_back(idx.at(lower(col->name)));
  }

  auto accept = [&](const tbl::Tuple& tuple) {
    if (stmt.whereCondition && !std::get<bool>(eval(*stmt.whereCondition, tuple, idx))) return;
    tbl::Tuple out;
    for (auto i : proj) out.push_back(tuple[i]);
    res.rows.push_back(std::move(out));
  };

  // Acceso indexado: solo si hay indice y el WHERE restringe la clave.
  const TableIndex* index = (indexes && stmt.whereCondition) ? indexes->get(stmt.tableName) : nullptr;
  int64_t lo = std::numeric_limits<int64_t>::min(), hi = std::numeric_limits<int64_t>::max();
  bool useIndex = index && collectRange(*stmt.whereCondition, index->column, lo, hi);

  tbl::Tuple tuple;
  if (useIndex) {
    res.access = "Index Scan (B+ Tree sobre '" + index->column + "')";
    std::vector<storage::RowID> rids;
    index->tree->rangeSearch(lo, hi, rids, &res.indexNodes);
    for (auto& rid : rids)
      if (scanner.fetch(rid, tuple)) accept(tuple);
  } else {
    while (scanner.next(tuple)) accept(tuple);
  }
  res.pagesRead = scanner.pagesRead();
  res.ms = std::chrono::duration<double, std::milli>(
               std::chrono::steady_clock::now() - t0).count();
  return res;
}

}  // namespace exec

#endif
