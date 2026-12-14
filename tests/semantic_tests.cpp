#include "TestSupport.h"
#include "../src/lexer/Lexer.h"
#include "../src/parser/Grammar.h"
#include "../src/parser/FirstFollow.h"
#include "../src/parser/ParsingTable.h"
#include "../src/parser/Parser.h"
#include "../src/catalog/CatalogManager.h"
#include "../src/semantic/SemanticAnalyzer.h"

#include <memory>
#include <string>

using namespace TestSupport;

struct Pipeline {
  Grammar grammar;
  FirstFollow firstFollow;
  ParsingTable table;
  CatalogManager catalog;

  Pipeline() : firstFollow(grammar), table(grammar, firstFollow) {}

  ParseResult parse(const std::string& sql) {
    Lexer lexer(sql);
    auto tokens = lexer.tokenize();
    Parser parser(tokens, table, grammar);
    return parser.parse(false, false);
  }
};

int main() {
  Pipeline p;
  check(p.firstFollow.isLL1(), "La gramatica extendida sigue siendo LL(1)");
  check(p.table.isValid(), "La tabla LL(1) extendida no tiene conflictos");
  check(p.grammar.getProductions().size() == 47, "Existen 47 producciones (SELECT, INSERT y DDL)");
  check(p.catalog.loadFromFile("catalog/schema.json"), "Carga el catalogo");

  SemanticAnalyzer analyzer(p.catalog);

  auto valid = p.parse(
    "SELECT nombre, edad FROM estudiantes "
    "WHERE edad >= 18 AND promedio > 14.5;"
  );
  check(valid.accepted && valid.ast != nullptr, "Consulta valida genera AST");
  if (valid.ast) {
    auto semantic = analyzer.analyze(*valid.ast);
    check(semantic.valid, "Comparaciones numericas y AND validos");
    auto* name = dynamic_cast<ColumnNode*>(valid.ast->projection[0].get());
    check(name && name->inferredType == DataType::VARCHAR,
        "Columna nombre inferida como VARCHAR");
    auto* andExpr = dynamic_cast<BinaryExprNode*>(valid.ast->whereCondition.get());
    check(andExpr && andExpr->inferredType == DataType::BOOLEAN,
        "AND tiene tipo BOOLEAN");
  }

  auto wildcard = p.parse("SELECT * FROM estudiantes;");
  check(wildcard.accepted && wildcard.ast != nullptr, "Parsea SELECT *");
  if (wildcard.ast) {
    auto semantic = analyzer.analyze(*wildcard.ast);
    check(semantic.valid, "SELECT * es semanticamente valido");
    check(wildcard.ast->projection.size() == 5, "SELECT * expande cinco columnas");
    auto* first = dynamic_cast<ColumnNode*>(wildcard.ast->projection[0].get());
    auto* last = dynamic_cast<ColumnNode*>(wildcard.ast->projection[4].get());
    check(first && first->name == "id" &&
        last && last->name == "activo", "Expansion respeta el ordinal");
  }

  auto promoted = p.parse("SELECT promedio FROM estudiantes WHERE promedio >= 14;");
  if (promoted.ast) {
    auto semantic = analyzer.analyze(*promoted.ast);
    check(semantic.valid, "Promocion numerica INT -> FLOAT admitida");
    auto* comparison = dynamic_cast<BinaryExprNode*>(promoted.ast->whereCondition.get());
    auto* cast = comparison
      ? dynamic_cast<CastExprNode*>(comparison->right.get()) : nullptr;
    check(cast && cast->targetType == DataType::FLOAT,
        "La promocion aparece como CastExprNode en el AST");
} else {
    check(false, "La consulta de promocion numerica parsea");
  }

  auto boolean = p.parse("select nombre from estudiantes where activo = true;");
  check(boolean.accepted && boolean.ast != nullptr,
      "TRUE en minusculas se reconoce lexical y sintacticamente");
  if (boolean.ast) {
    auto semantic = analyzer.analyze(*boolean.ast);
    check(semantic.valid, "Comparacion BOOLEAN = BOOLEAN valida");
  }

  auto notTable = p.parse("SELECT nombre FROM profesores;");
  check(notTable.accepted && notTable.ast != nullptr, "Tabla inexistente supera la sintaxis y se valida semanticamente");
  if (notTable.ast) {
    auto semantic = analyzer.analyze(*notTable.ast);
    check(!semantic.valid && !semantic.errors.empty() &&
        semantic.errors[0].code == SemanticErrorCode::TABLE_NOT_FOUND,
        "Reporta tabla inexistente");
    check(semantic.errors[0].pos.line == 1 &&
        semantic.errors[0].pos.column == 20,
        "El error de tabla conserva columna original");
  }

  auto notColumn = p.parse("SELECT telefono FROM estudiantes;");
  check(notColumn.accepted && notColumn.ast != nullptr, "Columna inexistente supera la sintaxis y se valida semanticamente");
  if (notColumn.ast) {
    auto semantic = analyzer.analyze(*notColumn.ast);
    check(!semantic.valid && !semantic.errors.empty() &&
        semantic.errors[0].code == SemanticErrorCode::COLUMN_NOT_FOUND,
        "Reporta columna inexistente");
  }

  auto duplicate = p.parse("SELECT nombre, NOMBRE FROM estudiantes;");
  check(duplicate.accepted && duplicate.ast != nullptr, "Proyeccion repetida supera la sintaxis y se valida semanticamente");
  if (duplicate.ast) {
    auto semantic = analyzer.analyze(*duplicate.ast);
    check(!semantic.valid && !semantic.errors.empty() &&
        semantic.errors[0].code == SemanticErrorCode::DUPLICATE_COLUMN,
        "Detecta columnas proyectadas repetidas sin case-sensitive");
  }

  auto incompatible = p.parse("SELECT nombre FROM estudiantes WHERE edad = 'veinte';");
  check(incompatible.accepted && incompatible.ast != nullptr, "Comparacion de tipos distintos supera la sintaxis");
  if (incompatible.ast) {
    auto semantic = analyzer.analyze(*incompatible.ast);
    check(!semantic.valid && !semantic.errors.empty() &&
        semantic.errors[0].code == SemanticErrorCode::INCOMPATIBLE_TYPES,
        "Rechaza INT = VARCHAR");
  }

  auto boolOrdering = p.parse("SELECT activo FROM estudiantes WHERE activo > false;");
  check(boolOrdering.accepted && boolOrdering.ast != nullptr, "Comparacion booleana relacional supera la sintaxis");
  if (boolOrdering.ast) {
    auto semantic = analyzer.analyze(*boolOrdering.ast);
    check(!semantic.valid && !semantic.errors.empty() &&
        semantic.errors[0].code == SemanticErrorCode::INCOMPATIBLE_TYPES,
        "Rechaza BOOLEAN > BOOLEAN");
  }

  auto wrongScope = p.parse("SELECT creditos FROM estudiantes;");
  check(wrongScope.accepted && wrongScope.ast != nullptr, "Columna fuera de alcance supera la sintaxis");
  if (wrongScope.ast) {
    auto semantic = analyzer.analyze(*wrongScope.ast);
    check(!semantic.valid && !semantic.errors.empty() &&
        semantic.errors[0].code == SemanticErrorCode::COLUMN_NOT_FOUND,
        "La columna de otra tabla no pertenece a FROM");
  }

  auto lexical = p.parse("SELECT @ FROM estudiantes;");
  check(!lexical.accepted && !lexical.ast,
      "El error lexico bloquea la semantica");

  auto syntax = p.parse("SELECT FROM estudiantes;");
  check(!syntax.accepted && !syntax.ast,
      "El error sintactico bloquea la semantica");

  summary();
  return failed == 0 ? 0 : 1;
}

