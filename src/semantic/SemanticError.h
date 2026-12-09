#ifndef SEMANTIC_ERROR_H
#define SEMANTIC_ERROR_H

#include "../common/Token.h"

#include <string>
#include <vector>

enum class SemanticErrorCode {
  TABLE_NOT_FOUND,
  COLUMN_NOT_FOUND,
  DUPLICATE_COLUMN,
  INCOMPATIBLE_TYPES,
  INVALID_LOGICAL_OPERAND,
  INVALID_OPERATOR
};

struct SemanticError {
  SemanticErrorCode code;
  std::string message;
  std::string lexeme;
  Position pos;
};

struct SemanticResult {
  bool valid = false;
  std::vector<SemanticError> errors;
};

#endif

