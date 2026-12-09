#include "TestSupport.h"

#include "../src/lexer/Lexer.h"
#include "../src/parser/Grammar.h"
#include "../src/parser/FirstFollow.h"
#include "../src/parser/ParsingTable.h"
#include "../src/parser/Parser.h"
#include "../src/ast/ASTPrinter.h"

#include <iostream>
#include <string>

using namespace TestSupport;

int main() {
  std::cout << "\n========== PRUEBAS PARSER + AST ==========\n";

  Grammar grammar;
  FirstFollow firstFollow(grammar);
  ParsingTable table(grammar, firstFollow);

  // Ejecuta el pipeline lexico y sintactico.
  auto analyze = [&](const std::string& sql) -> ParseResult {
    Lexer lexer(sql);
    auto tokens = lexer.tokenize();

    Parser parser(tokens, table, grammar);
    return parser.parse(false);
  };

  // ----------------------------------------
  // 1. Consulta valida con AND y OR
  // ----------------------------------------

  auto result = analyze(
    "SELECT nombre, edad FROM estudiantes "
    "WHERE edad >= 18 AND promedio > 14.5 "
    "OR nombre = 'Ana';"
  );

  check(
    result.accepted && result.ast != nullptr,
    "El parser genera AST para una consulta valida"
  );

  if (result.ast) {
    check(
      result.ast->tableName == "estudiantes",
      "El AST conserva la tabla FROM"
    );

    check(
      result.ast->projection.size() == 2,
      "El AST conserva ambas columnas"
    );

    const auto* orNode =
      dynamic_cast<const BinaryExprNode*>(
        result.ast->whereCondition.get()
      );

    check(
      orNode != nullptr &&
      orNode->op == TokenType::KEYWORD_OR,
      "OR es la raiz de la expresion"
    );

    if (orNode) {
      const auto* andNode =
        dynamic_cast<const BinaryExprNode*>(
          orNode->left.get()
        );

      check(
        andNode != nullptr &&
        andNode->op == TokenType::KEYWORD_AND,
        "AND tiene mayor precedencia que OR"
      );
    }

    std::cout << "\nAST construido por el parser LL(1):\n";
    ASTPrinter::print(*result.ast, std::cout);
  }

  // ----------------------------------------
  // 2. SELECT *
  // ----------------------------------------

  auto wildcard = analyze(
    "SELECT * FROM estudiantes;"
  );

  check(
    wildcard.accepted &&
    wildcard.ast != nullptr &&
    wildcard.ast->projection.size() == 1,
    "Construye AST para SELECT *"
  );

  if (wildcard.ast && !wildcard.ast->projection.empty()) {
    check(
      dynamic_cast<WildcardNode*>(
        wildcard.ast->projection[0].get()
      ) != nullptr,
      "Representa STAR como WildcardNode"
    );
  }

  // ----------------------------------------
  // 3. Error sintactico
  // ----------------------------------------

  auto syntaxError = analyze(
    "SELECT FROM estudiantes;"
  );

  check(
    !syntaxError.accepted &&
    syntaxError.ast == nullptr,
    "No construye AST ante error sintactico"
  );

  // ----------------------------------------
  // 4. Error lexico
  // ----------------------------------------

  auto lexicalError = analyze(
    "SELECT @ FROM estudiantes;"
  );

  check(
    !lexicalError.accepted &&
    lexicalError.ast == nullptr,
    "No construye AST ante error lexico"
  );

  // ----------------------------------------
  // 5. Consulta sin WHERE
  // ----------------------------------------

  auto noWhere = analyze(
    "SELECT nombre FROM estudiantes;"
  );

  check(
    noWhere.accepted &&
    noWhere.ast != nullptr &&
    noWhere.ast->whereCondition == nullptr,
    "Representa WHERE opcional correctamente"
  );

  summary();

  return failed == 0 ? 0 : 1;
}

