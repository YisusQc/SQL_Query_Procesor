#include "SemanticAnalyzer.h"

#include <algorithm>
#include <cctype>
#include <unordered_set>
#include <utility>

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

