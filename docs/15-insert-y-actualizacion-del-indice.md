# 15. INSERT, persistencia e índice B+

Se admiten `INSERT INTO tabla VALUES (...)` y `INSERT INTO tabla (columnas...) VALUES (...)`. La lista explícita puede reordenarse, pero debe incluir cada columna exactamente una vez: el formato no representa NULL ni valores por defecto. `VARCHAR` admite hasta 31 bytes, INT es de 32 bits con signo y FLOAT es un `double` finito. Un literal entero también puede asignarse a FLOAT. CREATE DATABASE, CREATE TABLE y USE se describen en [16](16-creacion-de-bases-y-tablas.md).

## Flujo

1. `Lexer`, `Grammar`, `FirstFollow`, `ParsingTable` y `Parser` reconocen la sentencia usando las producciones 29–38. `ASTTranslator::buildInsert` construye `InsertStmtNode` a partir del árbol de derivación, conservando posiciones. La gramática se comprueba LL(1) al iniciar `QueryService`.
2. `SemanticAnalyzer::analyze(InsertStmtNode, Tuple&)` resuelve tabla y columnas, comprueba cantidad, nombres repetidos, tipos, rangos y longitud; produce una tupla en orden del catálogo. Los diagnósticos llevan posición.
3. `QueryService::run` serializa la tupla con `TupleSerializer`, adquiere el bloqueo exclusivo de la tabla y comprueba cada clave primaria. Para una PK INT usa el B+ disponible aun con `DB_NO_INDEX=1`; de lo contrario recorre la tabla secuencialmente.
4. El servicio crea un marcador `<archivo>.invalid`, llama `HeapFileAppender::append`, que valida cabecera, longitud y última página y devuelve el RowID. Actualiza la página y la cabecera sin usar el escritor truncador. Los RowID existentes no cambian.
5. `IndexManager::insert` usa `BTree::insert` con la clave y RowID. Las divisiones de nodos son las del árbol existente. Si falla la actualización, el índice se elimina del mapa y se reconstruirá desde el heap en la próxima consulta; la respuesta informa que el registro se persistió pese al error. Al terminar correctamente se retira el marcador y se devuelve `OK\n1 fila insertada.\n` mediante el protocolo TCP existente. SELECT conserva su salida y métricas.

## Bloqueos

Cada instancia de `QueryService` mantiene un registro de estados por nombre de tabla normalizado. El mutex del registro se adquiere brevemente para obtener un `shared_ptr` estable y se libera antes de bloquear la tabla. SELECT mantiene `shared_lock` desde antes de acceder al heap/índice hasta terminar la consulta. INSERT mantiene `unique_lock` durante unicidad, escritura y actualización del índice. Consultas a tablas distintas pueden avanzar simultáneamente. Después del bloqueo de tabla se puede adquirir el mutex interno de `IndexManager`; nunca se adquiere el mutex de tabla mientras se sostiene el mutex del índice. Cada instancia de QueryService mantiene un catálogo inmutable; el gestor sustituye la instancia bajo el bloqueo exclusivo de la base al crear una tabla. La gramática es inmutable.

Los bloqueos coordinan los clientes que comparten la misma instancia de `QueryService` del servidor; no coordinan procesos o instancias independientes que abran los mismos archivos. No debe ejecutarse más de un servidor sobre el mismo directorio de datos.

## Persistencia y fallos

Las operaciones comprueban escritura, flush y cierre; tras un reinicio normal los registros se conservan y el índice en memoria se reconstruye desde el heap. Si falla el append, no se devuelve OK: el estado en memoria y el marcador bloquean posteriores lecturas y escrituras. El lector también valida tamaño, cabecera y contadores al leer páginas. Un marcador residual requiere revisión y recuperación manual; no debe borrarse sin comprobar el archivo. Si el marcador no puede crearse se rechaza la operación antes de escribir. Si no puede retirarse tras una escritura, se informa error y se bloquea la tabla.

No hay WAL, fsync ni reemplazo atómico de la página y la cabecera. Por tanto, un corte de energía o fallo del sistema puede perder escrituras o el marcador, o dejar bytes parcialmente escritos sin detección completa. No se garantiza recuperación ni durabilidad ante caídas abruptas. Tampoco hay transacciones, MVCC, buffer pool o índice persistente; son mejoras futuras. Un error posterior a la escritura puede significar que el registro sí quedó guardado: verificar antes de reintentar.

## Demostración aislada

Desde la raíz, compilar y crear datos en una carpeta temporal nueva (el generador trunca sus destinos, por eso no debe usarse sobre datos existentes):

```bash
cmake -S . -B build
cmake --build build -j 4
ctest --test-dir build --output-on-failure
DEMO_DIR=$(mktemp -d /tmp/sql_insert_demo.XXXXXX)
echo "Datos temporales: $DEMO_DIR"
./build/gen_data "$DEMO_DIR" catalog/schema.json
./build/db_server 5432 catalog/schema.json "$DEMO_DIR" 4
```

En otras terminales, desde la raíz:

```bash
./build/db_client 127.0.0.1 5432
```

Introducir en un cliente:

```sql
INSERT INTO estudiantes VALUES (6001, 'Claudia', 22, 18.5, TRUE);
SELECT * FROM estudiantes WHERE id = 6001;
```

En otro cliente:

```sql
INSERT INTO estudiantes (id, nombre, edad, promedio, activo) VALUES (6002, 'Ana', 23, 17.5, TRUE);
SELECT * FROM estudiantes WHERE id = 6002;
```

Reiniciar el servidor apuntando a la misma carpeta temporal permite comprobar persistencia. `exit;` cierra cada cliente. Eliminar esa carpeta solo cuando ya no se necesiten los datos.
