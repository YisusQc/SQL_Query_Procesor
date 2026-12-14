# 18. Demostración y preguntas del profesor

## Comandos de exposición

Desde la raíz del repositorio, con CMake, un compilador C++17, nlohmann/json y Python 3 instalados:

```bash
cmake -S . -B build
cmake --build build -j 4
ctest --test-dir build --output-on-failure
./tools/test_sgbd.sh
```

El script crea catálogo y datos temporales, inicia un servidor y usa clientes TCP con el mismo formato de tramas que `db_client`. Comprueba DDL, USE, INSERT, Index Scan, duplicados, independencia de bases, cinco clientes simultáneos, 120 inserciones, 80 lecturas y persistencia después de cerrar las conexiones y reiniciar el proceso. Finaliza con código distinto de cero ante una comprobación fallida y elimina la carpeta temporal. No toca los datos originales. Para una exposición interactiva con `db_client`, véanse los comandos de [16](16-creacion-de-bases-y-tablas.md).

En la auditoría se compilaron `main` y la versión actual en directorios aislados y se compararon por TCP cinco respuestas: un SELECT indexado, un SELECT secuencial y errores léxico, sintáctico y semántico. Coincidieron el formato y contenido al normalizar únicamente el tiempo variable. Esta muestra complementa las suites; no demuestra equivalencia para todas las entradas.

## Benchmark real: un millón de registros

Medición realizada el 13 de diciembre de 2026 en macOS 26.6.2, Intel Core i9-9880H a 2,30 GHz, 32 GiB de RAM, AppleClang 21, compilación CMake `Release`, grado B+ `t=128`. `tools/benchmark.cpp` generó 1.000.000 de estudiantes en un directorio temporal privado.

| Método | Consultas | Tiempo medio | Páginas por consulta | Nodos B+ por consulta |
|---|---:|---:|---:|---:|
| Index Scan, búsqueda puntual y fetch por RowID | 2.000 | 3,99 µs | 1,00 | 3,00 |
| Seq Scan hasta encontrar la clave | 20 | 26.017,10 µs | 4.931,05 | — |

La construcción del B+ por inserciones en orden aleatorio tardó 383,35 ms, con 5.678 splits y altura 3; la carga masiva tardó 20,96 ms y produjo altura 3. El cociente de medias calculado por el programa fue 6.528,11; no es una promesa de rendimiento general.

**Alcance de la medición:** Index Scan y Seq Scan usan cantidades y claves aleatorias diferentes; el Seq Scan se detiene al encontrar la fila, no siempre recorre toda la tabla. El contador mide cargas de página de `HeapFileReader`, no necesariamente lecturas físicas: la caché del sistema operativo puede intervenir. No se incluyen análisis SQL, red, generación de datos, concurrencia ni inserciones SQL persistentes. Una ejecución y un equipo no caracterizan la variabilidad ni el comportamiento bajo carga.

Para repetirla sin que el benchmark sobrescriba otro directorio temporal `bench_data`:

```bash
BENCH_DIR=$(mktemp -d /tmp/sql-bench.XXXXXX)
cmake -S . -B "$BENCH_DIR/build" -DCMAKE_BUILD_TYPE=Release
cmake --build "$BENCH_DIR/build" --target benchmark -j 4
TMPDIR="$BENCH_DIR" "$BENCH_DIR/build/benchmark" 1000000 2000 128 catalog/schema.json
rm -rf "$BENCH_DIR"
```

## Archivos y responsabilidades

| Archivos | Responsabilidad de los cambios |
|---|---|
| `src/common/Token.h`, `src/lexer/Keywords.h`, `src/lexer/Lexer.cpp` | Tokens y reconocimiento de INSERT, DDL y literales. |
| `src/parser/{Grammar,FirstFollow,ParsingTable,Parser}.{h,cpp}` | Producciones LL(1), FIRST/FOLLOW, tabla predictiva y árbol de derivación. |
| `src/ast/{ASTNode,ASTTranslator}.{h,cpp}`, `src/semantic/SemanticAnalyzer.{h,cpp}` | AST, traducción y validación de nombres, tipos, rangos y tamaños. |
| `src/catalog/CatalogManager.cpp`, `src/execution_engine/DatabaseManager.h` | Catálogos vacíos, bases, DDL, sesiones y reemplazo del catálogo. |
| `src/execution_engine/QueryService.h`, `src/storage/{HeapFile,IndexManager}.h`, `src/index/BTree.h` | Bloqueos por tabla, append persistente, unicidad e índice incremental. |
| `src/network/TCPServer.h`, `src/app/{db_server,main}.cpp` | Contexto TCP por conexión, apagado y adaptación de aplicaciones. |
| `tests/`, `CMakeLists.txt`, `tools/test_sgbd.sh` | Regresiones, registro de suites y demostración con archivos temporales. |
| `README.md`, `docs/03`–`docs/07`, `docs/10`–`docs/18`, `docs/README.md` | Descripciones técnicas actualizadas y documentación nueva. |

El detalle completo de los cambios de la rama se puede consultar con `git diff main` y `git status --short`; los archivos nuevos sin seguimiento aparecen en el segundo comando.

## Preguntas del profesor

**¿El sistema es persistente?** Sí, para la finalización y reinicio normales: `DatabaseManager` guarda los catálogos JSON y `HeapFileAppender::append` guarda registros en archivos `.tbl`. Tras reiniciar se abren esas rutas nuevamente. No hay garantía de durabilidad ante un corte abrupto: faltan `fsync`, WAL y recuperación automática.

**¿Qué se modificó para implementar la persistencia?** Se añadió `HeapFileAppender` en `src/storage/HeapFile.h` para abrir archivos existentes sin truncar; valida y actualiza páginas y cabecera. `DatabaseManager` crea catálogos mediante temporales y `rename`, y tablas mediante creación exclusiva. `QueryService::run` coordina la inserción y el marcador `.invalid`. `HeapFileWriter` sigue siendo un generador que trunca y no se usa para abrir tablas existentes.

**¿Qué archivos y funciones intervienen al insertar?** `Lexer::tokenize`, `Parser::parse` y `ASTTranslator::buildInsert` producen el AST; `SemanticAnalyzer::analyze` valida y ordena los valores. `QueryService::run` bloquea, verifica PK y serializa mediante `TupleSerializer::serialize`; `HeapFileAppender::append` devuelve el `RowID`; `IndexManager::insert` llama a `BTree::insert`. `TCPServer::session` devuelve el resultado por el protocolo de `Protocol.h`.

**¿Dónde se colocan los mutex y por qué?** En `DatabaseManager`, el mutex del registro protege el mapa y cada `Database::mutex` protege el catálogo y la vida del servicio. `QueryService::TableState::mutex` sincroniza el heap y el B+ por tabla; `IndexManager::mtx` protege el mapa de índices y sus cambios. `TCPServer` usa mutex para el registro de sesiones y el log. El orden y su alcance se detallan en [17](17-concurrencia-y-persistencia.md).

**¿Qué sucede si dos clientes acceden a la misma tabla?** Si ambos leen, sus `shared_lock` permiten ejecutarse simultáneamente y cada uno tiene su propio `TableScanner`. Si uno escribe, el bloqueo exclusivo impide que el otro lea o escriba hasta que termine. El orden de adquisición no garantiza equidad.

**¿Qué sucede si un cliente inserta mientras otro consulta?** La consulta espera si el INSERT mantiene el bloqueo exclusivo; si la consulta llegó primero, INSERT espera a que termine su lectura. Así el lector observa una tabla antes o después de la operación, no el intervalo entre la escritura del heap y la actualización del índice, dentro del mismo servidor.

**¿Qué sucede si dos clientes insertan la misma clave primaria?** `QueryService::run` mantiene el bloqueo exclusivo durante la búsqueda y la escritura. Uno inserta; el siguiente comprueba la misma clave y recibe `ERROR`. También se comprueba si `DB_NO_INDEX=1`; si no hay índice utilizable se recorre el heap. Una fila sin PK no tiene esta restricción.

**¿Qué sucede cuando existen millones de registros?** El B+ en memoria permite búsqueda puntual aproximadamente logarítmica y acceso directo por `RowID`; un Seq Scan puede leer muchas páginas. La medición anterior es un ejemplo real, no una garantía. Reconstruir el índice requiere leer registros y memoria para las claves; escaneos, concurrencia, tamaño de RAM y ausencia de buffer pool o índices en disco limitan la escalabilidad.

**¿Al crear una base de datos también se crea un árbol B+?** No. `DatabaseManager::createDatabase` crea directorio y catálogo vacío. El índice pertenece a una tabla con PK INT; `createTable` prepara el `QueryService` y llama a `warmUp` para inicializar el índice vacío de esa tabla.

**¿Cuándo se crea la raíz de un B+?** `BTree::BTree` crea una raíz hoja vacía cuando se instancia el índice. Si la raíz se desborda durante `BTree::insert`, se crea una raíz interna nueva y aumenta la altura. La carga masiva puede sustituir esa raíz inicial por el árbol construido.

**¿Cómo se generan y dividen los nodos?** `BTree::insertRec` inserta en una hoja ordenada. Con grado `t`, si excede `2t−1` claves divide la hoja y copia al padre el mínimo de la nueva hoja derecha; las hojas quedan enlazadas. Una división de nodo interno promociona su clave central y puede propagarse hasta la raíz. `BTree::bulkLoad` construye hojas y niveles internos a partir de pares ordenados, sin insertar uno por uno.

**¿Cómo se mantiene actualizado el índice?** Tras escribir el heap y obtener el RowID, `QueryService::run` llama a `IndexManager::insert`, que invoca `BTree::insert` bajo el bloqueo de tabla. No se reconstruye por cada INSERT. Ante un fallo se elimina el índice del mapa para impedir su uso y permitir su reconstrucción; la respuesta advierte que la fila pudo quedar guardada.

**¿Cómo se recuperan las tablas después de reiniciar?** `DatabaseManager` abre la base predeterminada con sus rutas y las demás bajo demanda desde `<data_dir>/databases/<base>/schema.json`. `CatalogManager::loadFromFile` carga metadatos; `TableScanner` y `HeapFileReader` abren los `.tbl`. Esto es reapertura normal, no recuperación transaccional tras un fallo.

**¿Cómo se reconstruye el B+?** `IndexManager::get` llama a `build` si falta el índice: `TableScanner` recorre el heap, recoge clave INT y RowID, los ordena y `BTree::bulkLoad` construye el árbol en memoria. Si hay duplicados, la carga falla y no se usa ese índice. CREATE TABLE sustituye el servicio de la base, por lo que sus otros índices también se reconstruyen perezosamente al necesitarlos.

**¿Qué faltaría para convertir el proyecto en un SGBD comercial?** Además de las propuestas siguientes, harían falta seguridad y autenticación, permisos, administración, optimización de consultas, integridad más amplia, respaldo y recuperación probados, observabilidad y pruebas de carga/fallos rigurosas. La implementación actual es académica y no ofrece esas garantías.

## Propuestas futuras: teoría, no implementadas

- **WAL:** registrar cambios con identificadores de transacción y posiciones de log; garantizar que el log llegue a almacenamiento estable antes de publicar páginas de datos. Harían falta checksums, orden de escritura, `fsync` y truncado seguro del log.
- **Transacciones ACID:** definir límites de transacción y coordinar modificaciones de catálogo, heap e índices como una unidad; aislamiento y durabilidad requieren políticas explícitas y recuperación comprobada.
- **COMMIT y ROLLBACK:** agregar estados de transacción, registros de confirmación y datos suficientes para deshacer cambios, manteniendo bloqueos o versiones hasta resolver la operación.
- **Recuperación ante fallos:** analizar el WAL en el arranque, rehacer operaciones confirmadas y deshacer las incompletas de forma idempotente; incorporar checkpoints y pruebas con interrupciones inyectadas.
- **MVCC:** guardar versiones con identificadores de creación/borrado y administrar instantáneas para lecturas; definir recolección de versiones y reglas de conflicto.
- **Buffer pool:** introducir una caché compartida de páginas con fijación, páginas sucias, reemplazo y sincronización; coordinar el vaciado con WAL y los bloqueos.
- **B+ persistente:** almacenar nodos paginados, metadatos de raíz y enlaces de hojas, actualizar sus páginas de forma recuperable y gestionar divisiones coherentes con el log.
- **Bloqueos por página o registro:** sustituir o complementar el bloqueo de tabla por una tabla de bloqueos con jerarquía e intención; definir orden, esperas, liberación y tratamiento de deadlocks. Mayor granularidad aumenta concurrencia y complejidad.
