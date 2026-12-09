#include "ASTPrinter.h"

#include <ostream>

#include "../catalog/DataType.h"

void ASTPrinter::printIndent(
  std::ostream& output,
  int depth
) {
  for (int i = 0; i < depth; ++i) {
    output << "  ";
  }
}

std::string ASTPrinter::operatorToString(TokenType type) {
  switch (type) {
    case TokenType::OP_EQUAL:         return "=";
    case TokenType::OP_NOT_EQUAL:     return "<>";
    case TokenType::OP_LESS:          return "<";
    case TokenType::OP_GREATER:       return ">";
    case TokenType::OP_LESS_EQUAL:    return "<=";
    case TokenType::OP_GREATER_EQUAL: return ">=";
    case TokenType::KEYWORD_AND:      return "AND";
    case TokenType::KEYWORD_OR:       return "OR";
    default:               return "UNKNOWN_OPERATOR";
  }
}

void ASTPrinter::printExpression(
  const ExpressionNode* expression,
  std::ostream& output,
  int depth
) {
  if (expression == nullptr) {
    return;
  }

  printIndent(output, depth);

  if (const auto* identifier =
      dynamic_cast<const IdentifierNode*>(expression)) {

    output << "Identifier: " << identifier->name
           << " [" << dataTypeToString(identifier->inferredType)
           << "]"
           << " (" << identifier->pos.line
           << ":" << identifier->pos.column << ")\n";

    return;
  }

  if (const auto* literal =
      dynamic_cast<const LiteralNode*>(expression)) {

    output << "Literal: " << literal->value
           << " [" << dataTypeToString(literal->inferredType)
           << "]"
           << " (" << literal->pos.line
           << ":" << literal->pos.column << ")\n";

    return;
  }

  if (const auto* cast =
      dynamic_cast<const CastExprNode*>(expression)) {

    output << "ImplicitCast: "
           << dataTypeToString(cast->targetType)
           << " ["
           << dataTypeToString(cast->inferredType)
           << "]"
           << " ("
           << cast->pos.line
           << ":"
           << cast->pos.column
           << ")\n";

    printExpression(
      cast->expression.get(),
      output,
      depth + 1
    );

    return;
  }

  if (const auto* binary =
      dynamic_cast<const BinaryExprNode*>(expression)) {

    output << "Operator: "
           << operatorToString(binary->op)
           << " [" << dataTypeToString(binary->inferredType)
           << "]"
           << " (" << binary->pos.line
           << ":" << binary->pos.column << ")\n";

    printExpression(binary->left.get(), output, depth + 1);
    printExpression(binary->right.get(), output, depth + 1);

    return;
  }

  output << "Unknown expression node\n";
}

void ASTPrinter::printProjection(
  const ProjectionItemNode* item,
  std::ostream& output,
  int depth
) {
  if (item == nullptr) {
    return;
  }

  printIndent(output, depth);

  if (const auto* column =
      dynamic_cast<const ColumnNode*>(item)) {

    output << "Column: " << column->name
           << " [" << dataTypeToString(column->inferredType)
           << "]"
           << " (" << column->pos.line
           << ":" << column->pos.column << ")\n";

    return;
  }

  if (dynamic_cast<const WildcardNode*>(item)) {
    output << "Wildcard: *\n";
    return;
  }

  output << "Unknown projection node\n";
}

void ASTPrinter::print(
  const SelectStmtNode& statement,
  std::ostream& output
) {
  output << "SelectStmt\n";

  output << "  Table: " << statement.tableName << '\n';

  output << "  Projection\n";

  for (const auto& item : statement.projection) {
    printProjection(item.get(), output, 2);
  }

  if (statement.whereCondition) {
    output << "  Where\n";

    printExpression(
      statement.whereCondition.get(),
      output,
      2
    );
  }
  else {
    output << "  Where: <none>\n";
  }
}

