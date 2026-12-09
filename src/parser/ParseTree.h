#ifndef PARSE_TREE_H
#define PARSE_TREE_H

#include "Grammar.h"

#include <memory>
#include <optional>
#include <stdexcept>
#include <vector>

struct ParseTreeNode {
  Symbol symbol;

  // ID de la produccion aplicada.
  // Los nodos terminales conservan el valor 0.
  int productionId = 0;

  // Token reconocido si el nodo es terminal.
  std::optional<Token> matchedToken;

  // Hijos de la derivacion.
  std::vector<std::unique_ptr<ParseTreeNode>> children;

  explicit ParseTreeNode(Symbol sym)
    : symbol(sym) {}

  const ParseTreeNode& child(std::size_t index) const {
    if (index >= children.size()) {
      throw std::logic_error(
        "Arbol de derivacion incompleto."
      );
    }

    return *children[index];
  }

  const Token& token() const {
    if (!matchedToken) {
      throw std::logic_error(
        "Terminal sin token reconocido."
      );
    }

    return *matchedToken;
  }
};

#endif

