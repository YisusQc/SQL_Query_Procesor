#ifndef CATALOG_MANAGER_H
#define CATALOG_MANAGER_H

#include <string>
#include <unordered_map>
#include <vector>

#include "TableMetadata.h"

class CatalogManager {
private:
  std::unordered_map<std::string, TableMetadata> tables;
  std::string lastError;

  static std::string normalizeName(const std::string& name);

public:
  // Carga el catálogo desde un archivo JSON.
  // Si falla, conserva el catálogo que ya estaba cargado.
  bool loadFromFile(const std::string& path);

  // Consultas de tablas.
  bool tableExists(const std::string& tableName) const;

  const TableMetadata* getTable(
    const std::string& tableName
  ) const;

  // Consultas de columnas.
  bool columnExists(
    const std::string& tableName,
    const std::string& columnName
  ) const;

  const ColumnMetadata* getColumn(
    const std::string& tableName,
    const std::string& columnName
  ) const;

  // Obtiene las columnas respetando su ordinal.
  std::vector<const ColumnMetadata*> getColumnsInOrdinalOrder(
    const std::string& tableName
  ) const;

  // Información auxiliar.
  std::size_t getTableCount() const;

  const std::string& getLastError() const;
};

#endif

