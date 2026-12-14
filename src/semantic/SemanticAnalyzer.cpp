#include "SemanticAnalyzer.h"

#include <algorithm>
#include <cctype>
#include <unordered_set>
#include <utility>
#include <cmath>
#include <limits>
#include "../storage/RowID.h"

SemanticAnalyzer::SemanticAnalyzer(const CatalogManager& catalog)
  : catalog(catalog) {}

std::string SemanticAnalyzer::normalize(const std::string& name) {
  std::string result = name;
  std::transform(result.begin(), result.end(), result.begin(),
    [](unsigned char c) {
      return static_cast<char>(std::tolower(c));
    });
  return result;
}

bool SemanticAnalyzer::isNumeric(DataType type) {
  return type == DataType::INT || type == DataType::FLOAT;
}

bool SemanticAnalyzer::isComparison(TokenType type) {
  switch (type) {
    case TokenType::OP_EQUAL:
    case TokenType::OP_NOT_EQUAL:
    case TokenType::OP_LESS:
    case TokenType::OP_GREATER:
    case TokenType::OP_LESS_EQUAL:
    case TokenType::OP_GREATER_EQUAL:
      return true;
    default:
      return false;
  }
}

std::string SemanticAnalyzer::operatorName(TokenType type) {
  switch (type) {
    case TokenType::KEYWORD_AND: return "AND";
    case TokenType::KEYWORD_OR: return "OR";
    case TokenType::OP_EQUAL: return "=";
    case TokenType::OP_NOT_EQUAL: return "<>";
    case TokenType::OP_LESS: return "<";
    case TokenType::OP_GREATER: return ">";
    case TokenType::OP_LESS_EQUAL: return "<=";
    case TokenType::OP_GREATER_EQUAL: return ">=";
    default: return "?";
  }
}

void SemanticAnalyzer::addError(
  SemanticResult& result,
  SemanticErrorCode code,
  const std::string& message,
  const std::string& lexeme,
  Position position
) {
  result.errors.push_back({code, message, lexeme, position});
}

void SemanticAnalyzer::promoteIntToFloat(
  std::unique_ptr<ExpressionNode>& expression
) {
  if (!expression || expression->inferredType != DataType::INT) {
    return;
  }

  const Position position = expression->pos;
  expression = std::make_unique<CastExprNode>(
    std::move(expression), DataType::FLOAT, position
  );
}

DataType SemanticAnalyzer::inferExpression(
  std::unique_ptr<ExpressionNode>& expression,
  const TableMetadata& table,
  SemanticResult& result
) const {
  if (!expression) {
    return DataType::UNKNOWN;
  }

  if (auto* identifier = dynamic_cast<IdentifierNode*>(expression.get())) {
    const ColumnMetadata* column =
      catalog.getColumn(table.name, identifier->name);

    if (!column) {
      addError(result, SemanticErrorCode::COLUMN_NOT_FOUND,
        "La columna '" + identifier->name +
        "' no existe en la tabla '" + table.name + "'.",
        identifier->name, identifier->pos);
      identifier->inferredType = DataType::UNKNOWN;
      return DataType::UNKNOWN;
    }

    identifier->inferredType = column->type;
    return column->type;
  }

  if (auto* literal = dynamic_cast<LiteralNode*>(expression.get())) {
    try {
      if (literal->inferredType == DataType::INT) {
        const auto n = std::stoll(literal->value);
        if (n < INT32_MIN || n > INT32_MAX) throw std::out_of_range("INT");
      } else if (literal->inferredType == DataType::FLOAT && !std::isfinite(std::stod(literal->value))) {
        throw std::out_of_range("FLOAT");
      }
    } catch (const std::exception&) {
      addError(result, SemanticErrorCode::INCOMPATIBLE_TYPES,
        "Literal numerico fuera de rango: " + literal->value, literal->value, literal->pos);
      literal->inferredType = DataType::UNKNOWN;
    }
    return literal->inferredType;
  }

  if (auto* cast = dynamic_cast<CastExprNode*>(expression.get())) {
    const DataType original = inferExpression(cast->expression, table, result);
    if (original == DataType::UNKNOWN) {
      return DataType::UNKNOWN;
    }
    if (original == DataType::INT && cast->targetType == DataType::FLOAT) {
      cast->inferredType = DataType::FLOAT;
      return DataType::FLOAT;
    }
    addError(result, SemanticErrorCode::INCOMPATIBLE_TYPES,
      "Conversion implicita no permitida de " +
      dataTypeToString(original) + " a " +
      dataTypeToString(cast->targetType) + ".",
      "CAST", cast->pos);
    cast->inferredType = DataType::UNKNOWN;
    return DataType::UNKNOWN;
  }

  auto* binary = dynamic_cast<BinaryExprNode*>(expression.get());
  if (!binary) {
    addError(result, SemanticErrorCode::INVALID_OPERATOR,
      "Nodo de expresion desconocido.", "?", expression->pos);
    return DataType::UNKNOWN;
  }

  DataType lhs = inferExpression(binary->left, table, result);
  DataType rhs = inferExpression(binary->right, table, result);
  binary->inferredType = DataType::UNKNOWN;

  const bool logical = binary->op == TokenType::KEYWORD_AND ||
                       binary->op == TokenType::KEYWORD_OR;
  if (logical) {
    if (lhs == DataType::UNKNOWN || rhs == DataType::UNKNOWN) {
      return DataType::UNKNOWN;
    }
    if (lhs != DataType::BOOLEAN || rhs != DataType::BOOLEAN) {
      addError(result, SemanticErrorCode::INVALID_LOGICAL_OPERAND,
        "El operador " + operatorName(binary->op) +
        " exige BOOLEAN y BOOLEAN, pero recibio " +
        dataTypeToString(lhs) + " y " + dataTypeToString(rhs) + ".",
        operatorName(binary->op), binary->pos);
      return DataType::UNKNOWN;
    }
    binary->inferredType = DataType::BOOLEAN;
    return DataType::BOOLEAN;
  }

  if (!isComparison(binary->op)) {
    addError(result, SemanticErrorCode::INVALID_OPERATOR,
      "Operador desconocido: " + operatorName(binary->op),
      operatorName(binary->op), binary->pos);
    return DataType::UNKNOWN;
  }

  if (lhs == DataType::UNKNOWN || rhs == DataType::UNKNOWN) {
    return DataType::UNKNOWN; // Evitar errores en cascada.
  }

  const bool numericPair = isNumeric(lhs) && isNumeric(rhs);
  const bool stringPair = lhs == DataType::VARCHAR && rhs == DataType::VARCHAR;
  const bool boolPair = lhs == DataType::BOOLEAN && rhs == DataType::BOOLEAN;
  const bool equality = binary->op == TokenType::OP_EQUAL ||
                        binary->op == TokenType::OP_NOT_EQUAL;

  if (!numericPair && !stringPair && !(boolPair && equality)) {
    addError(result, SemanticErrorCode::INCOMPATIBLE_TYPES,
      "Comparacion '" + operatorName(binary->op) +
      "' incompatible entre " + dataTypeToString(lhs) +
      " y " + dataTypeToString(rhs) + ".",
      operatorName(binary->op), binary->pos);
    return DataType::UNKNOWN;
  }

  // Promocion numerica representada explicitamente en el AST.
  if (numericPair && (lhs == DataType::FLOAT || rhs == DataType::FLOAT)) {
    if (lhs == DataType::INT) {
      promoteIntToFloat(binary->left);
    }
    if (rhs == DataType::INT) {
      promoteIntToFloat(binary->right);
    }
  }

  binary->inferredType = DataType::BOOLEAN;
  return DataType::BOOLEAN;
}

SemanticResult SemanticAnalyzer::analyze(SelectStmtNode& statement) const {
  SemanticResult result;

  const TableMetadata* table = catalog.getTable(statement.tableName);
  if (!table) {
    addError(result, SemanticErrorCode::TABLE_NOT_FOUND,
      "La tabla '" + statement.tableName + "' no existe en el catalogo.",
      statement.tableName, statement.tablePos);
    return result;
  }

  std::unordered_set<std::string> projected;
  bool wildcard = false;
  Position wildcardPosition{1, 1};

  for (auto& item : statement.projection) {
    if (auto* column = dynamic_cast<ColumnNode*>(item.get())) {
      const std::string key = normalize(column->name);
      if (!projected.insert(key).second) {
        addError(result, SemanticErrorCode::DUPLICATE_COLUMN,
          "La columna '" + column->name +
          "' esta repetida en SELECT.", column->name, column->pos);
      }

      const ColumnMetadata* metadata =
        catalog.getColumn(table->name, column->name);
      if (!metadata) {
        addError(result, SemanticErrorCode::COLUMN_NOT_FOUND,
          "La columna '" + column->name +
          "' no existe en la tabla '" + table->name + "'.",
          column->name, column->pos);
      } else {
        column->inferredType = metadata->type;
      }
    } else if (dynamic_cast<WildcardNode*>(item.get())) {
      wildcard = true;
      wildcardPosition = item->pos;
    } else {
      addError(result, SemanticErrorCode::INVALID_OPERATOR,
        "Elemento de proyeccion desconocido.", "?", item->pos);
    }
  }

  if (wildcard && statement.projection.size() != 1) {
    addError(result, SemanticErrorCode::INVALID_OPERATOR,
      "SELECT * no puede combinarse con columnas explicitas.",
      "*", wildcardPosition);
  }

  if (statement.whereCondition) {
    DataType whereType = inferExpression(statement.whereCondition, *table, result);
    if (whereType != DataType::BOOLEAN && whereType != DataType::UNKNOWN) {
      addError(result, SemanticErrorCode::INVALID_LOGICAL_OPERAND,
        "WHERE debe producir BOOLEAN, pero produce " +
        dataTypeToString(whereType) + ".",
        "WHERE", statement.whereCondition->pos);
    }
  }

  result.valid = result.errors.empty();
  if (!result.valid) {
    return result;
  }

  if (wildcard) {
    std::vector<std::unique_ptr<ProjectionItemNode>> expanded;
    for (const ColumnMetadata* column : catalog.getColumnsInOrdinalOrder(table->name)) {
      auto node = std::make_unique<ColumnNode>(column->name, wildcardPosition);
      node->inferredType = column->type;
      expanded.push_back(std::move(node));
    }
    statement.projection = std::move(expanded);
  }

  return result;
}


SemanticResult SemanticAnalyzer::analyze(const InsertStmtNode& stmt, tbl::Tuple& tuple) const {
  SemanticResult result;
  auto fail = [&](SemanticErrorCode code, const Token& t, const std::string& msg) {
    addError(result, code, msg, t.lexeme, t.pos);
  };
  const auto* table = catalog.getTable(stmt.table.lexeme);
  if (!table) {
    fail(SemanticErrorCode::TABLE_NOT_FOUND, stmt.table, "Tabla inexistente: " + stmt.table.lexeme);
    return result;
  }
  auto cols = catalog.getColumnsInOrdinalOrder(table->name);
  if (stmt.values.size() != cols.size() || (!stmt.columns.empty() && stmt.columns.size() != cols.size())) {
    fail(SemanticErrorCode::INCOMPATIBLE_TYPES, stmt.table, "Se requiere un valor para cada columna.");
    return result;
  }
  tuple.resize(cols.size());
  std::unordered_set<std::string> seen;
  for (std::size_t i = 0; i < stmt.values.size(); ++i) {
    std::size_t dest = i;
    if (!stmt.columns.empty()) {
      const auto& name = stmt.columns[i];
      if (!seen.insert(normalize(name.lexeme)).second) {
        fail(SemanticErrorCode::DUPLICATE_COLUMN, name, "Columna repetida: " + name.lexeme); continue;
      }
      dest = 0;
      while (dest < cols.size() && normalize(cols[dest]->name) != normalize(name.lexeme)) ++dest;
      if (dest == cols.size()) {
        fail(SemanticErrorCode::COLUMN_NOT_FOUND, name, "Columna inexistente: " + name.lexeme); continue;
      }
    }
    const Token& v = stmt.values[i];
    try {
      switch (cols[dest]->type) {
        case DataType::INT: {
          if (v.type != TokenType::INTEGER_LITERAL) throw std::invalid_argument("tipo");
          long long n = std::stoll(v.lexeme);
          if (n < INT32_MIN || n > INT32_MAX) throw std::out_of_range("INT");
          tuple[dest] = static_cast<int32_t>(n); break;
        }
        case DataType::FLOAT: {
          if (v.type != TokenType::INTEGER_LITERAL && v.type != TokenType::DECIMAL_LITERAL) throw std::invalid_argument("tipo");
          double n = std::stod(v.lexeme);
          if (!std::isfinite(n)) throw std::out_of_range("FLOAT");
          tuple[dest] = n; break;
        }
        case DataType::VARCHAR: {
          if (v.type != TokenType::STRING_LITERAL) throw std::invalid_argument("tipo");
          auto str = v.lexeme.substr(1, v.lexeme.size()-2);
          if (str.size() >= tbl::VARCHAR_WIDTH) throw std::out_of_range("VARCHAR");
          tuple[dest] = str; break;
        }
        case DataType::BOOLEAN:
          if (v.type != TokenType::BOOLEAN_LITERAL) throw std::invalid_argument("tipo");
          tuple[dest] = normalize(v.lexeme) == "true"; break;
        default: throw std::invalid_argument("tipo");
      }
    } catch (const std::exception&) {
      fail(SemanticErrorCode::INCOMPATIBLE_TYPES, v, "Valor incompatible o fuera de rango para columna '" + cols[dest]->name + "'.");
    }
  }
  result.valid = result.errors.empty();
  return result;
}

SemanticResult SemanticAnalyzer::analyze(const DDLStmtNode& stmt) const {
  SemanticResult result;
  auto fail = [&](SemanticErrorCode code, const Token& token, const std::string& msg) {
    addError(result, code, msg, token.lexeme, token.pos);
  };
  auto validName = [](const std::string& name) {
    if (name.empty() || name.size() > 63) return false;
    if (!(std::isalpha(static_cast<unsigned char>(name[0])) || name[0] == '_')) return false;
    for (unsigned char c : name) if (!(std::isalnum(c) || c == '_')) return false;
    return true;
  };
  if (!validName(stmt.name.lexeme)) fail(SemanticErrorCode::INVALID_OPERATOR, stmt.name, "Nombre invalido (maximo 63 caracteres).");
  if (stmt.kind == DDLStmtNode::Kind::CreateTable) {
    if (catalog.tableExists(stmt.name.lexeme)) fail(SemanticErrorCode::DUPLICATE_COLUMN, stmt.name, "Tabla ya existe: " + stmt.name.lexeme);
    std::unordered_set<std::string> seen;
    unsigned primaryKeys = 0;
    std::size_t bytes = 0;
    for (const auto& col : stmt.columns) {
      if (!validName(col.name.lexeme)) fail(SemanticErrorCode::INVALID_OPERATOR, col.name, "Nombre de columna invalido.");
      if (!seen.insert(normalize(col.name.lexeme)).second) fail(SemanticErrorCode::DUPLICATE_COLUMN, col.name, "Columna duplicada: " + col.name.lexeme);
      auto typeName = col.type.lexeme;
      std::transform(typeName.begin(), typeName.end(), typeName.begin(), [](unsigned char c) { return std::toupper(c); });
      try {
        auto type = dataTypeFromString(typeName);
        bytes += tbl::columnSize(type);
        if (col.primaryKey && type != DataType::INT) fail(SemanticErrorCode::INCOMPATIBLE_TYPES, col.type, "PRIMARY KEY requiere INT.");
      } catch (const std::exception&) { fail(SemanticErrorCode::INCOMPATIBLE_TYPES, col.type, "Tipo no admitido: " + col.type.lexeme); }
      if (col.primaryKey) ++primaryKeys;
    }
    if (primaryKeys > 1) fail(SemanticErrorCode::INVALID_OPERATOR, stmt.name, "Solo se admite una clave primaria.");
    if (bytes == 0 || bytes > storage::PAGE_SIZE - storage::PAGE_HEADER) fail(SemanticErrorCode::INCOMPATIBLE_TYPES, stmt.name, "Tamano de registro no admitido.");
  }
  result.valid = result.errors.empty();
  return result;
}
