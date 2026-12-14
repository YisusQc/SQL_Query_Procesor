# 17. Concurrencia y persistencia

## Arquitectura

```mermaid
flowchart LR
  C1[Cliente TCP 1] --> T[TCPServer y SessionFactory]
  C2[Cliente TCP 2] --> T
  T --> M[DatabaseManager: Session por conexión]
  M --> D1[Base default: QueryService]
  M --> D2[Otra base: QueryService]
  D1 --> Q1[TableScanner e IndexManager]
  D2 --> Q2[TableScanner e IndexManager]
  Q1 --> H1[Catálogo JSON y heap .tbl]
  Q2 --> H2[Catálogo JSON y heap .tbl]
```

`TCPServer::session` crea un handler independiente mediante `SessionFactory`. `DatabaseManager::Session::selected` inicia en `default` y pertenece a una conexión. `DatabaseManager::run` usa el lexer y el parser LL(1), atiende DDL/USE y delega SELECT/INSERT al `QueryService` de la base. `QueryService::run` construye el AST, llama a `SemanticAnalyzer` y a `QueryExecutor` o a la ruta de inserción. El protocolo sigue siendo una trama de 4 bytes de longitud en red seguida del texto, con estado `OK` o `ERROR`.

En el apagado programático, `TCPServer::stop` deja de aceptar, aplica `shutdown` a las conexiones registradas y espera a que terminen sus sesiones. El llamador debe unir el hilo externo que ejecuta `serve()` antes de destruir el servidor. La aplicación `db_server` no instala un manejador de señales para cierre ordenado; en la demostración se cierran los clientes y se termina el proceso entre consultas.

## Bloqueos y vida útil

1. `DatabaseManager::registryMutex_` protege el mapa de bases y su creación/carga. Se libera antes de adquirir el bloqueo de una base.
2. Cada `Database` tiene un `shared_mutex`: `run` toma `shared_lock` durante SELECT/INSERT; `createTable` toma `unique_lock` durante validación, creación de archivos y sustitución del `QueryService`. Esto conserva la vida del catálogo y de los índices que usan los lectores.
3. Cada `QueryService` mantiene objetos `TableState` por nombre normalizado. `statesMutex` solo protege el mapa y se libera antes de tomar `TableState::mutex`. SELECT mantiene `shared_lock` mientras accede a datos e índice; INSERT mantiene `unique_lock` desde la comprobación de duplicados hasta actualizar el heap y el índice. Distintos lectores pueden compartir una tabla; un escritor excluye lectores y escritores de esa tabla. Otras tablas y bases pueden avanzar, salvo que DDL espere o mantenga el bloqueo exclusivo de la base.
4. `IndexManager::mtx` protege su mapa y la construcción/actualización del B+. Se adquiere después del bloqueo de tabla. Los punteros devueltos por `get` se usan mientras se mantiene ese bloqueo; la invalidación del índice o sustitución del servicio termina su vida.

Orden: **registro de bases (liberado) → base → registro de tablas (liberado) → tabla → índice**. El catálogo de cada servicio es inmutable; `CREATE TABLE` sustituye el servicio solamente después de que terminen las operaciones de la base. No se adquiere el bloqueo de base o tabla mientras se sostiene el de índice. Los bloqueos son locales al proceso: dos servidores independientes sobre los mismos archivos no están coordinados. No hay garantía de equidad de `std::shared_mutex` ni detección de inanición.

## Almacenamiento e INSERT

El catálogo predeterminado y los datos usan las rutas recibidas por el servidor. Cada base creada tiene `<data_dir>/databases/<base>/schema.json` y `data/<tabla>.tbl`. El catálogo registra tipos, orden, clave primaria y ubicación. `DatabaseManager::createDatabase` y `createTable` escriben el JSON en un temporal del mismo directorio y lo reemplazan con `rename`; la creación de un heap usa `O_EXCL` para no sobrescribir un archivo previo.

```mermaid
flowchart TD
  A[INSERT y análisis LL1] --> B[SemanticAnalyzer: tipos, tamaño y columnas]
  B --> C[Bloqueo exclusivo de tabla]
  C --> D[Comprobar PK en B+ o Seq Scan]
  D --> E[Crear marcador .invalid]
  E --> F[HeapFileAppender: página y cabecera]
  F --> G[IndexManager: BTree insert con RowID]
  G --> H[Retirar marcador y devolver OK]
```

`TupleSerializer::serialize` convierte la tupla al formato de longitud fija. `HeapFileAppender::append` valida cabecera y última página, conserva RowID, escribe la página y actualiza contadores; comprueba escritura, flush y cierre. El marcador se crea antes de modificar el archivo. Tras un error de escritura, la tabla queda bloqueada en memoria y mediante el marcador; su revisión es manual. Si la escritura tuvo éxito pero falló el índice, se invalida el B+ y se informa que la fila puede haberse persistido. El siguiente acceso puede reconstruirlo con `IndexManager::build`, `TableScanner` y `BTree::bulkLoad`.

El B+ solo vive en memoria. `CREATE TABLE` inicializa el índice vacío si existe PK INT; tras reiniciar, la primera consulta que lo necesita lo reconstruye de los datos. Sin PK INT, se usa Seq Scan. `DB_NO_INDEX=1` fuerza Seq Scan para SELECT, pero INSERT sigue comprobando unicidad.

## Garantías y límites

Con escrituras terminadas y reinicio normal, catálogos y heaps permanecen y el índice se reconstruye. El reemplazo del catálogo es atómico en el mismo sistema de archivos, pero no es una transacción con el heap. No hay `fsync`, WAL ni recuperación automática: una caída de energía puede perder una escritura, el marcador o parte de un archivo. Un error después de escribir puede indicar que la fila sí quedó almacenada; verificar antes de reintentar. No se ejecutaron pruebas de fallos parciales reales de disco. Las características avanzadas propuestas se detallan en [18](18-demostracion-y-preguntas-del-profesor.md).
