#include <cassert>
#include <iostream>
#include <memory>
#include <vector>

#include "../src/ast/ASTBuilder.h"
#include "../src/ast/ASTPrinter.h"
#include "../src/lexer/Lexer.h"

int main() {
  const std::string query =
    "SELECT nombre, edad FROM estudiantes "
    "WHERE edad >= 18 AND promedio > 14.5;";

  Lexer lexer(query);

  auto tokens = lexer.tokenize();

  // No construir AST si hay errores léxicos.
  for (const auto& token : tokens) {
    assert(token.type != TokenType::TOKEN_ERROR);
  }

  ASTBuilder builder(tokens);
  ASTBuildResult result = builder.build();

  assert(result.success);
  assert(result.ast != nullptr);

  // Comprobar tabla.
  assert(result.ast->tableName == "estudiantes");

  // Comprobar proyección.
  assert(result.ast->projection.size() == 2);

  const auto* firstColumn =
    dynamic_cast<const ColumnNode*>(
      result.ast->projection[0].get()
    );

  const auto* secondColumn =
    dynamic_cast<const ColumnNode*>(
      result.ast->projection[1].get()
    );

  assert(firstColumn != nullptr);
  assert(secondColumn != nullptr);

  assert(firstColumn->name == "nombre");
  assert(secondColumn->name == "edad");

  // Comprobar expresión WHERE.
  assert(result.ast->whereCondition != nullptr);

  const auto* andExpression =
    dynamic_cast<const BinaryExprNode*>(
      result.ast->whereCondition.get()
    );

  assert(andExpression != nullptr);
  assert(andExpression->op == TokenType::KEYWORD_AND);

  const auto* leftComparison =
    dynamic_cast<const BinaryExprNode*>(
      andExpression->left.get()
    );

  const auto* rightComparison =
    dynamic_cast<const BinaryExprNode*>(
      andExpression->right.get()
    );

  assert(leftComparison != nullptr);
  assert(rightComparison != nullptr);

  assert(leftComparison->op == TokenType::OP_GREATER_EQUAL);
  assert(rightComparison->op == TokenType::OP_GREATER);

  // Mostrar AST.
  std::cout << "\nAST generado:\n\n";

  ASTPrinter::print(*result.ast, std::cout);

  // Probar SELECT *.
  const std::string wildcardQuery =
    "SELECT * FROM estudiantes;";

  Lexer wildcardLexer(wildcardQuery);
  auto wildcardTokens = wildcardLexer.tokenize();

  ASTBuilder wildcardBuilder(wildcardTokens);
  auto wildcardResult = wildcardBuilder.build();

  assert(wildcardResult.success);
  assert(wildcardResult.ast->projection.size() == 1);

  assert(
    dynamic_cast<WildcardNode*>(
      wildcardResult.ast->projection[0].get()
    ) != nullptr
  );

  std::cout << "\nPruebas del AST superadas.\n";

  return 0;
}

