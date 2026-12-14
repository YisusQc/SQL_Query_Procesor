#ifndef AST_NODE_H
#define AST_NODE_H

#include <memory>
#include <string>
#include <vector>
#include <utility>

#include "../common/Token.h"
#include "../catalog/DataType.h"

// --------------------------------------------------
// Nodo base
// --------------------------------------------------

class ASTNode {
public:
  Position pos;

  explicit ASTNode(Position position)
    : pos(position) {}

  virtual ~ASTNode() = default;
};

// --------------------------------------------------
// Expresiones
// --------------------------------------------------

class ExpressionNode : public ASTNode {
public:
  DataType inferredType = DataType::UNKNOWN;

  explicit ExpressionNode(Position position)
    : ASTNode(position) {}
};

// --------------------------------------------------
// Identificador: nombre de columna
// --------------------------------------------------

class IdentifierNode : public ExpressionNode {
public:
  std::string name;

  IdentifierNode(
    const std::string& identifier,
    Position position
  )
    : ExpressionNode(position),
      name(identifier) {}
};

// --------------------------------------------------
// Literal: entero, decimal o cadena
// --------------------------------------------------

class LiteralNode : public ExpressionNode {
public:
  std::string value;

  LiteralNode(
    const std::string& literal,
    DataType type,
    Position position
  )
    : ExpressionNode(position),
      value(literal) {
    inferredType = type;
  }
};

// Este nodo permite conservar el operando original y representar su conversión sin destruir información.

class CastExprNode : public ExpressionNode {
public:
  std::unique_ptr<ExpressionNode> expression;
  DataType targetType;

  CastExprNode(
    std::unique_ptr<ExpressionNode> inner,
    DataType target,
    Position position
  )
    : ExpressionNode(position),
      expression(std::move(inner)),
      targetType(target) {

    inferredType = target;
  }
};

// --------------------------------------------------
// Expresión binaria: comparación, AND, OR
// --------------------------------------------------

class BinaryExprNode : public ExpressionNode {
public:
  TokenType op;

  std::unique_ptr<ExpressionNode> left;
  std::unique_ptr<ExpressionNode> right;

  BinaryExprNode(
    TokenType operation,
    std::unique_ptr<ExpressionNode> lhs,
    std::unique_ptr<ExpressionNode> rhs,
    Position position
  )
    : ExpressionNode(position),
      op(operation),
      left(std::move(lhs)),
      right(std::move(rhs)) {}
};

// --------------------------------------------------
// Elementos de la proyección SELECT
// --------------------------------------------------

class ProjectionItemNode : public ASTNode {
public:
  explicit ProjectionItemNode(Position position)
    : ASTNode(position) {}
};

class ColumnNode : public ProjectionItemNode {
public:
  std::string name;

  // Se completará durante el análisis semántico.
  DataType inferredType = DataType::UNKNOWN;

  ColumnNode(
    const std::string& columnName,
    Position position
  )
    : ProjectionItemNode(position),
      name(columnName) {}
};

class WildcardNode : public ProjectionItemNode {
public:
  explicit WildcardNode(Position position)
    : ProjectionItemNode(position) {}
};

// --------------------------------------------------
// SELECT completo
// --------------------------------------------------

class SelectStmtNode : public ASTNode {
public:
  std::string tableName;

  // Posicion del identificador despues de FROM.
  Position tablePos{1, 1};

  std::vector<std::unique_ptr<ProjectionItemNode>> projection;

  std::unique_ptr<ExpressionNode> whereCondition;

  SelectStmtNode(
    const std::string& table,
    Position position
  )
    : ASTNode(position),
      tableName(table) {}
};

class InsertStmtNode : public ASTNode {
public:
  Token table;
  std::vector<Token> columns;
  std::vector<Token> values;
  explicit InsertStmtNode(Position position) : ASTNode(position) {}
};

struct ColumnDefinition {
  Token name;
  Token type;
  bool primaryKey = false;
};

class DDLStmtNode : public ASTNode {
public:
  enum class Kind { CreateDatabase, CreateTable, Use } kind;
  Token name;
  std::vector<ColumnDefinition> columns;
  DDLStmtNode(Kind k, Position position) : ASTNode(position), kind(k) {}
};

#endif

