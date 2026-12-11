# 01. Arquitectura del proyecto y del módulo de consultas

> Revisado frente al código de `main` del repositorio, commit `34a6bc60337232eebe24729a52ec080e46026e80` (10-12-2026).

## Objetivo

El proyecto es un motor educativo de consultas `SELECT` en C++17. El **módulo de análisis de consultas** convierte SQL textual en un AST validado y tipado; el módulo de ejecución lee registros desde archivos y devuelve filas. Los clientes de red no ejecutan el parser: llaman a un servicio que orquesta las etapas.

## Flujo real de extremo a extremo

```mermaid
flowchart TD
    C[db_client: SQL] --> P[Protocol: trama TCP de 4 bytes + payload]
    P --> S[TCPServer: sesión por cliente]
    S --> Q[QueryService.run: string SQL]
    Q --> L[Lexer: vector<Token>]
    L --> R[Parser predictivo LL(1): ParseResult + AST]
    R --> A[SemanticAnalyzer + CatalogManager: AST tipado]
    A --> E[QueryExecutor: QueryResult]
    E --> SC[TableScanner / ExpressionEvaluator]
    SC --> D[HeapFile / TupleSerializer; B+ Tree opcional]
    Q --> F[Respuesta textual OK o ERROR]
    F --> S
    S --> P
    P --> C
```

### Frontera del módulo de análisis

- **Entrada:** SQL en `std::string`.
- **Interfaz intermedia:** `std::vector<Token>`, `ParseResult`, `SelectStmtNode`, `SemanticResult`.
- **Salida útil al ejecutor:** referencia a `SelectStmtNode` **solo cuando** pasó léxico, sintaxis y semántica. El AST ya contiene nombres resueltos, `DataType`, casts numéricos y proyección explícita (incluido `SELECT *` expandido).
- **Fuera de alcance del analizador:** lectura física de filas, índice B+, decisiones de acceso, sockets y presentación tabular.

## Código que conecta las etapas

- `src/execution_engine/QueryService.h`: prepara una vez `Grammar`, `FirstFollow`, `ParsingTable` y `CatalogManager`; en cada petición crea lexer, tokens, parser, semántico y ejecutor.
- `src/app/db_server.cpp`: arranca `QueryService`, precarga índices y le pasa un callback a `TCPServer`.
- `src/app/db_client.cpp`: cliente interactivo de TCP.
- `src/app/main.cpp`: **herramienta de diagnóstico de análisis**, muestra el AST, no consulta datos de archivos. No es el mismo recorrido que `db_server`.
- `src/execution_engine/QueryExecutor.h`: consume AST validado y produce filas reales.

## Estado y concurrencia

En el servidor, la gramática, la tabla LL(1) y el catálogo son compartidos de solo lectura. Los tokens, el AST y el resultado del análisis pertenecen a cada llamada a `QueryService::run`. Cada ejecución crea su propio `TableScanner`; los índices compartidos se inicializan/protegen mediante `shared_mutex` en `IndexManager`. El servidor usa un `std::thread` por cliente conectado.

## Alcance

El lenguaje soporta `SELECT`, una tabla en `FROM`, proyección `*` o columnas separadas por comas, `WHERE` opcional, comparaciones `=`, `<>`/`!=`, `<`, `>`, `<=`, `>=` y `AND`/`OR` (`AND` con más precedencia). No implementa `JOIN`, `ORDER BY`, `GROUP BY`, alias, subconsultas, paréntesis, funciones ni `NULL` SQL. 

**Importante:** no existe una fase de optimización basada en costes; el ejecutor elige por una heurística simple entre `Index Scan` y `Seq Scan`.

## Lecturas complementarias

- [02. Lexer](02-analizador-lexico.md) a [12. Semántica](12-analizador-semantico.md): fundamentos y estructuras internas.
- [08. Contratos entre fases](08-contrato-entre-fases.md).
- [14. Integración real con ejecutor y red](14-integracion-analizador-ejecutor-red.md).
- [13. Almacenamiento e índices](13-almacenamiento-e-indices.md): módulo desarrollado por otros integrantes.
