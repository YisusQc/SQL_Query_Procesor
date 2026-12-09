#include "BTree.h"

#include <algorithm>
#include <limits>
#include <ostream>
#include <sstream>
#include <stdexcept>

using storage::RowID;

BTree::BTree(int degree) : t_(degree), root_(std::make_unique<BTreeNode>(true)) {
  if (degree < 2) throw std::invalid_argument("El grado minimo t debe ser >= 2");
  stats_.nodes = 1;
  stats_.leaves = 1;
}

void BTree::clear() {
  root_ = std::make_unique<BTreeNode>(true);
  stats_ = BTreeStats{};
  stats_.nodes = 1;
  stats_.leaves = 1;
}

// ---------------------------------------------------------------- insercion

bool BTree::insertRec(BTreeNode* node, int32_t key, RowID rid, bool& duplicate,
                      int32_t& upKey, std::unique_ptr<BTreeNode>& upRight) {
  const std::size_t t = static_cast<std::size_t>(t_);

  if (node->leaf) {
    auto it = std::lower_bound(node->keys.begin(), node->keys.end(), key);
    std::size_t pos = static_cast<std::size_t>(it - node->keys.begin());
    if (it != node->keys.end() && *it == key) { duplicate = true; return false; }
    node->keys.insert(it, key);
    node->rowIds.insert(node->rowIds.begin() + static_cast<std::ptrdiff_t>(pos), rid);
    if (node->keys.size() <= maxKeys()) return false;

    // Overflow (2t claves): se divide en dos hojas de t claves.
    auto right = std::make_unique<BTreeNode>(true);
    right->keys.assign(node->keys.begin() + static_cast<std::ptrdiff_t>(t), node->keys.end());
    right->rowIds.assign(node->rowIds.begin() + static_cast<std::ptrdiff_t>(t), node->rowIds.end());
    node->keys.resize(t);
    node->rowIds.resize(t);
    right->next = node->next;
    node->next = right.get();
    upKey = right->keys.front();            // la clave se COPIA hacia arriba (B+)
    ++stats_.splits; ++stats_.nodes; ++stats_.leaves;
    log("SPLIT hoja: sube la clave " + std::to_string(upKey) + " (izq=" +
        std::to_string(node->keys.size()) + " claves, der=" +
        std::to_string(right->keys.size()) + " claves)");
    upRight = std::move(right);
    return true;
  }

  std::size_t i = static_cast<std::size_t>(
      std::upper_bound(node->keys.begin(), node->keys.end(), key) - node->keys.begin());
  int32_t childKey = 0;
  std::unique_ptr<BTreeNode> childRight;
  bool split = insertRec(node->children[i].get(), key, rid, duplicate, childKey, childRight);
  if (!split) return false;

  node->keys.insert(node->keys.begin() + static_cast<std::ptrdiff_t>(i), childKey);
  node->children.insert(node->children.begin() + static_cast<std::ptrdiff_t>(i) + 1,
                        std::move(childRight));
  if (node->keys.size() <= maxKeys()) return false;

  // Overflow interno (2t claves): sube la clave central keys[t].
  auto right = std::make_unique<BTreeNode>(false);
  upKey = node->keys[t];
  right->keys.assign(node->keys.begin() + static_cast<std::ptrdiff_t>(t) + 1, node->keys.end());
  for (std::size_t c = t + 1; c < node->children.size(); ++c)
    right->children.push_back(std::move(node->children[c]));
  node->keys.resize(t);
  node->children.resize(t + 1);
  ++stats_.splits; ++stats_.nodes;
  log("SPLIT nodo interno: sube la clave " + std::to_string(upKey) + " (izq=" +
      std::to_string(node->keys.size()) + " claves, der=" +
      std::to_string(right->keys.size()) + " claves)");
  upRight = std::move(right);
  return true;
}

bool BTree::insert(int32_t key, RowID rid) {
  bool duplicate = false;
  int32_t upKey = 0;
  std::unique_ptr<BTreeNode> upRight;
  bool split = insertRec(root_.get(), key, rid, duplicate, upKey, upRight);
  if (duplicate) return false;
  ++stats_.keys;
  if (split) {   // la raiz se divide: el arbol crece en altura
    auto newRoot = std::make_unique<BTreeNode>(false);
    newRoot->keys.push_back(upKey);
    newRoot->children.push_back(std::move(root_));
    newRoot->children.push_back(std::move(upRight));
    root_ = std::move(newRoot);
    ++stats_.height;
    ++stats_.nodes;
    log("La raiz se dividio: el arbol crece a altura " + std::to_string(stats_.height));
  }
  return true;
}

// -------------------------------------------------------------- carga masiva

bool BTree::bulkLoad(const std::vector<std::pair<int32_t, RowID>>& sorted) {
  if (stats_.keys != 0) return false;
  for (std::size_t i = 1; i < sorted.size(); ++i)
    if (sorted[i - 1].first >= sorted[i].first) return false;   // desordenado o duplicado
  if (sorted.empty()) return true;

  const std::size_t N = sorted.size();
  const std::size_t maxK = maxKeys();
  const std::size_t T = static_cast<std::size_t>(t_);

  // Nivel de hojas: se reparten las N claves de forma pareja entre n hojas, asi
  // todas (salvo la raiz) quedan con >= t-1 claves.
  std::vector<std::unique_ptr<BTreeNode>> level;
  std::vector<int32_t> mins;   // clave minima de cada subarbol del nivel actual
  std::size_t n = (N + maxK - 1) / maxK;
  std::size_t base = N / n, rem = N % n, pos = 0;
  for (std::size_t j = 0; j < n; ++j) {
    std::size_t take = base + (j < rem ? 1 : 0);
    auto leaf = std::make_unique<BTreeNode>(true);
    for (std::size_t k = 0; k < take; ++k, ++pos) {
      leaf->keys.push_back(sorted[pos].first);
      leaf->rowIds.push_back(sorted[pos].second);
    }
    if (!level.empty()) level.back()->next = leaf.get();
    mins.push_back(leaf->keys.front());
    level.push_back(std::move(leaf));
  }
  std::size_t nodes = level.size(), leaves = level.size(), height = 1;

  // Niveles internos: cada nodo agrupa entre t y 2t hijos.
  while (level.size() > 1) {
    std::size_t c = level.size();
    std::size_t m = (c + 2 * T - 1) / (2 * T);
    std::size_t b = c / m, r = c % m, idx = 0;
    std::vector<std::unique_ptr<BTreeNode>> up;
    std::vector<int32_t> upMins;
    for (std::size_t j = 0; j < m; ++j) {
      std::size_t take = b + (j < r ? 1 : 0);
      auto node = std::make_unique<BTreeNode>(false);
      upMins.push_back(mins[idx]);
      for (std::size_t k = 0; k < take; ++k, ++idx) {
        if (k > 0) node->keys.push_back(mins[idx]);   // separador = minimo del hijo derecho
        node->children.push_back(std::move(level[idx]));
      }
      up.push_back(std::move(node));
    }
    nodes += up.size();
    ++height;
    level = std::move(up);
    mins = std::move(upMins);
  }

  root_ = std::move(level.front());
  stats_.keys = N;
  stats_.height = height;
  stats_.nodes = nodes;
  stats_.leaves = leaves;
  stats_.splits = 0;
  log("Bulk load: " + std::to_string(N) + " claves, " + std::to_string(leaves) +
      " hojas, altura " + std::to_string(height));
  return true;
}

// ---------------------------------------------------------------- busqueda

bool BTree::search(int32_t key, RowID& out, std::size_t* nodesVisited) const {
  const BTreeNode* node = root_.get();
  std::size_t visited = 1;
  while (!node->leaf) {
    std::size_t i = static_cast<std::size_t>(
        std::upper_bound(node->keys.begin(), node->keys.end(), key) - node->keys.begin());
    node = node->children[i].get();
    ++visited;
  }
  if (nodesVisited) *nodesVisited = visited;
  auto it = std::lower_bound(node->keys.begin(), node->keys.end(), key);
  if (it == node->keys.end() || *it != key) return false;
  out = node->rowIds[static_cast<std::size_t>(it - node->keys.begin())];
  return true;
}

void BTree::rangeSearch(int64_t lo, int64_t hi, std::vector<RowID>& out,
                        std::size_t* nodesVisited) const {
  if (lo > hi) return;
  const int64_t kMin = std::numeric_limits<int32_t>::min();
  const int64_t kMax = std::numeric_limits<int32_t>::max();
  lo = std::max(lo, kMin);
  hi = std::min(hi, kMax);
  if (lo > hi) return;

  const int32_t start = static_cast<int32_t>(lo);
  const BTreeNode* node = root_.get();
  std::size_t visited = 1;
  while (!node->leaf) {
    std::size_t i = static_cast<std::size_t>(
        std::upper_bound(node->keys.begin(), node->keys.end(), start) - node->keys.begin());
    node = node->children[i].get();
    ++visited;
  }
  while (node) {                                  // se recorre la cadena de hojas
    std::size_t i = static_cast<std::size_t>(
        std::lower_bound(node->keys.begin(), node->keys.end(), start) - node->keys.begin());
    for (; i < node->keys.size(); ++i) {
      if (node->keys[i] > hi) { if (nodesVisited) *nodesVisited = visited; return; }
      out.push_back(node->rowIds[i]);
    }
    node = node->next;
    if (node) ++visited;
  }
  if (nodesVisited) *nodesVisited = visited;
}

// -------------------------------------------------------------- validacion

namespace {

struct Check {
  std::size_t t;
  std::size_t leafDepth = 0;
  bool leafDepthSet = false;
  std::string error;
  std::vector<const BTreeNode*> leaves;
};

bool fail(Check& c, const std::string& msg) { c.error = msg; return false; }

bool checkNode(const BTreeNode* n, bool isRoot, std::size_t depth, const int64_t* lo,
               const int64_t* hi, Check& c) {
  const std::size_t maxK = 2 * c.t - 1;
  if (n->keys.size() > maxK) return fail(c, "nodo con mas de 2t-1 claves");
  if (!isRoot && n->keys.size() < c.t - 1) return fail(c, "nodo con menos de t-1 claves");
  if (!std::is_sorted(n->keys.begin(), n->keys.end()) ||
      std::adjacent_find(n->keys.begin(), n->keys.end()) != n->keys.end())
    return fail(c, "claves desordenadas o repetidas dentro de un nodo");
  for (int32_t k : n->keys) {
    if (lo && k < *lo) return fail(c, "clave menor que la cota inferior del subarbol");
    if (hi && k >= *hi) return fail(c, "clave mayor o igual que la cota superior del subarbol");
  }
  if (n->leaf) {
    if (n->rowIds.size() != n->keys.size()) return fail(c, "hoja con #rowIds != #claves");
    if (!c.leafDepthSet) { c.leafDepth = depth; c.leafDepthSet = true; }
    else if (c.leafDepth != depth) return fail(c, "hojas a distinta profundidad");
    c.leaves.push_back(n);
    return true;
  }
  if (n->children.size() != n->keys.size() + 1) return fail(c, "interno con #hijos != #claves+1");
  if (isRoot && n->children.size() < 2) return fail(c, "raiz interna con menos de 2 hijos");
  for (std::size_t i = 0; i < n->children.size(); ++i) {
    int64_t childLo = i == 0 ? (lo ? *lo : 0) : n->keys[i - 1];
    int64_t childHi = i == n->keys.size() ? (hi ? *hi : 0) : n->keys[i];
    bool useLo = i > 0 || lo, useHi = i < n->keys.size() || hi;
    if (!checkNode(n->children[i].get(), false, depth + 1, useLo ? &childLo : nullptr,
                   useHi ? &childHi : nullptr, c))
      return false;
  }
  return true;
}

}  // namespace

bool BTree::validate(std::string* error) const {
  Check c;
  c.t = static_cast<std::size_t>(t_);
  bool ok = checkNode(root_.get(), true, 1, nullptr, nullptr, c);
  if (ok) {   // la cadena de hojas debe coincidir con el orden del arbol
    for (std::size_t i = 0; i + 1 < c.leaves.size(); ++i)
      if (c.leaves[i]->next != c.leaves[i + 1]) { ok = false; c.error = "cadena de hojas rota"; break; }
    if (ok && !c.leaves.empty() && c.leaves.back()->next != nullptr) {
      ok = false; c.error = "la ultima hoja tiene 'next'";
    }
  }
  if (ok) {
    std::size_t total = 0;
    for (auto* l : c.leaves) total += l->keys.size();
    if (total != stats_.keys) { ok = false; c.error = "el conteo de claves no coincide"; }
  }
  if (!ok && error) *error = c.error;
  return ok;
}

// ---------------------------------------------------------------- dump

void BTree::dump(std::ostream& os) const {
  std::vector<const BTreeNode*> level{root_.get()};
  std::size_t depth = 1;
  while (!level.empty()) {
    os << "Nivel " << depth << (level.front()->leaf ? " (hojas)" : "") << ": ";
    std::vector<const BTreeNode*> nextLevel;
    for (auto* n : level) {
      os << "[";
      for (std::size_t i = 0; i < n->keys.size(); ++i) os << (i ? " " : "") << n->keys[i];
      os << "] ";
      for (auto& c : n->children) nextLevel.push_back(c.get());
    }
    os << "\n";
    level = std::move(nextLevel);
    ++depth;
  }
}
