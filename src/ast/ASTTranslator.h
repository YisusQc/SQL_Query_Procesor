#ifndef AST_TRANSLATOR_H
#define AST_TRANSLATOR_H

#include "ASTNode.h"
#include "../parser/ParseTree.h"

#include <memory>
#include <vector>

class ASTTranslator {
private:
  static void appendProjection(
    const ParseTreeNode& projection,
    std::vector<std::unique_ptr<ProjectionItemNode>>& items
  );

  static std::unique_ptr<ExpressionNode> expression(
    const ParseTreeNode& node
  );

  static std::unique_ptr<ExpressionNode> andExpression(
    const ParseTreeNode& node
  );

  static std::unique_ptr<ExpressionNode> condition(
    const ParseTreeNode& node
  );

  static std::unique_ptr<ExpressionNode> value(
    const ParseTreeNode& node
  );

public:
std::unique_ptr<DDLStmtNode> buildDDL(const ParseTreeNode& root) const;
std::unique_ptr<InsertStmtNode> buildInsert(const ParseTreeNode& root) const;
std::unique_ptr<SelectStmtNode> build(
  const ParseTreeNode& root
) const;
};

#endif

