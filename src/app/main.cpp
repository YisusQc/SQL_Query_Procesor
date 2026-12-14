#include "../lexer/Lexer.h"
#include "../parser/Grammar.h"
#include "../parser/FirstFollow.h"
#include "../parser/ParsingTable.h"
#include "../parser/Parser.h"
#include "../ast/ASTPrinter.h"
#include "../catalog/CatalogManager.h"
#include "../semantic/SemanticAnalyzer.h"

#include <iostream>
#include <fstream>
#include <iterator>
#include <string>

int main(int argc, char* argv[]) {

  std::string query;

  // 1. Obtener la consulta

  if (argc > 1) {

    std::ifstream file(argv[1]);

    if (!file.is_open()) {
      std::cerr << "No se pudo abrir el archivo: " << argv[1] << "\n";

      return 1;
    }

    query.assign(
      std::istreambuf_iterator<char>(file),
      std::istreambuf_iterator<char>()
    );

  } else {

    std::cout << "Ingrese una consulta SQL:\n";

    query.assign(
      std::istreambuf_iterator<char>(std::cin),
      std::istreambuf_iterator<char>()
    );
  }

  if (query.empty()) {
    std::cerr << "No se proporcionó ninguna consulta.\n";
    return 1;
  }

  // 2. Analisis lexico

  Lexer lexer(query);
  auto tokens = lexer.tokenize();

  // 3. Preparar la gramatica LL(1)

  Grammar grammar;

  FirstFollow firstFollow(grammar);

  if (!firstFollow.isLL1()) {
    std::cerr << "Error: la gramática presenta conflictos LL(1).\n";
    return 1;
  }

  // 4. Construir la tabla predictiva

  ParsingTable parsingTable(grammar, firstFollow);

  if (!parsingTable.isValid()) {
    std::cerr << "Error: la tabla predictiva no es válida.\n";
    return 1;
  }

  // 5. Analisis sintáctico

  Parser parser(tokens, parsingTable, grammar);

  ParseResult result = parser.parse(false, true);

  // 6. Resultado

  if (!result.accepted || (!result.ast && !result.insertAst && !result.ddlAst)) {
    return 1;
  }

  CatalogManager catalog;

  if (!catalog.loadFromFile("catalog/schema.json")) {
    std::cerr << "Error de catalogo: " << catalog.getLastError() << '\n';
    return 1;
  }

  SemanticAnalyzer analyzer(catalog);

  tbl::Tuple tuple;
  SemanticResult semantic = result.ddlAst ? analyzer.analyze(*result.ddlAst) : (result.insertAst ? analyzer.analyze(*result.insertAst, tuple) : analyzer.analyze(*result.ast));

  if (!semantic.valid) {
    for (const auto& error : semantic.errors) {
      std::cerr << "Error semantico ["
          << error.pos.line << ":"
          << error.pos.column << "] "
          << error.message << '\n';
    }

    return 1;
  }

  std::cout << "\n========== AST DECORADO ==========\n";
  if (result.ast) ASTPrinter::print(*result.ast, std::cout);
  else if (result.insertAst) std::cout << "INSERT INTO " << result.insertAst->table.lexeme << " (" << tuple.size() << " valores)\n";
  else std::cout << "DDL " << result.ddlAst->name.lexeme << "\n";
  std::cout << "\nConsulta semanticamente valida.\n";

  return 1;
}

