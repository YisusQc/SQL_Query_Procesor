#ifndef ROW_ID_H
#define ROW_ID_H

#include <cstdint>

namespace storage {

constexpr uint32_t PAGE_SIZE = 4096;   // tamano de pagina en disco
constexpr uint32_t PAGE_HEADER = 4;    // uint32: numero de registros de la pagina

// Identificador fisico de una tupla: (pagina de datos, ranura dentro de la pagina).
// La pagina 0 del archivo es la cabecera; las paginas de datos empiezan en 1.
struct RowID {
  uint32_t page = 0;
  uint16_t slot = 0;
};

inline bool operator==(const RowID& a, const RowID& b) {
  return a.page == b.page && a.slot == b.slot;
}

}  // namespace storage

#endif
