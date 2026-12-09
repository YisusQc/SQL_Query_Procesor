#ifndef HEAP_FILE_H
#define HEAP_FILE_H

// Administrador de paginas: archivo "heap" de registros de tamano fijo.
//
//   pagina 0        : cabecera (magic, tamano de registro, #registros, #paginas)
//   paginas 1..N    : [uint32 count][registro 0][registro 1]...[relleno]
//
// RowID = (pagina, ranura). Cada HeapFileReader tiene su propio descriptor de
// archivo, su propio buffer de una pagina y su propio contador de I/O, por lo
// que se puede usar una instancia por hilo sin sincronizacion.

#include <cstdint>
#include <cstring>
#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "RowID.h"

namespace storage {

constexpr uint32_t HEAP_MAGIC = 0x48454150;   // "HEAP"

struct HeapHeader {
  uint32_t magic = HEAP_MAGIC;
  uint32_t recordSize = 0;
  uint64_t numRecords = 0;
  uint32_t numPages = 0;   // paginas de datos
};

inline uint32_t slotsPerPage(uint32_t recordSize) {
  return (PAGE_SIZE - PAGE_HEADER) / recordSize;
}

class HeapFileWriter {
private:
  std::ofstream out;
  uint32_t recSize;
  uint32_t slots;
  std::vector<char> page;
  uint32_t count = 0;
  uint32_t nextPage = 1;
  uint64_t total = 0;
  bool closed = false;

  void flushPage() {
    std::memcpy(page.data(), &count, sizeof(count));
    out.write(page.data(), PAGE_SIZE);
    std::fill(page.begin(), page.end(), 0);
    ++nextPage;
    count = 0;
  }

public:
  HeapFileWriter(const std::string& path, uint32_t recordSize)
      : recSize(recordSize), page(PAGE_SIZE, 0) {
    if (recSize == 0 || recSize > PAGE_SIZE - PAGE_HEADER)
      throw std::invalid_argument("Tamano de registro invalido");
    slots = slotsPerPage(recSize);
    out.open(path, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("No se pudo crear: " + path);
    std::vector<char> header(PAGE_SIZE, 0);   // se reescribe en close()
    out.write(header.data(), PAGE_SIZE);
  }

  ~HeapFileWriter() { try { close(); } catch (...) {} }

  // Asigna el siguiente RowID y agrega el registro (recSize bytes).
  RowID append(const char* record) {
    if (count == slots) flushPage();
    std::memcpy(page.data() + PAGE_HEADER + static_cast<std::size_t>(count) * recSize,
                record, recSize);
    RowID rid{nextPage, static_cast<uint16_t>(count)};
    ++count;
    ++total;
    return rid;
  }

  void close() {
    if (closed) return;
    closed = true;
    if (count > 0) flushPage();
    HeapHeader h;
    h.recordSize = recSize;
    h.numRecords = total;
    h.numPages = nextPage - 1;
    std::vector<char> header(PAGE_SIZE, 0);
    std::memcpy(header.data(), &h, sizeof(h));
    out.seekp(0);
    out.write(header.data(), PAGE_SIZE);
    out.close();
  }

  uint64_t numRecords() const { return total; }
};

class HeapFileReader {
private:
  std::ifstream in;
  HeapHeader hdr;
  std::vector<char> buf;
  uint32_t cached = 0;      // 0 = ninguna pagina en el buffer
  uint64_t reads = 0;       // paginas leidas desde disco (I/O)

public:
  explicit HeapFileReader(const std::string& path) : buf(PAGE_SIZE) {
    in.open(path, std::ios::binary);
    if (!in) throw std::runtime_error("No se pudo abrir el archivo de datos: " + path);
    std::vector<char> header(PAGE_SIZE);
    if (!in.read(header.data(), PAGE_SIZE))
      throw std::runtime_error("Archivo de datos truncado: " + path);
    std::memcpy(&hdr, header.data(), sizeof(hdr));
    if (hdr.magic != HEAP_MAGIC || hdr.recordSize == 0)
      throw std::runtime_error("Formato de archivo invalido: " + path);
  }

  uint32_t recordSize() const { return hdr.recordSize; }
  uint64_t numRecords() const { return hdr.numRecords; }
  uint32_t numPages() const { return hdr.numPages; }
  uint64_t pagesRead() const { return reads; }

  // Carga la pagina (si no es la que ya esta en el buffer) y devuelve un
  // puntero a su primer registro. 'count' recibe cuantos registros contiene.
  const char* loadPage(uint32_t pageId, uint32_t& count) {
    if (pageId < 1 || pageId > hdr.numPages) throw std::out_of_range("Pagina inexistente");
    if (pageId != cached) {
      in.clear();
      in.seekg(static_cast<std::streamoff>(pageId) * PAGE_SIZE);
      if (!in.read(buf.data(), PAGE_SIZE)) throw std::runtime_error("Error al leer la pagina");
      cached = pageId;
      ++reads;
    }
    std::memcpy(&count, buf.data(), sizeof(count));
    return buf.data() + PAGE_HEADER;
  }

  // Lectura directa por RowID. false si el RowID no existe.
  bool fetch(const RowID& rid, char* out) {
    if (rid.page < 1 || rid.page > hdr.numPages) return false;
    uint32_t count = 0;
    const char* data = loadPage(rid.page, count);
    if (rid.slot >= count) return false;
    std::memcpy(out, data + static_cast<std::size_t>(rid.slot) * hdr.recordSize, hdr.recordSize);
    return true;
  }
};

}  // namespace storage

#endif
