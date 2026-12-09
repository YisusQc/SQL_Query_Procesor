#ifndef AST_PRINTER_H
#define AST_PRINTER_H

#include "ASTNode.h"

#include <iosfwd>

class ASTPrinter {
private:
  static std::string operatorToString(TokenType type);

  static void printExpression(
    const ExpressionNode* expression,
    std::ostream& output,
    int depth
  );

  static void printProjection(
    const ProjectionItemNode* item,
    std::ostream& output,
    int depth
  );

  static void printIndent(
    std::ostream& output,
    int depth
  );

public:
  static void print(
    const SelectStmtNode& statement,
    std::ostream& output
  );
};

#endif

