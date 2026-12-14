#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "TestSupport.h"
#include "../src/storage/HeapFile.h"
#include "../src/storage/TupleSerializer.h"

using TestSupport::check;

static ColumnMetadata col(const std::string& n, DataType t, std::size_t ord) {
  ColumnMetadata c; c.name = n; c.type = t; c.ordinal = ord; return c;
}

int main() {
  ColumnMetadata cId = col("id", DataType::INT, 1), cName = col("nombre", DataType::VARCHAR, 2),
                 cScore = col("nota", DataType::FLOAT, 3), cOk = col("ok", DataType::BOOLEAN, 4);
  tbl::TupleSerializer ser({&cId, &cName, &cScore, &cOk});

  // --- Serializador
  check(ser.recordSize() == 4 + tbl::VARCHAR_WIDTH + 8 + 1, "tamano de registro = suma de columnas");
  {
    std::vector<char> buf(ser.recordSize());
    tbl::Tuple in{int32_t(-42), std::string("Ana Quispe"), 17.25, true}, out;
    ser.serialize(in, buf.data());
    ser.deserialize(buf.data(), out);
    check(out == in, "ida y vuelta INT, VARCHAR, FLOAT, BOOLEAN");

    tbl::Tuple empty{int32_t(0), std::string(""), 0.0, false};
    ser.serialize(empty, buf.data()); ser.deserialize(buf.data(), out);
    check(out == empty, "VARCHAR vacio y ceros");

    tbl::Tuple longStr{int32_t(1), std::string(100, 'x'), 1.0, true};
    ser.serialize(longStr, buf.data()); ser.deserialize(buf.data(), out);
    check(std::get<std::string>(out[1]).size() == tbl::VARCHAR_WIDTH - 1, "VARCHAR largo se trunca sin desbordar");

    tbl::Tuple extremes{int32_t(INT32_MIN), std::string("z"), -1e300, true};
    ser.serialize(extremes, buf.data()); ser.deserialize(buf.data(), out);
    check(out == extremes, "valores extremos");

    bool threw = false;
    try { ser.serialize({int32_t(1), int32_t(2), 1.0, true}, buf.data()); } catch (const std::invalid_argument&) { threw = true; }
    check(threw, "tipo incorrecto lanza excepcion");
    threw = false;
    try { ser.serialize({int32_t(1)}, buf.data()); } catch (const std::invalid_argument&) { threw = true; }
    check(threw, "numero de columnas incorrecto lanza excepcion");
  }

  // --- HeapFile: RowIDs, paginas y reapertura
  std::string path = (std::filesystem::temp_directory_path() / "storage_test.tbl").string();
  const uint32_t rs = static_cast<uint32_t>(ser.recordSize());
  const uint32_t spp = storage::slotsPerPage(rs);
  const int N = static_cast<int>(spp) * 3 + 5;   // 3 paginas llenas + 1 parcial
  std::vector<storage::RowID> rids;
  {
    storage::HeapFileWriter w(path, rs);
    std::vector<char> buf(rs);
    for (int i = 0; i < N; ++i) {
      ser.serialize({int32_t(i), std::string("n") + std::to_string(i), i * 0.5, i % 2 == 0}, buf.data());
      rids.push_back(w.append(buf.data()));
    }
    w.close();
  }
  check(rids.front().page == 1 && rids.front().slot == 0, "primer RowID = (pagina 1, ranura 0)");
  check(rids[spp].page == 2 && rids[spp].slot == 0, "al llenarse una pagina, el siguiente RowID pasa a la pagina 2");
  check(rids.back().page == 4 && rids.back().slot == 4, "ultimo RowID en la pagina parcial");
  check(std::filesystem::file_size(path) == 5ull * storage::PAGE_SIZE, "archivo = cabecera + 4 paginas de 4096 bytes");
  {
    storage::HeapFileReader r(path);
    check(r.numRecords() == static_cast<uint64_t>(N) && r.numPages() == 4 && r.recordSize() == rs,
          "cabecera del archivo correcta");
    std::vector<char> buf(rs);
    bool all = true;
    tbl::Tuple t;
    for (int i = 0; i < N; ++i) {
      all &= r.fetch(rids[i], buf.data());
      ser.deserialize(buf.data(), t);
      all &= std::get<int32_t>(t[0]) == i && std::get<std::string>(t[1]) == "n" + std::to_string(i);
    }
    check(all, "fetch por RowID recupera cada tupla exacta");
    check(!r.fetch({99, 0}, buf.data()) && !r.fetch({4, 50}, buf.data()) && !r.fetch({0, 0}, buf.data()),
          "RowIDs invalidos devuelven false");

    storage::HeapFileReader r2(path);
    std::vector<char> b2(rs);
    r2.fetch(rids[0], b2.data()); r2.fetch(rids[1], b2.data()); r2.fetch(rids[2], b2.data());
    check(r2.pagesRead() == 1, "lecturas en la misma pagina no repiten I/O");
    r2.fetch(rids[spp], b2.data());
    check(r2.pagesRead() == 2, "cambiar de pagina cuenta una lectura de I/O");
  }

  // --- Archivos invalidos
  {
    bool threw = false;
    try { storage::HeapFileReader r("/no/existe.tbl"); } catch (const std::runtime_error&) { threw = true; }
    check(threw, "abrir archivo inexistente lanza excepcion");
    std::string bad = (std::filesystem::temp_directory_path() / "bad.tbl").string();
    { std::ofstream o(bad, std::ios::binary); std::string junk(storage::PAGE_SIZE, 'x'); o << junk; }
    threw = false;
    try { storage::HeapFileReader r(bad); } catch (const std::runtime_error&) { threw = true; }
    check(threw, "archivo con formato invalido lanza excepcion");
    std::remove(bad.c_str());
  }

  // --- Tabla vacia
  {
    std::string empty = (std::filesystem::temp_directory_path() / "empty.tbl").string();
    { storage::HeapFileWriter w(empty, rs); }
    storage::HeapFileReader r(empty);
    check(r.numRecords() == 0 && r.numPages() == 0, "tabla vacia: 0 registros, 0 paginas");
    std::remove(empty.c_str());
  }
  // Append preserva los RowID y atraviesa el limite de pagina tras reapertura.
  {
    std::string ap = (std::filesystem::temp_directory_path() / "append_storage_test.tbl").string();
    { storage::HeapFileWriter w(ap, rs); }
    std::vector<char> bytes(rs);
    std::vector<storage::RowID> ids;
    for (uint32_t i = 0; i <= spp; ++i) {
      ser.serialize({int32_t(i), std::string("append"), 0.0, true}, bytes.data());
      ids.push_back(storage::HeapFileAppender::append(ap, rs, bytes.data()));
    }
    check(ids[0] == storage::RowID{1, 0} && ids[spp] == storage::RowID{2, 0},
          "append en tabla vacia y en pagina llena");
    storage::HeapFileReader r(ap);
    check(r.numRecords() == spp + 1 && r.numPages() == 2, "cabecera persistente tras append");
    bool all = true;
    tbl::Tuple tuple;
    for (uint32_t i = 0; i <= spp; ++i) {
      all &= r.fetch(ids[i], bytes.data());
      ser.deserialize(bytes.data(), tuple);
      all &= std::get<int32_t>(tuple[0]) == static_cast<int32_t>(i);
    }
    check(all, "append conserva registros y RowID anteriores tras reapertura");
    bool threw = false;
    try { storage::HeapFileAppender::append(ap, rs + 1, bytes.data()); }
    catch (const std::runtime_error&) { threw = true; }
    check(threw, "append rechaza tamano incompatible");
    std::remove(ap.c_str());
  }
  std::remove(path.c_str());

  TestSupport::summary();
  return TestSupport::failed == 0 ? 0 : 1;
}
