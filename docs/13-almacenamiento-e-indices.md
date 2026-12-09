# 13. Almacenamiento en disco, índice B+ y servidor concurrente (Fases 1 y 3)

## 1. Arquitectura

```text
 db_client (REPL)  ──TCP──►  TCPServer ──► hilo por cliente
                                              │
                                              ▼
                  Lexer → Parser LL(1) → Semántico (AST decorado)
                                              │
                                              ▼
                         Ejecutor ──► ¿WHERE restringe la PK? ── sí ─► Index Scan (B+ Tree → RowIDs)
                                              │                                   │
                                              └────────── no ─► Seq Scan          │
                                                                  │               │
                                                                  ▼               ▼
                                                       TableScanner (cursor propio) → HeapFile (páginas de 4 KB)
```

| Módulo | Carpeta | Responsabilidad |
|---|---|---|
| Administrador de páginas | `src/storage/HeapFile.h` | Archivo de páginas de 4096 B; asigna `RowID = (página, ranura)`; cuenta I/O |
| Serializador de tuplas | `src/storage/TupleSerializer.h` | `Tuple` ⇄ bytes (INT, FLOAT, VARCHAR, BOOLEAN) |
| Árbol B+ | `src/index/BTree.{h,cpp}` | `insert`, `search`, `rangeSearch`, `bulkLoad`, `validate`, split, log de balanceo |
| Gestor de índices | `src/storage/IndexManager.h` | Un B+ por tabla sobre su PK `INT`; construcción por bulk load; `std::shared_mutex` |
| Scanner | `src/execution_engine/TableScanner.h` | Seq Scan y fetch por RowID con cursor propio por consulta |
| Ejecutor | `src/execution_engine/ReferenceExecutor.h` | WHERE (postorden), proyección, elección Index/Seq Scan |
| Pipeline | `src/execution_engine/QueryService.h` | Lexer → Parser → Semántico → Ejecutor, formatea `OK`/`ERROR` |
| Red | `src/network/` | Protocolo con prefijo de longitud y servidor multihilo |

## 2. Formato en disco

```text
Página 0 (cabecera): magic "HEAP" | tamaño de registro | #registros | #páginas de datos
Página k ≥ 1       : [uint32 nº de registros][registro 0][registro 1]...[relleno hasta 4096]
```

Registros de tamaño fijo: `INT` 4 B, `FLOAT` 8 B, `BOOLEAN` 1 B, `VARCHAR` 32 B (se trunca a 31 caracteres).
Con `estudiantes` (49 B/registro) caben 83 registros por página. El catálogo mantiene `storage: "logical://estudiantes"`;
`resolvePath` lo traduce a `data/estudiantes.tbl`.

## 3. Árbol B+ y grado `t`

- Cada nodo (salvo la raíz) tiene entre `t-1` y `2t-1` claves. Los nodos internos solo guían la búsqueda; las hojas guardan `(clave, RowID)` y están enlazadas para recorrer rangos.
- **Split:** al llegar a `2t` claves el nodo se parte en dos de `t` claves; en una hoja la clave separadora se *copia* hacia el padre, en un nodo interno *sube*. Si se divide la raíz, el árbol crece una unidad en altura.
- **Bulk load:** construye de abajo hacia arriba desde pares ordenados, repartiendo las claves de forma pareja para que ningún nodo viole el mínimo `t-1`.
- **Grado elegido: `t = 128`** (hasta 255 claves por nodo). Un nodo ocupa ≈ 255·4 B (claves) + 256·8 B (hijos) ≈ 3 KB, es decir, **cabe en una página de 4 KB**, que es lo que se haría con un árbol paginado en disco. Con 1 000 000 de claves la altura es 3 (3 nodos por búsqueda). Para la demo de splits se usa `t = 2`.
- Las claves son únicas y el índice cubre la **clave primaria `INT`** de cada tabla. El índice vive en memoria y se reconstruye con bulk load al iniciar el servidor.

## 4. Sincronización

- Todas las operaciones del servidor son de **solo lectura**.
- `CatalogManager`, gramática y tabla LL(1) se construyen una vez y después solo se leen (`const`).
- Cada consulta crea su propio `TableScanner` → su propio `std::ifstream`, buffer de página y contador de I/O: **no existe puntero de archivo compartido** (sin carreras en `seekg/read`).
- Los B+ Tree son inmutables tras el bulk load; `search`/`rangeSearch` son `const` y no escriben nada.
- `IndexManager` usa `std::shared_mutex`: `shared_lock` para consultar (varios lectores a la vez) y `unique_lock` solo para construir un índice la primera vez (doble verificación).
- Sin bloqueos anidados → no hay posibilidad de deadlock. El log del servidor usa un `std::mutex` propio para no mezclar líneas.
- Verificado con ThreadSanitizer (0 advertencias) en 8 hilos × 100 consultas.

## 5. Protocolo TCP

```text
[4 bytes: longitud N, big-endian][N bytes de payload]
Cliente → servidor : texto SQL (termina en ';')
Servidor → cliente : "OK\n<tabla>\n<N> fila(s) recuperada(s) en <t> ms\nAcceso: <método> | paginas leidas: <p>"
                     "ERROR\n<mensaje léxico | sintáctico | semántico | ejecución>"
```

`recv` se repite hasta completar la trama (lectura fragmentada). `send` usa `MSG_NOSIGNAL` y se ignora `SIGPIPE`, de modo que un cliente que se desconecta abruptamente solo termina su propio hilo, que cierra el socket.

## 6. Resultados del benchmark (`./build/benchmark 1000000 2000 128`)

| Método | Consultas | µs / consulta | páginas leídas / consulta | nodos de índice |
|---|---|---|---|---|
| Index Scan (B+ Tree) | 2000 | ≈ 2.4 | 1 | 3 |
| Full Table Scan | 20 | ≈ 17 600 | ≈ 7 328 | – |

Con 200 000 registros: ≈ 1 531 páginas por Full Scan frente a 1 con el índice. La ganancia crece con `n` (O(n) vs O(log n)).
Construcción del índice (200 000 claves, `t=128`): insert uno a uno ≈ 46 ms (1101 splits) frente a bulk load ≈ 1.7 ms.
*(Los tiempos exactos dependen de la máquina; repitan la medición en la suya para el informe.)*

## 7. Limitaciones conocidas

- VARCHAR de ancho fijo (32 B), porque el catálogo no guarda longitudes.
- Sin soporte de `NULL` (el catálogo marca `nullable` pero no se implementa lógica de tres valores).
- Índice únicamente sobre PK `INT` y en memoria; el Index Scan se usa con `=`, `<`, `<=`, `>`, `>=` combinados con `AND`. Con `OR` o `<>` se usa Seq Scan para no perder filas.
- La gramática del parser solo admite `columna OP literal` (no `5 < id`).
