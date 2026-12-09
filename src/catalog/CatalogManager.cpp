#include "CatalogManager.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <stdexcept>
#include <unordered_set>
#include <utility>

#include <nlohmann/json.hpp>

using json = nlohmann::json;

std::string CatalogManager::normalizeName(const std::string& name) {
  std::string normalized = name;

  std::transform(
    normalized.begin(),
    normalized.end(),
    normalized.begin(),
    [](unsigned char c) {
      return static_cast<char>(std::tolower(c));
    }
  );

  return normalized;
}

bool CatalogManager::loadFromFile(const std::string& path) {
  try {
    std::ifstream file(path);

    if (!file.is_open()) {
      throw std::runtime_error(
        "No se pudo abrir el archivo: " + path
      );
    }

    json document;
    file >> document;

    if (!document.is_object() ||
      !document.contains("tables") ||
      !document["tables"].is_array()) {
      throw std::runtime_error(
        "El catálogo debe contener un arreglo 'tables'."
      );
    }

    // Construimos un catálogo temporal.
    // Solo reemplazamos el actual si toda la carga es correcta.
    std::unordered_map<std::string, TableMetadata> loadedTables;

    for (const auto& tableJson : document["tables"]) {
      if (!tableJson.is_object()) {
        throw std::runtime_error(
          "Cada tabla debe ser un objeto JSON."
        );
      }

      TableMetadata table;

      table.name = tableJson.at("name").get<std::string>();
      table.storage = tableJson.at("storage").get<std::string>();

      if (table.name.empty()) {
        throw std::runtime_error(
          "Se encontró una tabla sin nombre."
        );
      }

      if (table.storage.empty()) {
        throw std::runtime_error(
          "La tabla '" + table.name +
          "' no tiene identificador de almacenamiento."
        );
      }

      const std::string tableKey = normalizeName(table.name);

      if (loadedTables.count(tableKey) > 0) {
        throw std::runtime_error(
          "Nombre de tabla duplicado: " + table.name
        );
      }

      const auto& columnsJson = tableJson.at("columns");

      if (!columnsJson.is_array() || columnsJson.empty()) {
        throw std::runtime_error(
          "La tabla '" + table.name +
          "' debe tener al menos una columna."
        );
      }

      std::unordered_set<std::size_t> usedOrdinals;

      for (const auto& columnJson : columnsJson) {
        if (!columnJson.is_object()) {
          throw std::runtime_error(
            "Una columna de '" + table.name +
            "' no es un objeto JSON."
          );
        }

        ColumnMetadata column;

        column.name =
          columnJson.at("name").get<std::string>();

        const std::string typeName =
          columnJson.at("type").get<std::string>();

        column.type = dataTypeFromString(typeName);

        column.ordinal =
          columnJson.at("ordinal").get<std::size_t>();

        column.primaryKey =
          columnJson.at("primary_key").get<bool>();

        column.nullable =
          columnJson.at("nullable").get<bool>();

        if (column.name.empty()) {
          throw std::runtime_error(
            "Se encontró una columna sin nombre en '" +
            table.name + "'."
          );
        }

        if (column.ordinal == 0) {
          throw std::runtime_error(
            "El ordinal de '" + table.name + "." +
            column.name + "' debe comenzar en 1."
          );
        }

        if (column.primaryKey && column.nullable) {
          throw std::runtime_error(
            "La clave primaria '" + table.name + "." +
            column.name + "' no puede ser nullable."
          );
        }

        const std::string columnKey =
          normalizeName(column.name);

        if (table.columns.count(columnKey) > 0) {
          throw std::runtime_error(
            "Columna duplicada: " + table.name +
            "." + column.name
          );
        }

        if (!usedOrdinals.insert(column.ordinal).second) {
          throw std::runtime_error(
            "Ordinal duplicado en la tabla '" +
            table.name + "'."
          );
        }

        table.orderedColumns.push_back(columnKey);
        table.columns.emplace(columnKey, std::move(column));
      }

      // Ordenar las columnas por ordinal.
      std::sort(
        table.orderedColumns.begin(),
        table.orderedColumns.end(),
        [&table](const std::string& a, const std::string& b) {
          return table.columns.at(a).ordinal <
                 table.columns.at(b).ordinal;
        }
      );

      // Comprobar que los ordinales sean consecutivos: 1, 2, 3...
      for (std::size_t i = 0;
         i < table.orderedColumns.size();
         ++i) {

        const auto& column =
          table.columns.at(table.orderedColumns[i]);

        if (column.ordinal != i + 1) {
          throw std::runtime_error(
            "Los ordinales de '" + table.name +
            "' deben ser consecutivos desde 1."
          );
        }
      }

      loadedTables.emplace(tableKey, std::move(table));
    }

    if (loadedTables.empty()) {
      throw std::runtime_error(
        "El catálogo no contiene ninguna tabla."
      );
    }

    // La carga fue exitosa: reemplazar el catálogo anterior.
    tables.swap(loadedTables);
    lastError.clear();

    return true;
  }
  catch (const std::exception& e) {
    lastError = e.what();
    return false;
  }
}

bool CatalogManager::tableExists(
  const std::string& tableName
) const {
  return tables.count(normalizeName(tableName)) > 0;
}

const TableMetadata* CatalogManager::getTable(
  const std::string& tableName
) const {
  auto it = tables.find(normalizeName(tableName));

  if (it == tables.end()) {
    return nullptr;
  }

  return &it->second;
}

bool CatalogManager::columnExists(
  const std::string& tableName,
  const std::string& columnName
) const {
  return getColumn(tableName, columnName) != nullptr;
}

const ColumnMetadata* CatalogManager::getColumn(
  const std::string& tableName,
  const std::string& columnName
) const {
  const TableMetadata* table = getTable(tableName);

  if (table == nullptr) {
    return nullptr;
  }

  auto it = table->columns.find(normalizeName(columnName));

  if (it == table->columns.end()) {
    return nullptr;
  }

  return &it->second;
}

std::vector<const ColumnMetadata*>
CatalogManager::getColumnsInOrdinalOrder(
  const std::string& tableName
) const {
  std::vector<const ColumnMetadata*> result;

  const TableMetadata* table = getTable(tableName);

  if (table == nullptr) {
    return result;
  }

  result.reserve(table->orderedColumns.size());

  for (const auto& columnName : table->orderedColumns) {
    result.push_back(&table->columns.at(columnName));
  }

  return result;
}

std::size_t CatalogManager::getTableCount() const {
  return tables.size();
}

const std::string& CatalogManager::getLastError() const {
  return lastError;
}

