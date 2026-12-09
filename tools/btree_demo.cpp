// Demo para la exposicion: visualiza los splits y el crecimiento en altura.
// Uso: ./btree_demo [t=2] [n=15]
#include <algorithm>
#include <iostream>
#include <numeric>
#include <random>

#include "../src/index/BTree.h"

int main(int argc, char* argv[]) {
  int t = argc > 1 ? std::stoi(argv[1]) : 2;
  int n = argc > 2 ? std::stoi(argv[2]) : 15;

  std::cout << "=== INSERCION UNO A UNO (t=" << t << ", max " << 2 * t - 1 << " claves/nodo) ===\n";
  BTree tree(t);
  tree.setLogger([](const std::string& m) { std::cout << "   * " << m << "\n"; });
  std::vector<int> keys(n);
  std::iota(keys.begin(), keys.end(), 1);
  std::shuffle(keys.begin(), keys.end(), std::mt19937(7));
  for (int k : keys) {
    std::cout << "insert(" << k << ")\n";
    tree.insert(k, storage::RowID{static_cast<uint32_t>(k), 0});
  }
  std::cout << "\nArbol final:\n";
  tree.dump(std::cout);
  std::string err;
  std::cout << "validate(): " << (tree.validate(&err) ? "OK" : err) << " | altura=" << tree.stats().height
            << " nodos=" << tree.stats().nodes << " splits=" << tree.stats().splits << "\n";

  std::cout << "\n=== CARGA MASIVA (bulk load) de " << n << " claves ordenadas ===\n";
  BTree bulk(t);
  bulk.setLogger([](const std::string& m) { std::cout << "   * " << m << "\n"; });
  std::vector<std::pair<int32_t, storage::RowID>> sorted;
  for (int k = 1; k <= n; ++k) sorted.push_back({k, storage::RowID{static_cast<uint32_t>(k), 0}});
  bulk.bulkLoad(sorted);
  bulk.dump(std::cout);
  std::cout << "validate(): " << (bulk.validate(&err) ? "OK" : err) << "\n";

  storage::RowID r;
  std::size_t visited = 0;
  bool found = tree.search(n / 2, r, &visited);
  std::cout << "\nsearch(" << n / 2 << "): " << (found ? "encontrada" : "no existe")
            << " -> RowID(" << r.page << "," << r.slot << "), nodos visitados=" << visited << "\n";
}
