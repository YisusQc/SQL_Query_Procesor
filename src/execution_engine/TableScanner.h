#ifndef TABLE_SCANNER_H
#define TABLE_SCANNER_H

#include <stdexcept>
#include <string>
#include <vector>

#include "../catalog/CatalogManager.h"
#include "../storage/HeapFile.h"
#include "../storage/TupleSerializer.h"

// Adaptador de almacenamiento thread-safe. Se crea UNA instancia por consulta:
// cada una tiene su propio HeapFileReader (descriptor, buffer de pagina y
// contador de I/O propios), asi que dos hilos nunca comparten un cursor.
// El catalogo es de solo lectura tras loadFromFile(), por lo que se puede
// leer (const) desde todos los hilos.
class TableScanner {
private:
  std::vector<const ColumnMetadata*> columns;
  tbl::TupleSerializer serializer;
  storage::HeapFileReader reader;
  std::vector<char> record;
  uint32_t page = 1;
  uint32_t slot = 0;

  static std::vector<const ColumnMetadata*> columnsOf(const CatalogManager& catalog,
                                                      const std::string& table) {
    if (!catalog.getTable(table)) throw std::runtime_error("Tabla no encontrada: " + table);
    return catalog.getColumnsInOrdinalOrder(table);
  }

public:
  TableScanner(const CatalogManager& catalog, const std::string& tableName,
               const std::string& dataDir)
      : columns(columnsOf(catalog, tableName)),
        serializer(columns),
        reader(tbl::resolvePath(*catalog.getTable(tableName), dataDir)),
        record(serializer.recordSize()) {
    if (reader.recordSize() != serializer.recordSize())
      throw std::runtime_error("El archivo de '" + tableName +
                               "' no coincide con el esquema del catalogo");
  }

  const std::vector<const ColumnMetadata*>& schema() const { return columns; }
  uint64_t numRecords() const { return reader.numRecords(); }
  uint64_t pagesRead() const { return reader.pagesRead(); }

  // Acceso secuencial (SeqScan): siguiente tupla; false al terminar.
  bool next(tbl::Tuple& out, storage::RowID* rid = nullptr) {
    while (page <= reader.numPages()) {
      uint32_t count = 0;
      const char* data = reader.loadPage(page, count);
      if (slot < count) {
        serializer.deserialize(data + static_cast<std::size_t>(slot) * record.size(), out);
        if (rid) *rid = storage::RowID{page, static_cast<uint16_t>(slot)};
        ++slot;
        return true;
      }
      ++page;
      slot = 0;
    }
    return false;
  }

  // Acceso directo por RowID (lo usa el Index Scan).
  bool fetch(const storage::RowID& rid, tbl::Tuple& out) {
    if (!reader.fetch(rid, record.data())) return false;
    serializer.deserialize(record.data(), out);
    return true;
  }
};

#endif
