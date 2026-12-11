# 14. Integración real: analizador ↔ ejecutor ↔ almacenamiento ↔ red

> Complemento de [08. Contratos](08-contrato-entre-fases.md). No reemplaza [13. Almacenamiento e índices](13-almacenamiento-e-indices.md), que corresponde a otro módulo.

## `QueryService`: pieza integradora real

`src/execution_engine/QueryService.h` **ya existe** en el repositorio. Se construye con `QueryService(schemaPath, dataDir, btreeDegree)` y conserva:

```cpp
Grammar grammar;
FirstFollow firstFollow;
ParsingTable parsingTable;
CatalogManager catalog;
std::string dataDir;
mutable IndexManager indexes;
std::atomic<bool> useIndexes{true};
```

Se verifican LL(1), tabla y carga del JSON al iniciar; el servidor prepara opcionalmente índices con `warmUp()`. Después, por cada `run(const std::string& sql) const`:

```cpp
Lexer lexer(sql);
auto tokens = lexer.tokenize();
Parser parser(tokens, parsingTable, grammar);
ParseResult parsed = parser.parse(false, false);
if (!parsed.accepted || !parsed.ast) return "ERROR\n" + formatParseError(parsed);
SemanticAnalyzer semantic(catalog);
SemanticResult sem = semantic.analyze(*parsed.ast);
if (!sem.valid) return "ERROR\n" + formatSemanticErrors(sem);
QueryExecutor executor(catalog, dataDir, useIndexes ? &indexes : nullptr);
QueryResult rows = executor.execute(*parsed.ast);
return "OK\n" + render(rows);
```

`run()` captura `std::exception` y convierte fallos posteriores en `ERROR\nError de ejecucion: ...`.

## Integración de la consulta con datos en disco

1. El analizador comprueba nombres/tipos con el **JSON**; no toca registros.
2. El ejecutor crea `TableScanner(catalog, stmt.tableName, dataDir)` y recibe `schema()` en orden ordinal.
3. `tbl::resolvePath` convierte `logical://estudiantes` y `dataDir=data` en `data/estudiantes.tbl` (o usa la ruta explícita si no empieza por `logical://`).
4. `TupleSerializer` conoce el tamaño y tipo de cada columna. `HeapFileReader` lee páginas; `TableScanner::next()` deserializa `tbl::Tuple`.
5. `QueryExecutor` crea `ColumnIndex` (`unordered_map<string,size_t>`) para transformar nombre de columna en posición dentro de la tupla.
6. `ExpressionEvaluator::evaluateCondition` calcula WHERE sobre cada fila candidata; si devuelve true, se proyectan las columnas elegidas y se agregan al `QueryResult`.

**Contratos de valores:** `tbl::Value = std::variant<int32_t,double,std::string,bool>`, `tbl::Tuple = std::vector<tbl::Value>`, `QueryResult = {header,rows,ms,access,pagesRead,indexNodes}`. El texto de la tabla se genera en `QueryService::render`, no dentro del analizador.

## Elección física y relación con el AST

No hay un optimizador general ni un árbol de plan físico independiente. `QueryExecutor::extractKeyRange` busca si un `WHERE` con conjunciones AND restringe la **PK INT** mediante un literal con `=`, `<`, `<=`, `>` o `>=`. Si existe índice B+ disponible, `rangeSearch` devuelve `RowID` para cargar tuplas por `scanner.fetch`; si no, se hace `Seq Scan`. OR y `<>` no habilitan esa heurística.

**En ambos métodos** se evalúa el `WHERE` completo; el índice ofrece candidatos, pero no sustituye el filtro semántico. Con `SELECT *`, el ejecutor ya recibe la lista explícita expandida por la semántica.

## Envío multiusuario y límites de la conexión

- `db_server.cpp` crea **una** instancia compartida de `QueryService`; pasa `[&service](const std::string& sql) { return service.run(sql); }` a `TCPServer`.
- `TCPServer` usa un `std::thread` por conexión y llama al mismo callback por cada trama recibida.
- `proto::sendFrame` y `recvFrame` emplean `[uint32_t N en big-endian][N bytes de mensaje]`, para resolver la fragmentación de TCP. En recepción se rechazan tramas mayores de 16 MiB.
- El cuerpo de solicitud es texto SQL (no JSON); la respuesta es `OK\n<tabla>`, o `ERROR\n<diagnostico>`.
- `db_client.cpp` mide el tiempo total ida/vuelta y muestra el cuerpo; el servidor mide aparte el tiempo de ejecución (`QueryResult.ms`).

No se envían `Token`, `ParseResult`, `SemanticResult`, ni nodos AST por red: son objetos internos del proceso servidor.

## Concurrencia y fallos

Las estructuras de gramática/tabla/catálogo permanecen en lectura compartida. Cada `run` crea tokens y AST propios; cada `QueryExecutor` construye su `TableScanner` con archivo, buffer y contador propios. `IndexManager` serializa construcción de índices con `shared_mutex` y permite lecturas paralelas. Si falla una consulta, se devuelve un mensaje `ERROR`, y la sesión puede continuar.

**Límites:** solo operaciones SELECT, sin transacciones, modificaciones concurrentes, planificador de costes ni buffer pool global de varias páginas. El lector de HeapFile tiene un buffer local de **una** página; no equivale a un Buffer Manager completo.

## Nota al equipo

`src/app/main.cpp` es una CLI antigua que **solo valida e imprime AST**; no llama a `QueryService` ni devuelve datos. Además, en la revisión del commit indicada en `01-arquitectura.md`, termina con `return 1;` incluso cuando hay éxito: convendría `return 0;` para que su estado de salida sea correcto. Esto no afecta a `db_server` ni a `QueryService`.

## Referencias del código

- [`QueryService.h`](https://github.com/YisusQc/SQL_Query_Procesor/blob/34a6bc60337232eebe24729a52ec080e46026e80/src/execution_engine/QueryService.h)
- [`QueryExecutor.h`](https://github.com/YisusQc/SQL_Query_Procesor/blob/34a6bc60337232eebe24729a52ec080e46026e80/src/execution_engine/QueryExecutor.h)
- [`TupleSerializer.h`](https://github.com/YisusQc/SQL_Query_Procesor/blob/34a6bc60337232eebe24729a52ec080e46026e80/src/storage/TupleSerializer.h)
- [`TCPServer.h`](https://github.com/YisusQc/SQL_Query_Procesor/blob/34a6bc60337232eebe24729a52ec080e46026e80/src/network/TCPServer.h)
