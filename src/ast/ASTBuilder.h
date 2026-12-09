#ifndef AST_BUILDER_H
#define AST_BUILDER_H

#include <memory>
#include <string>
#include <vector>

#include "../common/Token.h"
#include "ASTNode.h"

struct ASTBuildResult {
  std::unique_ptr<SelectStmtNode> ast;

  bool success = false;
  std::string error;
  Position errorPosition{1, 1};
};

class ASTBuilder {
private:
  const std::vector<Token>& tokens;
  std::size_t currentIndex = 0;

  const Token& current() const;
  const Token& previous() const;

  bool match(TokenType type);
  const Token& expect(
    TokenType type,
    const std::string& description
  );

  bool isAtEnd() const;

  std::unique_ptr<SelectStmtNode> parseQuery();

  void parseProjection(SelectStmtNode& statement);

  std::unique_ptr<ExpressionNode> parseExpression();
  std::unique_ptr<ExpressionNode> parseOr();
  std::unique_ptr<ExpressionNode> parseAnd();
  std::unique_ptr<ExpressionNode> parseCondition();
  std::unique_ptr<ExpressionNode> parseValue();

  [[noreturn]] void throwSyntaxError(
    const std::string& message
  ) const;

public:
  explicit ASTBuilder(const std::vector<Token>& tokenList);

  ASTBuildResult build();
};

#endif

