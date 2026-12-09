#ifndef COLUMN_METADATA_H
#define COLUMN_METADATA_H

#include <string>
#include <cstddef>

#include "DataType.h"

struct ColumnMetadata {
  std::string name;
  DataType type = DataType::UNKNOWN;
  std::size_t ordinal = 0;

  bool primaryKey = false;
  bool nullable = true;
};

#endif

