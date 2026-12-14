#ifndef INDEX_MANAGER_H
#define INDEX_MANAGER_H

// Administra un indice B+ por tabla sobre su clave primaria INT. Los indices
// se construyen por carga masiva (bulk load) la primera vez que una tabla se
// consulta (o con warmUp al iniciar). INSERT actualiza el arbol existente.
//
// QueryService protege cada arbol con el mutex de su tabla; el mutex de este
// administrador protege el mapa, la construccion y la actualizacion.

#include <algorithm>
#include <cctype>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../catalog/CatalogManager.h"
#include "../execution_engine/TableScanner.h"
#include "../index/BTree.h"

struct TableIndex {
  std::string column;                // columna indexada (en minusculas)
  std::unique_ptr<BTree> tree;       // nullptr si la tabla no tiene PK INT
};

class IndexManager {
private:
  const CatalogManager& catalog;
  std::string dataDir;
  int degree;
  mutable std::shared_mutex mtx;
  std::unordered_map<std::string, TableIndex> indexes;

  static std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
  }

  TableIndex build(const std::string& table) const {
    TableIndex idx;
    auto cols = catalog.getColumnsInOrdinalOrder(table);
    std::size_t pk = cols.size();
    for (std::size_t i = 0; i < cols.size(); ++i)
      if (cols[i]->primaryKey && cols[i]->type == DataType::INT) { pk = i; break; }
    if (pk == cols.size()) return idx;     // sin clave primaria INT: no hay indice

    TableScanner scanner(catalog, table, dataDir);
    std::vector<std::pair<int32_t, storage::RowID>> entries;
    entries.reserve(scanner.numRecords());
    tbl::Tuple tuple;
    storage::RowID rid;
    while (scanner.next(tuple, &rid)) entries.emplace_back(std::get<int32_t>(tuple[pk]), rid);
    std::sort(entries.begin(), entries.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });

    idx.column = lower(cols[pk]->name);
    idx.tree = std::make_unique<BTree>(degree);
    if (!idx.tree->bulkLoad(entries)) idx.tree.reset();   // duplicados en la PK: sin indice
    return idx;
  }

public:
  IndexManager(const CatalogManager& cat, std::string dir, int t = 128)
      : catalog(cat), dataDir(std::move(dir)), degree(t) {}

  // Devuelve el indice de la tabla (construyendolo si hace falta) o nullptr.
  // El puntero requiere que el llamador mantenga el bloqueo de la tabla;
  // invalidate() y la sustitucion del gestor terminan su vida.
  const TableIndex* get(const std::string& table) {
    const std::string key = lower(table);
    {
      std::shared_lock<std::shared_mutex> lk(mtx);
      auto it = indexes.find(key);
      if (it != indexes.end()) return it->second.tree ? &it->second : nullptr;
    }
    std::unique_lock<std::shared_mutex> lk(mtx);
    auto it = indexes.find(key);                       // otro hilo pudo construirlo
    if (it == indexes.end()) it = indexes.emplace(key, build(key)).first;
    return it->second.tree ? &it->second : nullptr;
  }

  // El llamador mantiene el bloqueo exclusivo de la tabla; nunca se modifica
  // un arbol mientras otro hilo lo consulta.
  void insert(const std::string& table, int32_t key, storage::RowID rid) {
    std::unique_lock<std::shared_mutex> lk(mtx);
    auto it = indexes.find(lower(table));
    if (it == indexes.end() || !it->second.tree) return;
    try {
      if (!it->second.tree->insert(key, rid)) throw std::runtime_error("Clave duplicada en indice");
    } catch (...) {
      indexes.erase(it); // reconstruccion diferida desde el heap
      throw;
    }
  }

  void invalidate(const std::string& table) {
    std::unique_lock<std::shared_mutex> lk(mtx);
    indexes.erase(lower(table));
  }

  void warmUp(const std::vector<std::string>& tables) {
    for (auto& t : tables) get(t);
  }
};

#endif
