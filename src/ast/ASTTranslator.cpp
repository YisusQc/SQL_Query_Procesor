#include "ASTTranslator.h"

#include <stdexcept>
#include <utility>

namespace {

void requireRule(const ParseTreeNode& node, int rule) {
  if (node.productionId != rule) {
    throw std::logic_error(
      "Produccion inesperada en el AST: P" +
      std::to_string(node.productionId)
    );
  }
}

}

// ------------------------------------------
// P1: QUERY
// ------------------------------------------

std::unique_ptr<SelectStmtNode> ASTTranslator::build(
  const ParseTreeNode& root
) const {
  requireRule(root, 1);

  const ParseTreeNode& selectClause = root.child(0);
  const ParseTreeNode& fromClause = root.child(1);
  const ParseTreeNode& whereOpt = root.child(2);

  requireRule(selectClause, 2);
  requireRule(fromClause, 8);

  const Token& selectToken =
    selectClause.child(0).token();

  const Token& tableToken =
    fromClause.child(1).token();

  auto statement = std::make_unique<SelectStmtNode>(
    tableToken.lexeme,
    selectToken.pos
  );

  statement->tablePos = tableToken.pos;

  appendProjection(
    selectClause.child(1),
    statement->projection
  );

  // P9: WHERE expression
  if (whereOpt.productionId == 9) {
    statement->whereCondition =
      expression(whereOpt.child(1));
  }
  // P10: epsilon
  else {
    requireRule(whereOpt, 10);
  }

  return statement;
}

// ------------------------------------------
// P3-P7: PROJECTION / COLUMN_LIST / COLUMN_TAIL
// ------------------------------------------

void ASTTranslator::appendProjection(
  const ParseTreeNode& projection,
  std::vector<std::unique_ptr<ProjectionItemNode>>& items
) {
  // P3: PROJECTION -> STAR
  if (projection.productionId == 3) {
    const Token& star = projection.child(0).token();

    items.push_back(
      std::make_unique<WildcardNode>(star.pos)
    );

    return;
  }

  // P4: PROJECTION -> COLUMN_LIST
  requireRule(projection, 4);

  const ParseTreeNode& columns = projection.child(0);

  // P5: COLUMN_LIST -> IDENTIFIER COLUMN_TAIL
  requireRule(columns, 5);

  const Token& first = columns.child(0).token();

  items.push_back(
    std::make_unique<ColumnNode>(
      first.lexeme,
      first.pos
    )
  );

  const ParseTreeNode* tail = &columns.child(1);

  // P6: COLUMN_TAIL -> COMMA IDENTIFIER COLUMN_TAIL
  while (tail->productionId == 6) {
    const Token& column = tail->child(1).token();

    items.push_back(
      std::make_unique<ColumnNode>(
        column.lexeme,
        column.pos
      )
    );

    tail = &tail->child(2);
  }

  // P7: COLUMN_TAIL -> epsilon
  requireRule(*tail, 7);
}

// ------------------------------------------
// P11-P13: EXPRESSION / OR_TAIL
// ------------------------------------------

std::unique_ptr<ExpressionNode> ASTTranslator::expression(
  const ParseTreeNode& node
) {
  requireRule(node, 11);

  auto left = andExpression(node.child(0));

  const ParseTreeNode* tail = &node.child(1);

  // P12: OR_TAIL -> OR AND_EXPRESSION OR_TAIL
  while (tail->productionId == 12) {
    const Token& op = tail->child(0).token();

    auto right = andExpression(tail->child(1));

    left = std::make_unique<BinaryExprNode>(
      op.type,
      std::move(left),
      std::move(right),
      op.pos
    );

    tail = &tail->child(2);
  }

  // P13: OR_TAIL -> epsilon
  requireRule(*tail, 13);

  return left;
}

// ------------------------------------------
// P14-P16: AND_EXPRESSION / AND_TAIL
// ------------------------------------------

std::unique_ptr<ExpressionNode> ASTTranslator::andExpression(
  const ParseTreeNode& node
) {
  requireRule(node, 14);

  auto left = condition(node.child(0));

  const ParseTreeNode* tail = &node.child(1);

  // P15: AND_TAIL -> AND CONDITION AND_TAIL
  while (tail->productionId == 15) {
    const Token& op = tail->child(0).token();

    auto right = condition(tail->child(1));

    left = std::make_unique<BinaryExprNode>(
      op.type,
      std::move(left),
      std::move(right),
      op.pos
    );

    tail = &tail->child(2);
  }

  // P16: AND_TAIL -> epsilon
  requireRule(*tail, 16);

  return left;
}

// ------------------------------------------
// P17-P23: CONDITION / RELATIONAL_OPERATOR
// ------------------------------------------

std::unique_ptr<ExpressionNode> ASTTranslator::condition(
  const ParseTreeNode& node
) {
  requireRule(node, 17);

  const Token& leftToken = node.child(0).token();

  auto left = std::make_unique<IdentifierNode>(
    leftToken.lexeme,
    leftToken.pos
  );

  // El operador relacional es un no terminal
  // cuyo unico hijo es el token del operador.
  const Token& op = node.child(1).child(0).token();

  auto right = value(node.child(2));

  return std::make_unique<BinaryExprNode>(
    op.type,
    std::move(left),
    std::move(right),
    op.pos
  );
}

// ------------------------------------------
// P24-P27: VALUE
// ------------------------------------------

std::unique_ptr<ExpressionNode> ASTTranslator::value(
  const ParseTreeNode& node
) {
  const Token& token = node.child(0).token();

  switch (node.productionId) {
    case 24:
      return std::make_unique<IdentifierNode>(
        token.lexeme,
        token.pos
      );

    case 25:
      return std::make_unique<LiteralNode>(
        token.lexeme,
        DataType::INT,
        token.pos
      );

    case 26:
      return std::make_unique<LiteralNode>(
        token.lexeme,
        DataType::FLOAT,
        token.pos
      );

    case 27:
      return std::make_unique<LiteralNode>(
        token.lexeme,
        DataType::VARCHAR,
        token.pos
      );

    case 28:
      return std::make_unique<LiteralNode>(
        token.lexeme,
        DataType::BOOLEAN,
        token.pos
      );

    default:
      throw std::logic_error(
        "Produccion VALUE invalida."
      );
  }
}


std::unique_ptr<InsertStmtNode> ASTTranslator::buildInsert(const ParseTreeNode& root) const {
  requireRule(root, 29);
  auto stmt = std::make_unique<InsertStmtNode>(root.child(0).token().pos);
  stmt->table = root.child(2).token();
  const auto& opt = root.child(3);
  if (opt.productionId == 30) {
    const auto& cols = opt.child(1);
    stmt->columns.push_back(cols.child(0).token());
    const ParseTreeNode* tail = &cols.child(1);
    while (tail->productionId == 6) {
      stmt->columns.push_back(tail->child(1).token());
      tail = &tail->child(2);
    }
    requireRule(*tail, 7);
  } else requireRule(opt, 31);
  const auto& vals = root.child(6);
  requireRule(vals, 32);
  stmt->values.push_back(vals.child(0).child(0).token());
  const ParseTreeNode* tail = &vals.child(1);
  while (tail->productionId == 33) {
    stmt->values.push_back(tail->child(1).child(0).token());
    tail = &tail->child(2);
  }
  requireRule(*tail, 34);
  return stmt;
}

std::unique_ptr<DDLStmtNode> ASTTranslator::buildDDL(const ParseTreeNode& root) const {
  if (root.productionId == 40) {
    auto node = std::make_unique<DDLStmtNode>(DDLStmtNode::Kind::Use, root.child(0).token().pos);
    node->name = root.child(1).token();
    return node;
  }
  requireRule(root, 39);
  const auto& body = root.child(1);
  auto kind = body.productionId == 41 ? DDLStmtNode::Kind::CreateDatabase : DDLStmtNode::Kind::CreateTable;
  auto node = std::make_unique<DDLStmtNode>(kind, root.child(0).token().pos);
  node->name = body.child(1).token();
  if (kind == DDLStmtNode::Kind::CreateTable) {
    requireRule(body, 42);
    auto append = [&](const ParseTreeNode& def) {
      requireRule(def, 43);
      node->columns.push_back({def.child(0).token(), def.child(1).token(), def.child(2).productionId == 46});
    };
    append(body.child(3));
    const ParseTreeNode* tail = &body.child(4);
    while (tail->productionId == 44) { append(tail->child(1)); tail = &tail->child(2); }
    requireRule(*tail, 45);
  }
  return node;
}
