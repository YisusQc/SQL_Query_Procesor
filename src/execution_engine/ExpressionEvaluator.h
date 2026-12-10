#ifndef EXPRESSION_EVALUATOR_H
#define EXPRESSION_EVALUATOR_H

// Evaluador de expresiones: recorre el AST decorado en postorden (hijos primero,
// luego el operador), sustituyendo cada columna por su valor en la tupla actual.
//
// No tiene estado: todos los metodos son estaticos y solo leen sus argumentos,
// por lo que cualquier numero de hilos puede usarlo a la vez sobre el mismo AST.
//
// Soporta: =, <>, <, >, <=, >= sobre INT, FLOAT, VARCHAR y BOOLEAN; AND / OR;
// promocion numerica INT -> FLOAT (explicita con CastExprNode o implicita al
// comparar un INT con un FLOAT).

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <unordered_map>

#include "../ast/ASTNode.h"
#include "../storage/TupleSerializer.h"

// nombre de columna en minusculas -> posicion dentro de la tupla
using ColumnIndex = std::unordered_map<std::string, std::size_t>;

class ExpressionEvaluator {
public:
  static std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
  }

  // Evalua cualquier expresion y devuelve su valor.
  static tbl::Value evaluate(const ExpressionNode& e, const tbl::Tuple& tuple,
                             const ColumnIndex& columns) {
    if (auto* lit = dynamic_cast<const LiteralNode*>(&e)) return literalValue(*lit);

    if (auto* id = dynamic_cast<const IdentifierNode*>(&e)) {
      auto it = columns.find(lower(id->name));
      if (it == columns.end()) throw std::runtime_error("Columna desconocida: " + id->name);
      return tuple[it->second];
    }

    if (auto* cast = dynamic_cast<const CastExprNode*>(&e)) {
      tbl::Value v = evaluate(*cast->expression, tuple, columns);
      if (cast->targetType == DataType::FLOAT && isNumeric(v)) return asDouble(v);
      return v;
    }

    if (auto* bin = dynamic_cast<const BinaryExprNode*>(&e)) {
      tbl::Value left = evaluate(*bin->left, tuple, columns);
      tbl::Value right = evaluate(*bin->right, tuple, columns);

      if (bin->op == TokenType::KEYWORD_AND) return std::get<bool>(left) && std::get<bool>(right);
      if (bin->op == TokenType::KEYWORD_OR)  return std::get<bool>(left) || std::get<bool>(right);

      const int cmp = compare(left, right);   // <0, 0, >0
      switch (bin->op) {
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

  // Evalua una condicion WHERE (el semantico garantiza que es BOOLEAN).
  static bool evaluateCondition(const ExpressionNode& e, const tbl::Tuple& tuple,
                                const ColumnIndex& columns) {
    return std::get<bool>(evaluate(e, tuple, columns));
  }

  // Convierte un literal del AST (lexema) al valor tipado.
  static tbl::Value literalValue(const LiteralNode& n) {
    switch (n.inferredType) {
      case DataType::INT:     return static_cast<int32_t>(std::stol(n.value));
      case DataType::FLOAT:   return std::stod(n.value);
      case DataType::BOOLEAN: return lower(n.value) == "true";
      case DataType::VARCHAR: return n.value.substr(1, n.value.size() - 2);   // sin comillas
      default: throw std::runtime_error("Literal de tipo desconocido");
    }
  }

private:
  static bool isNumeric(const tbl::Value& v) {
    return std::holds_alternative<int32_t>(v) || std::holds_alternative<double>(v);
  }

  static double asDouble(const tbl::Value& v) {
    if (auto* i = std::get_if<int32_t>(&v)) return *i;
    return std::get<double>(v);
  }

  static int compare(const tbl::Value& l, const tbl::Value& r) {
    if (isNumeric(l) && isNumeric(r)) {                  // promocion INT -> FLOAT
      double a = asDouble(l), b = asDouble(r);
      return (a < b) ? -1 : (a > b) ? 1 : 0;
    }
    if (std::holds_alternative<std::string>(l))
      return std::get<std::string>(l).compare(std::get<std::string>(r));
    return static_cast<int>(std::get<bool>(l)) - static_cast<int>(std::get<bool>(r));
  }
};

#endif
