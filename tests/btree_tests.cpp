#include <algorithm>
#include <numeric>
#include <random>

#include "TestSupport.h"
#include "../src/index/BTree.h"

using TestSupport::check;
using storage::RowID;

static RowID rid(int k) { return RowID{static_cast<uint32_t>(k / 10 + 1), static_cast<uint16_t>(k % 10)}; }

static bool allFound(const BTree& t, const std::vector<int>& keys) {
  for (int k : keys) {
    RowID r;
    if (!t.search(k, r) || !(r == rid(k))) return false;
  }
  return true;
}

int main() {
  std::mt19937 rng(123);

  // 1. Arbol vacio y casos limite
  {
    BTree t(2);
    RowID r;
    check(!t.search(5, r), "arbol vacio: search devuelve false");
    check(t.validate(), "arbol vacio es valido");
    check(t.insert(5, rid(5)), "insert en arbol vacio");
    check(!t.insert(5, rid(5)), "insert de clave duplicada es rechazado");
    check(t.stats().keys == 1, "duplicado no incrementa el conteo");
    bool threw = false;
    try { BTree bad(1); } catch (const std::invalid_argument&) { threw = true; }
    check(threw, "grado t < 2 lanza excepcion");
    // claves extremas y negativas
    BTree e(2);
    e.insert(INT32_MIN, rid(1)); e.insert(INT32_MAX, rid(2)); e.insert(-7, rid(3)); e.insert(0, rid(4));
    check(e.search(INT32_MIN, r) && e.search(INT32_MAX, r) && e.search(-7, r) && e.search(0, r),
          "claves extremas y negativas");
  }

  // 2. Inserciones masivas en distintos ordenes y grados
  for (int t : {2, 3, 4, 16, 128}) {
    for (int mode = 0; mode < 3; ++mode) {
      const int N = 20000;
      std::vector<int> keys(N);
      std::iota(keys.begin(), keys.end(), 1);
      if (mode == 1) std::reverse(keys.begin(), keys.end());
      if (mode == 2) std::shuffle(keys.begin(), keys.end(), rng);
      BTree tree(t);
      for (int k : keys) tree.insert(k, rid(k));
      std::string err;
      const char* name[] = {"ascendente", "descendente", "aleatorio"};
      check(tree.validate(&err), "t=" + std::to_string(t) + " " + name[mode] +
                                     ": invariantes tras 20000 inserts " + err);
      check(tree.stats().keys == static_cast<std::size_t>(N) && allFound(tree, keys),
            "t=" + std::to_string(t) + " " + name[mode] + ": todas las claves recuperables");
    }
  }

  // 3. Overflow de nodo y crecimiento en altura
  {
    BTree t(2);   // max 3 claves por nodo
    for (int k = 1; k <= 3; ++k) t.insert(k, rid(k));
    check(t.stats().height == 1 && t.stats().splits == 0, "3 claves (t=2) caben en la raiz sin split");
    t.insert(4, rid(4));
    check(t.stats().height == 2 && t.stats().splits == 1, "la 4ta clave provoca el 1er split y altura 2");
    for (int k = 5; k <= 1000; ++k) t.insert(k, rid(k));
    check(t.stats().height > 3 && t.validate(), "la altura crece de forma logaritmica y sigue balanceado");
    check(t.stats().height <= 12, "altura acotada (<= 12 para 1000 claves con t=2)");
  }

  // 4. Busqueda de claves inexistentes
  {
    BTree t(3);
    std::vector<int> keys;
    for (int k = 2; k <= 2000; k += 2) { t.insert(k, rid(k)); keys.push_back(k); }
    RowID r;
    bool anyOdd = false;
    for (int k = 1; k <= 2001; k += 2) anyOdd |= t.search(k, r);
    check(!anyOdd, "claves impares inexistentes no se encuentran");
    check(!t.search(0, r) && !t.search(5000, r), "claves fuera de rango no se encuentran");
  }

  // 5. Busqueda por rango
  {
    BTree t(2);
    for (int k = 10; k <= 1000; k += 10) t.insert(k, rid(k));
    std::vector<RowID> out;
    t.rangeSearch(95, 205, out);
    check(out.size() == 11, "rango [95,205] -> 11 claves (100..200)");
    check(out.front() == rid(100) && out.back() == rid(200), "rango en orden ascendente");
    out.clear(); t.rangeSearch(10, 10, out);
    check(out.size() == 1, "rango de un solo valor");
    out.clear(); t.rangeSearch(11, 19, out);
    check(out.empty(), "rango sin claves devuelve vacio");
    out.clear(); t.rangeSearch(300, 100, out);
    check(out.empty(), "rango invertido devuelve vacio");
    out.clear(); t.rangeSearch(INT64_MIN, INT64_MAX, out);
    check(out.size() == 100, "rango abierto devuelve todas las claves");
    out.clear(); t.rangeSearch(995, 100000000000LL, out);
    check(out.size() == 1, "cota superior mayor que int32 se recorta");
  }

  // 6. Carga masiva
  {
    bool allValid = true, allSame = true;
    for (int t : {2, 3, 5, 128}) {
      for (int N : {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 17, 100, 1000, 12345, 100000}) {
        std::vector<std::pair<int32_t, RowID>> data;
        std::vector<int> keys;
        for (int k = 1; k <= N; ++k) { data.push_back({k * 3, rid(k)}); keys.push_back(k * 3); }
        BTree b(t);
        bool ok = b.bulkLoad(data);
        std::string err;
        allValid &= ok && b.validate(&err);
        for (int k : keys) {
          RowID r;
          allSame &= b.search(k, r) && r == rid(k / 3);
        }
        std::vector<RowID> out;
        b.rangeSearch(INT64_MIN, INT64_MAX, out);
        allSame &= out.size() == static_cast<std::size_t>(N);
        if (!allValid) std::cout << "  bulk invalido: t=" << t << " N=" << N << " " << err << "\n";
      }
    }
    check(allValid, "bulk load produce arboles validos (t=2,3,5,128 y N de 0 a 100000)");
    check(allSame, "bulk load: todas las claves y el recorrido por rango son correctos");

    BTree b(2);
    check(!b.bulkLoad({{5, rid(5)}, {3, rid(3)}}), "bulk load rechaza entrada desordenada");
    check(!b.bulkLoad({{3, rid(3)}, {3, rid(3)}}), "bulk load rechaza claves duplicadas");
    BTree c(2);
    c.insert(1, rid(1));
    check(!c.bulkLoad({{2, rid(2)}}), "bulk load rechaza arbol no vacio");

    // insertar despues de un bulk load mantiene el balance
    BTree d(3);
    std::vector<std::pair<int32_t, RowID>> data;
    for (int k = 1; k <= 5000; ++k) data.push_back({k * 2, rid(k)});
    d.bulkLoad(data);
    for (int k = 1; k <= 5000; ++k) d.insert(k * 2 + 1, rid(k));
    std::string err;
    check(d.validate(&err) && d.stats().keys == 10000, "insert tras bulk load mantiene el arbol balanceado " + err);
  }

  // 7. Bulk load vs insert: mismo contenido
  {
    std::vector<std::pair<int32_t, RowID>> data;
    for (int k = 1; k <= 3000; ++k) data.push_back({k, rid(k)});
    BTree bulk(4), ins(4);
    bulk.bulkLoad(data);
    for (auto& p : data) ins.insert(p.first, p.second);
    std::vector<RowID> a, b;
    bulk.rangeSearch(INT64_MIN, INT64_MAX, a);
    ins.rangeSearch(INT64_MIN, INT64_MAX, b);
    check(a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin()),
          "bulk load e insert uno a uno contienen lo mismo");
    check(bulk.stats().nodes <= ins.stats().nodes, "bulk load usa igual o menos nodos que insert secuencial");
  }

  TestSupport::summary();
  return TestSupport::failed == 0 ? 0 : 1;
}
