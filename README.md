# Motor de consultas SQL en disco con servidor TCP concurrente

Proyecto en **C++17** que implementa, de extremo a extremo, un servidor de base de datos relacional para sentencias `SELECT`, `INSERT`, `CREATE DATABASE`, `CREATE TABLE` y `USE`:

```text
 db_client (REPL) ──TCP──► db_server ──► un hilo por cliente
                                            │
        Lexer ─► Parser LL(1) ─► Analizador semántico (AST decorado con tipos)
                                            │
                                            ▼
                    QueryExecutor + ExpressionEvaluator (WHERE / SELECT)
                          │                              │
              Index Scan (B+ Tree → RowIDs)         Seq Scan
                          └───────────┬──────────────────┘
                                      ▼
                  TableScanner (cursor propio por consulta) ─► archivos de páginas en disco
```

Las consultas se ejecutan sobre archivos de datos reales (páginas de 4 KB con `RowID`), se aceleran con un índice **B+ Tree** sobre la clave primaria y se atienden en paralelo desde varios clientes TCP, con aislamiento de fallos por sesión.

## Características

- **Lexer, Parser LL(1) y AST:** tokens con posición, gramática de `SELECT ... FROM ... [WHERE ...];`, FIRST/FOLLOW, tabla predictiva y AST construido por traducción dirigida por la sintaxis.
- **Catálogo y análisis semántico:** metadatos desde `catalog/schema.json` (3 tablas), existencia de tablas y columnas, expansión de `SELECT *`, tipos de las comparaciones y coerción `INT → FLOAT` con `CastExprNode`.
- **Almacenamiento en disco (`src/storage`):** archivo de páginas de 4 KB, `RowID = (página, ranura)`, serializador de tuplas `INT`, `FLOAT`, `VARCHAR` y `BOOLEAN`.
- **Índice B+ Tree (`src/index`):** `insert`, `search`, búsqueda por rango, división de nodos (*split*) con registro de cada división, carga masiva (*bulk load*) y verificación de invariantes.
- **Motor de ejecución (`src/execution_engine`):** `ExpressionEvaluator` (recorrido postorden del AST, sin estado), `QueryExecutor` (escaneo, filtro, proyección y tiempo en ms), `TableScanner` (SeqScan y acceso por `RowID`) y `QueryService` (pipeline completo). El ejecutor elige **Index Scan** cuando el `WHERE` restringe la clave primaria y **Seq Scan** en los demás casos.
- **Red (`src/network`):** protocolo con prefijo de longitud, lectura fragmentada, servidor con un `std::thread` por cliente y cliente interactivo (REPL).
- **Concurrencia segura:** cada consulta usa su propio descriptor de archivo y su propio buffer de página; cada catálogo en uso y la gramática son de solo lectura; un `shared_mutex` por tabla protege el acceso concurrente al heap y al índice.

## Subconjunto SQL

```sql
SELECT nombre, edad
FROM estudiantes
WHERE edad >= 18 AND activo = TRUE;
```

INSERT requiere un valor para cada columna, con lista opcional en cualquier orden. VARCHAR admite hasta 31 bytes. Véase [INSERT, persistencia y concurrencia](docs/15-insert-y-actualizacion-del-indice.md).

Una sola tabla en `FROM`, proyección explícita o `*`, comparaciones `=`, `<>` / `!=`, `<`, `>`, `<=`, `>=` entre una columna y un literal, y operadores `AND`, `OR` (precedencia `AND` > `OR`). Tipos: `INT`, `FLOAT`, `VARCHAR`, `BOOLEAN`. No se admiten `JOIN`, subconsultas, paréntesis, `ORDER BY`, `GROUP BY`, alias, funciones ni `NULL` con lógica de tres valores. Tablas de prueba: `estudiantes`, `cursos` y `matriculas`.

## Organización

```text
src/common/            Tokens y posiciones
src/lexer/             Analizador léxico
src/parser/            Gramática, FIRST/FOLLOW, tabla LL(1) y parser
src/ast/               Nodos del AST, traductor e impresor
src/catalog/           Metadatos y CatalogManager
src/semantic/          Validaciones semánticas
src/storage/           Páginas (HeapFile), RowID, serializador de tuplas, IndexManager, generador de datos
src/index/             B+ Tree (BTree, BTreeNode)
src/execution_engine/  TableScanner, ExpressionEvaluator, QueryExecutor, QueryService
src/network/           Protocolo TCP y TCPServer
src/app/               sql_processor (consola), db_server y db_client
catalog/               Esquema JSON de prueba
tests/                 Pruebas con CTest
tools/                 gen_data, benchmark, btree_demo y scripts de demostración
docs/                  Documentación técnica
```

## Requisitos

- Compilador C++17 (g++ ≥ 9 o clang), **CMake ≥ 3.16** y `pthread`.
- **nlohmann/json**: Ubuntu/WSL `sudo apt install nlohmann-json3-dev`; macOS `brew install nlohmann-json`; Arch `sudo pacman -S nlohmann-json`.
- Linux o macOS (sockets POSIX). En Windows, usar WSL2.

## Compilación

Desde cero, con un solo comando (deja `db_server`, `db_client` y `gen_data` en `./bin`):

```bash
./build.sh
```

O manualmente (en macOS, añadir `-DCMAKE_PREFIX_PATH="$(brew --prefix)"` si CMake no encuentra `nlohmann_json`):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Todos los ejecutables se enlazan con `Threads::Threads` (`-pthread`). Los binarios compilados no se versionan (dependen de la plataforma); se generan con `./build.sh`.

## Uso: servidor y clientes

Ejecutar siempre desde la raíz del repositorio (se usa `catalog/schema.json`).

```bash
./bin/gen_data data                                    # ATENCION: sobrescribe archivos existentes; usar carpeta nueva
./bin/db_server 5432 catalog/schema.json data          # servidor: [puerto] [esquema] [carpeta de datos] [t del B+ Tree]
./bin/db_client 127.0.0.1 5432                         # cliente: abrir uno por terminal (hasta N clientes simultáneos)
```

Ejemplo de sesión en un cliente (las consultas terminan en `;`, `exit;` cierra):

```text
sql> SELECT id, nombre, edad FROM estudiantes WHERE id >= 100 AND id <= 102;
+-----+---------------+------+
| id  | nombre        | edad |
+-----+---------------+------+
| 100 | Mateo Torres  | 40   |
| 101 | Carlos Flores | 25   |
| 102 | Carlos Flores | 28   |
+-----+---------------+------+
3 fila(s) recuperada(s) en 0.039 ms
Acceso: Index Scan (B+ Tree sobre 'id') | paginas leidas: 1 | nodos de indice visitados: 2
Tiempo de respuesta (ida y vuelta): 0.193 ms
sql> SELEC * FROM x;
[ERROR]
========== ERROR SINTACTICO ==========
Error sintactico.
Linea: 1, columna: 1
Token encontrado: IDENTIFIER ('SELEC')
Tokens esperados: KEYWORD_SELECT
```

Las consultas con errores léxicos, sintácticos o semánticos devuelven `[ERROR]` con un diagnóstico detallado (línea/columna, lexema o token encontrado, tokens esperados según la tabla LL(1), o la tabla/columna inexistente) sin cerrar la conexión. Para comparar sin índices, iniciar el servidor con `DB_NO_INDEX=1 ./bin/db_server ...` (siempre Seq Scan).

**Demostración de concurrencia:** con el servidor levantado, `./tools/test_concurrencia.sh 5432` lanza 5 clientes simultáneos sobre la misma tabla (resultados válidos, 0 filas y error) y luego termina abruptamente a un cliente (`kill -9`) mientras otros siguen consultando.

## Pruebas

```bash
ctest --test-dir build --output-on-failure      # las 14 suites
./tools/test_sgbd.sh                           # demostración TCP con datos temporales
```

| Suite | Qué verifica |
|---|---|
| `LexerTests`, `GrammarTests`, `ParserTests`, `CatalogTests`, `ASTTests`, `ParserASTTests`, `SemanticTests` | Compilador de consultas (lexer, gramática LL(1), parser, catálogo, AST y semántica) |
| `BTreeTests` | B+ Tree: 20 000 inserciones ascendentes/descendentes/aleatorias con `t` = 2…128, split y crecimiento de altura, búsqueda por rango, bulk load (N de 0 a 100 000), duplicados y casos límite |
| `StorageTests` | Serializador (ida y vuelta, truncado, tipos erróneos), páginas, `RowID`, conteo de I/O, archivos inválidos y tabla vacía |
| `IntegrationTests` | Pipeline completo, Index Scan ≡ Seq Scan, elección del método de acceso, errores y 8 hilos × 100 consultas |
| `ExecutorTests` | Exactitud valor por valor de 63 consultas (todos los operadores, `AND`/`OR`, 4 tipos, proyecciones) frente a un cálculo independiente en C++, con y sin índices |
| `InsertTests`, `DDLTests` | Escrituras, DDL, sesiones, persistencia y concurrencia sobre datos temporales |
| `NetworkTests` | Protocolo: peticiones fragmentadas byte a byte, tramas pegadas, respuesta de 10 000 filas, 0 filas, errores léxico/sintáctico/semántico, desconexiones abruptas (cierre a medias, RST, longitud absurda), 8 clientes simultáneos con comparación exacta del contenido y apagado sin hilos huérfanos |

## Fase 1: almacenamiento e índices (demostración)

```bash
./build/btree_demo 2 15          # inserción con t=2: muestra cada split y el crecimiento de altura
BENCH_DIR=$(mktemp -d /tmp/sql-bench.XXXXXX)
TMPDIR="$BENCH_DIR" ./build/benchmark 200000 2000
rm -rf "$BENCH_DIR"              # evita reutilizar /tmp/bench_data de otro trabajo
```

Resultado histórico del benchmark (200 000 registros, `t = 128`, macOS Intel):

| Método | µs / consulta | páginas leídas / consulta |
|---|---|---|
| Index Scan (B+ Tree) | ≈ 3.7 | 1 |
| Full Table Scan | ≈ 7 740 | ≈ 1 281 |

Construcción del índice: inserción uno a uno ≈ 50 ms (1 061 splits) frente a carga masiva ≈ 2.9 ms. El grado `t = 128` hace que un nodo ocupe ≈ 3 KB y quepa en una página de 4 KB. Detalles de diseño en `docs/13-almacenamiento-e-indices.md`.

## Requisitos del trabajo final y dónde están

| Requisito | Dónde |
|---|---|
| Lexer, Parser LL(1), semántico | `src/lexer`, `src/parser`, `src/semantic` |
| Adaptador de almacenamiento thread-safe | `src/execution_engine/TableScanner.h`, `src/storage` |
| `ExpressionEvaluator` | `src/execution_engine/ExpressionEvaluator.h` |
| `QueryExecutor` (con tiempo en ms) | `src/execution_engine/QueryExecutor.h` |
| `TCPServer` y cliente | `src/network/TCPServer.h`, `src/app/db_server.cpp`, `src/app/db_client.cpp` |
| ≥ 3 tablas con ≥ 1 000 registros | `tools/gen_data.cpp` (5 000 / 1 000 / 10 000) |
| ≥ 5 clientes simultáneos, sin corrupción | `NetworkTests`, `tools/test_concurrencia.sh` |
| Aislamiento de errores y desconexiones abruptas | `NetworkTests`, `tools/test_concurrencia.sh` |

## Documentación

- `docs/01-arquitectura.md` a `docs/08-contrato-entre-fases.md`: fundamentos de lexer y parser.
- `docs/09-catalogo-de-metadatos.md`: estructura del catálogo y esquema.
- `docs/10-arbol-sintactico-abstracto.md`: AST, nodos y tipos.
- `docs/11-traduccion-dirigida-por-la-sintaxis.md`: acciones asociadas a las 47 producciones.
- `docs/12-analizador-semantico.md`: reglas y errores semánticos.
- `docs/13-almacenamiento-e-indices.md`: almacenamiento por páginas, B+ Tree, sincronización, protocolo TCP y benchmark.
- [docs/17-concurrencia-y-persistencia.md](docs/17-concurrencia-y-persistencia.md): bloqueos y garantías.
- [docs/18-demostracion-y-preguntas-del-profesor.md](docs/18-demostracion-y-preguntas-del-profesor.md): demostración, medición de un millón de registros y preguntas técnicas.

## Limitaciones conocidas

- `VARCHAR` de ancho fijo (32 bytes; INSERT rechaza valores de más de 31 bytes), porque el catálogo no guarda longitudes.
- Sin soporte de `NULL` (el catálogo conserva `nullable`, pero no hay lógica de tres valores).
- El índice cubre solo la clave primaria `INT` de cada tabla, vive en memoria y se reconstruye por carga masiva al acceder a la tabla.
- El Index Scan se usa con `=`, `<`, `<=`, `>`, `>=` unidos por `AND`; con `OR` o `<>` se hace Seq Scan para no perder filas.
- La gramática solo admite `columna OP literal` (no `5 < id`).
- No se admiten UPDATE ni DELETE; INSERT exige todos los campos. CREATE TABLE admite hasta una PK INT.

## Crear bases y tablas

Cada conexión empieza en `default`, que utiliza el catálogo y directorio configurados al iniciar el servidor. `CREATE DATABASE nombre;` crea una base bajo `<data_dir>/databases/nombre/`; `USE nombre;` cambia solo la sesión. Consulte [creación de bases y tablas](docs/16-creacion-de-bases-y-tablas.md).

```sql
CREATE DATABASE universidad;
USE universidad;
CREATE TABLE alumnos (id INT PRIMARY KEY, nombre VARCHAR, edad INT);
INSERT INTO alumnos VALUES (1, 'Ana', 22);
SELECT * FROM alumnos WHERE id = 1;
```

## INSERT

```sql
INSERT INTO estudiantes VALUES (6001, 'Claudia', 22, 18.5, TRUE);
INSERT INTO estudiantes (id, nombre, edad, promedio, activo) VALUES (6002, 'Ana', 23, 17.5, TRUE);
SELECT * FROM estudiantes WHERE id = 6001;
```

El índice se actualiza sin reconstrucción por cada registro; se reconstruye al reiniciar. No hay WAL ni recuperación garantizada ante cortes abruptos. Consulte [las limitaciones y la demostración aislada](docs/15-insert-y-actualizacion-del-indice.md).
