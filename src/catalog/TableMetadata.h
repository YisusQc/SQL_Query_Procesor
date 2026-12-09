#ifndef TABLE_METADATA_H
#define TABLE_METADATA_H

#include <string>
#include <vector>
#include <unordered_map>

#include "ColumnMetadata.h"

struct TableMetadata {
  std::string name;
  std::string storage;

  // Búsqueda rápida por nombre de columna.
  std::unordered_map<std::string, ColumnMetadata> columns;

  // Conserva el orden original de las columnas.
  std::vector<std::string> orderedColumns;
};

#endif

