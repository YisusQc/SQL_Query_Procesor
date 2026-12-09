# Fase 1 (almacenamiento + B+ Tree) y servidor concurrente — cómo compilar y probar

## Requisitos
- g++ ≥ 9 o clang con C++17, CMake ≥ 3.16, `pthread`
- `nlohmann_json` (Ubuntu: `sudo apt install nlohmann-json3-dev`)
- Linux/macOS (sockets POSIX)

## Compilar
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

## Pruebas automatizadas (desde la raíz del repo)
```bash
ctest --test-dir build --output-on-failure      # todas
./build/btree_tests                              # B+ Tree: inserciones masivas, split, bulk load, casos límite
./build/storage_tests                            # serializador, páginas, RowIDs, archivos inválidos
./build/integration_tests                        # pipeline completo, Index == Seq Scan, 8 hilos concurrentes
```

## Demo de la Fase 1
```bash
./build/btree_demo 2 15          # inserción con t=2: muestra cada split y el crecimiento de altura
./build/benchmark 1000000 2000   # Index Scan vs Full Table Scan (tiempo, páginas leídas, nodos)
```

## Servidor y clientes
```bash
./build/gen_data data                               # crea data/*.tbl (5000 / 1000 / 10000 registros)
./build/db_server 5432 catalog/schema.json data     # añade DB_NO_INDEX=1 delante para forzar Seq Scan
./build/db_client 127.0.0.1 5432                    # en 5 terminales distintas
./tools/test_concurrencia.sh 5432                   # 5 clientes simultáneos automáticos
```

## Grado `t` del B+ Tree
`t = 128` (255 claves máx. por nodo ≈ 3 KB, cabe en una página de 4 KB; altura 3 con 1 M de claves).
La demo de splits usa `t = 2`. Detalle en `docs/13-almacenamiento-e-indices.md`.

## Agregar a `.gitignore`
```
data/
*.tbl
```
