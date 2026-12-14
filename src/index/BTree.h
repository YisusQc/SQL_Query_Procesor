#ifndef BTREE_H
#define BTREE_H

// Indice B+ Tree sobre claves INT (int32) -> RowID.
//
// Grado minimo t:  cada nodo (salvo la raiz) tiene entre t-1 y 2t-1 claves.
//   - Nodos internos: k claves y k+1 hijos; solo guian la busqueda.
//   - Hojas: k claves con sus RowIDs, enlazadas entre si (next) para
//     recorridos por rango en orden.
// Una vez construido, las operaciones const (search, rangeSearch) no modifican
// ningun dato, por lo que varios hilos pueden consultarlo a la vez.
// Insertar/bulkLoad NO son thread-safe: el llamador debe excluir lectores y escritores.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <iosfwd>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../storage/RowID.h"

class BTreeNode {
public:
  bool leaf;
  std::vector<int32_t> keys;
  std::vector<std::unique_ptr<BTreeNode>> children;   // solo nodos internos
  std::vector<storage::RowID> rowIds;                 // solo hojas
  BTreeNode* next = nullptr;                          // siguiente hoja

  explicit BTreeNode(bool isLeaf) : leaf(isLeaf) {}
};

struct BTreeStats {
  std::size_t keys = 0;
  std::size_t height = 1;        // niveles (1 = solo la raiz-hoja)
  std::size_t nodes = 0;
  std::size_t leaves = 0;
  std::size_t splits = 0;        // divisiones realizadas por insert()
};

class BTree {
public:
  using Logger = std::function<void(const std::string&)>;

  explicit BTree(int degree = 128);

  int degree() const { return t_; }
  std::size_t maxKeys() const { return static_cast<std::size_t>(2 * t_ - 1); }
  const BTreeStats& stats() const { return stats_; }

  // Si se asigna, recibe un mensaje en cada split (para visualizar el balanceo).
  void setLogger(Logger logger) { logger_ = std::move(logger); }

  // false si la clave ya existe (claves unicas).
  bool insert(int32_t key, storage::RowID rid);

  // Carga masiva: construye el arbol de abajo hacia arriba desde pares ordenados
  // ascendentemente y sin duplicados. Requiere arbol vacio. false si la entrada es invalida.
  bool bulkLoad(const std::vector<std::pair<int32_t, storage::RowID>>& sorted);

  // Busqueda puntual O(log n). 'nodesVisited' cuenta los nodos recorridos.
  bool search(int32_t key, storage::RowID& out, std::size_t* nodesVisited = nullptr) const;

  // Todas las claves en [lo, hi] (inclusivo), en orden ascendente.
  void rangeSearch(int64_t lo, int64_t hi, std::vector<storage::RowID>& out,
                   std::size_t* nodesVisited = nullptr) const;

  // Verifica invariantes (orden, capacidad, altura uniforme, enlaces de hojas).
  bool validate(std::string* error = nullptr) const;

  // Imprime el arbol por niveles (util con t pequeno).
  void dump(std::ostream& os) const;

  void clear();

private:
  int t_;
  std::unique_ptr<BTreeNode> root_;
  BTreeStats stats_;
  Logger logger_;

  bool insertRec(BTreeNode* node, int32_t key, storage::RowID rid, bool& duplicate,
                 int32_t& upKey, std::unique_ptr<BTreeNode>& upRight);
  void log(const std::string& msg) const { if (logger_) logger_(msg); }
};

#endif
