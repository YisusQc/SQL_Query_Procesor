#ifndef SEMANTIC_ANALYZER_H
#define SEMANTIC_ANALYZER_H

#include "../ast/ASTNode.h"
#include "../catalog/CatalogManager.h"
#include "SemanticError.h"
#include "../storage/TupleSerializer.h"

#include <memory>
#include <string>
#include <vector>

class SemanticAnalyzer {
private:
  const CatalogManager& catalog;

  static std::string normalize(const std::string& name);
  static bool isNumeric(DataType type);
  static bool isComparison(TokenType type);
  static std::string operatorName(TokenType type);

  static void addError(
    SemanticResult& result,
    SemanticErrorCode code,
    const std::string& message,
    const std::string& lexeme,
    Position position
  );

  DataType inferExpression(
    std::unique_ptr<ExpressionNode>& expression,
    const TableMetadata& table,
    SemanticResult& result
  ) const;

  static void promoteIntToFloat(
    std::unique_ptr<ExpressionNode>& expression
  );

public:
  explicit SemanticAnalyzer(const CatalogManager& catalog);

  // Decora el AST recibido. El consumidor solamente debe utilizarlo
  // como AST semantico cuando result.valid sea true.
  SemanticResult analyze(const DDLStmtNode& statement) const;
  SemanticResult analyze(SelectStmtNode& statement) const;
  SemanticResult analyze(const InsertStmtNode& statement, tbl::Tuple& tuple) const;
};

#endif

