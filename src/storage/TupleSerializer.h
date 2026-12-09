#ifndef TUPLE_SERIALIZER_H
#define TUPLE_SERIALIZER_H

// Serializador de tuplas: Tuple (en memoria) <-> bytes (en disco).
//   INT      -> int32_t  (4 bytes)
//   FLOAT    -> double   (8 bytes)
//   BOOLEAN  -> 1 byte   (0/1)
//   VARCHAR  -> VARCHAR_WIDTH bytes, relleno con '\0' (se trunca si excede)
// Todas las tuplas de una tabla miden lo mismo (registro de tamano fijo),
// lo que permite calcular la ranura de cada tupla dentro de la pagina.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

#include "../catalog/ColumnMetadata.h"
#include "../catalog/DataType.h"
#include "../catalog/TableMetadata.h"

namespace tbl {

constexpr std::size_t VARCHAR_WIDTH = 32;

using Value = std::variant<int32_t, double, std::string, bool>;
using Tuple = std::vector<Value>;

inline std::size_t columnSize(DataType t) {
  switch (t) {
    case DataType::INT:     return 4;
    case DataType::FLOAT:   return 8;
    case DataType::BOOLEAN: return 1;
    case DataType::VARCHAR: return VARCHAR_WIDTH;
    default:                return 0;
  }
}

// "logical://estudiantes" -> "<dataDir>/estudiantes.tbl"
inline std::string resolvePath(const TableMetadata& table, const std::string& dataDir) {
  const std::string prefix = "logical://";
  if (table.storage.rfind(prefix, 0) == 0)
    return dataDir + "/" + table.storage.substr(prefix.size()) + ".tbl";
  return table.storage;
}

class TupleSerializer {
private:
  std::vector<const ColumnMetadata*> columns;
  std::size_t recSize = 0;

public:
  explicit TupleSerializer(std::vector<const ColumnMetadata*> cols)
      : columns(std::move(cols)) {
    for (auto* c : columns) {
      std::size_t s = columnSize(c->type);
      if (s == 0) throw std::invalid_argument("Tipo de columna no soportado: " + c->name);
      recSize += s;
    }
  }

  std::size_t recordSize() const { return recSize; }
  std::size_t columnCount() const { return columns.size(); }

  // 'out' debe tener recordSize() bytes.
  void serialize(const Tuple& t, char* out) const {
    if (t.size() != columns.size())
      throw std::invalid_argument("La tupla no coincide con el numero de columnas");
    std::memset(out, 0, recSize);
    char* p = out;
    try {
      for (std::size_t i = 0; i < columns.size(); ++i) {
        switch (columns[i]->type) {
          case DataType::INT:     { int32_t v = std::get<int32_t>(t[i]); std::memcpy(p, &v, 4); p += 4; break; }
          case DataType::FLOAT:   { double v = std::get<double>(t[i]); std::memcpy(p, &v, 8); p += 8; break; }
          case DataType::BOOLEAN: { *p = std::get<bool>(t[i]) ? 1 : 0; p += 1; break; }
          case DataType::VARCHAR: {
            const std::string& s = std::get<std::string>(t[i]);
            std::memcpy(p, s.data(), std::min(s.size(), VARCHAR_WIDTH - 1));
            p += VARCHAR_WIDTH; break; }
          default: break;
        }
      }
    } catch (const std::bad_variant_access&) {
      throw std::invalid_argument("Un valor de la tupla no coincide con el tipo de su columna");
    }
  }

  void deserialize(const char* in, Tuple& out) const {
    out.clear();
    const char* p = in;
    for (auto* c : columns) {
      switch (c->type) {
        case DataType::INT:     { int32_t v; std::memcpy(&v, p, 4); p += 4; out.emplace_back(v); break; }
        case DataType::FLOAT:   { double v; std::memcpy(&v, p, 8); p += 8; out.emplace_back(v); break; }
        case DataType::BOOLEAN: { out.emplace_back(*p != 0); p += 1; break; }
        case DataType::VARCHAR: {
          std::size_t n = strnlen(p, VARCHAR_WIDTH);
          out.emplace_back(std::string(p, n)); p += VARCHAR_WIDTH; break; }
        default: break;
      }
    }
  }
};

}  // namespace tbl

#endif
