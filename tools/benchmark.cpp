// Comparativa Index Scan (B+ Tree) vs Full Table Scan.
// Uso: ./benchmark [n_registros=200000] [consultas=2000] [t=128] [schema=catalog/schema.json]
#include <chrono>
#include <filesystem>
#include <algorithm>
#include <iomanip>
#include <numeric>
#include <iostream>
#include <random>

#include "../src/catalog/CatalogManager.h"
#include "../src/execution_engine/TableScanner.h"
#include "../src/index/BTree.h"
#include "../src/storage/DataGenerator.h"

using Clock = std::chrono::steady_clock;
static double msSince(Clock::time_point t0) {
  return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

int main(int argc, char* argv[]) {
  int N = argc > 1 ? std::stoi(argv[1]) : 200000;
  int Q = argc > 2 ? std::stoi(argv[2]) : 2000;
  int t = argc > 3 ? std::stoi(argv[3]) : 128;
  std::string schema = argc > 4 ? argv[4] : "catalog/schema.json";

  CatalogManager catalog;
  if (!catalog.loadFromFile(schema)) { std::cerr << catalog.getLastError() << "\n"; return 1; }
  std::string dir = (std::filesystem::temp_directory_path() / "bench_data").string();
  datagen::Sizes sz; sz.estudiantes = N;
  datagen::writeTable(catalog, "estudiantes", dir, N, datagen::estudiante);

  // Construccion del indice: insercion uno a uno vs carga masiva.
  TableScanner scan(catalog, "estudiantes", dir);
  std::vector<std::pair<int32_t, storage::RowID>> entries;
  tbl::Tuple tup; storage::RowID rid;
  while (scan.next(tup, &rid)) entries.push_back({std::get<int32_t>(tup[0]), rid});

  BTree viaInsert(t);
  auto t0 = Clock::now();
  std::vector<std::size_t> order(entries.size());
  std::iota(order.begin(), order.end(), 0);
  std::shuffle(order.begin(), order.end(), std::mt19937(1));
  for (auto i : order) viaInsert.insert(entries[i].first, entries[i].second);
  double tInsert = msSince(t0);

  BTree tree(t);
  t0 = Clock::now();
  tree.bulkLoad(entries);
  double tBulk = msSince(t0);

  std::cout << "Tabla: " << N << " registros, " << scan.numRecords() << " leidos, t=" << t << "\n";
  std::cout << std::fixed << std::setprecision(2);
  std::cout << "Construccion del indice: insert uno a uno (orden aleatorio) = " << tInsert
            << " ms (" << viaInsert.stats().splits << " splits, altura " << viaInsert.stats().height
            << ") | bulk load = " << tBulk << " ms (altura " << tree.stats().height << ")\n\n";

  std::mt19937 rng(99);
  std::uniform_int_distribution<int> pick(1, N);

  // Index Scan: Q busquedas puntuales (indice + fetch por RowID).
  TableScanner idxScanner(catalog, "estudiantes", dir);
  std::size_t nodes = 0; uint64_t found = 0;
  t0 = Clock::now();
  for (int q = 0; q < Q; ++q) {
    std::size_t v = 0; storage::RowID r;
    if (tree.search(pick(rng), r, &v)) { idxScanner.fetch(r, tup); ++found; }
    nodes += v;
  }
  double tIdx = msSince(t0);

  // Full Table Scan: busqueda de la misma clase, recorriendo toda la tabla.
  int QF = std::max(1, std::min(Q, 20));
  TableScanner fullScanner(catalog, "estudiantes", dir);
  (void)fullScanner;
  uint64_t pagesFull = 0;
  t0 = Clock::now();
  for (int q = 0; q < QF; ++q) {
    int target = pick(rng);
    TableScanner s(catalog, "estudiantes", dir);
    while (s.next(tup)) if (std::get<int32_t>(tup[0]) == target) break;
    pagesFull += s.pagesRead();
  }
  double tFull = msSince(t0);

  double perIdx = tIdx / Q, perFull = tFull / QF;
  std::cout << std::left << std::setw(22) << "Metodo" << std::setw(12) << "Consultas"
            << std::setw(16) << "us/consulta" << std::setw(20) << "paginas/consulta"
            << "nodos indice/consulta\n";
  std::cout << std::setw(22) << "Index Scan (B+)" << std::setw(12) << Q << std::setw(16) << perIdx * 1000
            << std::setw(20) << double(idxScanner.pagesRead()) / Q << double(nodes) / Q << "\n";
  std::cout << std::setw(22) << "Full Table Scan" << std::setw(12) << QF << std::setw(16) << perFull * 1000
            << std::setw(20) << double(pagesFull) / QF << "-\n";
  std::cout << "\nGanancia: Index Scan es " << perFull / perIdx << "x mas rapido por consulta ("
            << found << "/" << Q << " claves encontradas)\n";
  std::filesystem::remove_all(dir);
}
