#include "ASTBuilder.h"

#include <stdexcept>
#include <utility>

ASTBuilder::ASTBuilder(const std::vector<Token>& tokenList)
  : tokens(tokenList) {}

const Token& ASTBuilder::current() const {
  if (tokens.empty()) {
    throw std::runtime_error("La lista de tokens esta vacia.");
  }

  if (currentIndex >= tokens.size()) {
    return tokens.back();
  }

  return tokens[currentIndex];
}

const Token& ASTBuilder::previous() const {
  if (currentIndex == 0) {
    return current();
  }

  return tokens[currentIndex - 1];
}

bool ASTBuilder::isAtEnd() const {
  return current().type == TokenType::TOKEN_EOF;
}

bool ASTBuilder::match(TokenType type) {
  if (current().type != type) {
    return false;
  }

  if (!isAtEnd()) {
    ++currentIndex;
  }

  return true;
}

const Token& ASTBuilder::expect(
  TokenType type,
  const std::string& description
) {
  if (current().type != type) {
    throwSyntaxError(
      "Se esperaba " + description +
      ", pero se encontro '" + current().lexeme + "'."
    );
  }

  const Token& token = current();

  if (!isAtEnd()) {
    ++currentIndex;
  }

  return token;
}

[[noreturn]] void ASTBuilder::throwSyntaxError(
    const std::string& message
) const {
    throw std::runtime_error(message);
}

// --------------------------------------------------
// QUERY
// QUERY -> SELECT_CLAUSE FROM_CLAUSE WHERE_OPT SEMICOLON
// --------------------------------------------------

std::unique_ptr<SelectStmtNode> ASTBuilder::parseQuery() {
  const Token& selectToken =
    expect(TokenType::KEYWORD_SELECT, "SELECT");

  auto statement = std::make_unique<SelectStmtNode>(
    "",
    selectToken.pos
  );

  parseProjection(*statement);

  expect(TokenType::KEYWORD_FROM, "FROM");

  const Token& tableToken =
    expect(TokenType::IDENTIFIER, "nombre de tabla");

  statement->tableName = tableToken.lexeme;
  statement->tablePos = tableToken.pos;

  if (match(TokenType::KEYWORD_WHERE)) {
    statement->whereCondition = parseExpression();
  }

  expect(TokenType::SEMICOLON, "';'");

  expect(TokenType::TOKEN_EOF, "fin de archivo");

  return statement;
}

// --------------------------------------------------
// PROJECTION
// PROJECTION -> STAR | COLUMN_LIST
// --------------------------------------------------

void ASTBuilder::parseProjection(
  SelectStmtNode& statement
) {
  if (match(TokenType::STAR)) {
    statement.projection.push_back(
      std::make_unique<WildcardNode>(previous().pos)
    );

    return;
  }

  const Token& firstColumn =
    expect(TokenType::IDENTIFIER, "nombre de columna");

  statement.projection.push_back(
    std::make_unique<ColumnNode>(
      firstColumn.lexeme,
      firstColumn.pos
    )
  );

  while (match(TokenType::COMMA)) {
    const Token& column =
      expect(TokenType::IDENTIFIER, "nombre de columna");

    statement.projection.push_back(
      std::make_unique<ColumnNode>(
        column.lexeme,
        column.pos
      )
    );
  }
}

// --------------------------------------------------
// EXPRESSION
// EXPRESSION -> AND_EXPRESSION OR_TAIL
// --------------------------------------------------

std::unique_ptr<ExpressionNode>
ASTBuilder::parseExpression() {
  return parseOr();
}

// --------------------------------------------------
// OR
// --------------------------------------------------

std::unique_ptr<ExpressionNode> ASTBuilder::parseOr() {
  auto expression = parseAnd();

  while (current().type == TokenType::KEYWORD_OR) {
    const Token operation = current();
    ++currentIndex;

    auto right = parseAnd();

    expression = std::make_unique<BinaryExprNode>(
      operation.type,
      std::move(expression),
      std::move(right),
      operation.pos
    );
  }

  return expression;
}

// --------------------------------------------------
// AND
// --------------------------------------------------

std::unique_ptr<ExpressionNode> ASTBuilder::parseAnd() {
  auto expression = parseCondition();

  while (current().type == TokenType::KEYWORD_AND) {
    const Token operation = current();
    ++currentIndex;

    auto right = parseCondition();

    expression = std::make_unique<BinaryExprNode>(
      operation.type,
      std::move(expression),
      std::move(right),
      operation.pos
    );
  }

  return expression;
}

// --------------------------------------------------
// CONDITION
// CONDITION -> IDENTIFIER RELATIONAL_OPERATOR VALUE
// --------------------------------------------------

std::unique_ptr<ExpressionNode>
ASTBuilder::parseCondition() {
  auto left = parseValue();

  TokenType operationType = current().type;

  const bool isRelationalOperator =
    operationType == TokenType::OP_EQUAL ||
    operationType == TokenType::OP_NOT_EQUAL ||
    operationType == TokenType::OP_LESS ||
    operationType == TokenType::OP_GREATER ||
    operationType == TokenType::OP_LESS_EQUAL ||
    operationType == TokenType::OP_GREATER_EQUAL;

  if (!isRelationalOperator) {
    throwSyntaxError(
      "Se esperaba un operador relacional."
    );
  }

  const Token operation = current();
  ++currentIndex;

  auto right = parseValue();

  return std::make_unique<BinaryExprNode>(
    operation.type,
    std::move(left),
    std::move(right),
    operation.pos
  );
}

// --------------------------------------------------
// VALUE
// VALUE -> IDENTIFIER | INTEGER | DECIMAL | STRING
// --------------------------------------------------

std::unique_ptr<ExpressionNode>
ASTBuilder::parseValue() {
  const Token& token = current();

  switch (token.type) {
    case TokenType::IDENTIFIER: {
      ++currentIndex;

      return std::make_unique<IdentifierNode>(
        token.lexeme,
        token.pos
      );
    }

    case TokenType::INTEGER_LITERAL: {
      ++currentIndex;

      return std::make_unique<LiteralNode>(
        token.lexeme,
        DataType::INT,
        token.pos
      );
    }

    case TokenType::DECIMAL_LITERAL: {
      ++currentIndex;

      return std::make_unique<LiteralNode>(
        token.lexeme,
        DataType::FLOAT,
        token.pos
      );
    }

    case TokenType::STRING_LITERAL: {
      ++currentIndex;

      return std::make_unique<LiteralNode>(
        token.lexeme,
        DataType::VARCHAR,
        token.pos
      );
    }

    case TokenType::BOOLEAN_LITERAL: {
      ++currentIndex;

      return std::make_unique<LiteralNode>(
        token.lexeme,
        DataType::BOOLEAN,
        token.pos
      );
    }

    default:
      throwSyntaxError(
        "Se esperaba un identificador o literal, "
        "pero se encontro '" + token.lexeme + "'."
      );
  }
}

// --------------------------------------------------
// BUILD
// --------------------------------------------------

ASTBuildResult ASTBuilder::build() {
  ASTBuildResult result;

  currentIndex = 0;

  try {
    result.ast = parseQuery();
    result.success = true;
  }
  catch (const std::exception& e) {
    result.success = false;
    result.error = e.what();
    result.errorPosition = current().pos;
    result.ast.reset();
  }

  return result;
}

