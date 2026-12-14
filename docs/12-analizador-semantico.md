# 12. Analizador semántico y diagnóstico de esquema/tipos

## Entrada y salida

`SemanticAnalyzer` recibe un `const CatalogManager&` al construirse y analiza `SelectStmtNode&`. Devuelve `SemanticResult {bool valid; std::vector<SemanticError> errors;}`. **No devuelve otro AST:** decora el objeto recibido *in situ* cuando hay información resoluble; solo debe usarse para ejecutar si `valid==true`.

## Flujo de validación (`src/semantic/SemanticAnalyzer.cpp`)

1. **FROM:** `catalog.getTable(stmt.tableName)`. Si da `nullptr`, emitir `TABLE_NOT_FOUND` con `stmt.tablePos`; no se intenta resolver columnas sin tabla.
2. **SELECT:** buscar cada `ColumnNode` mediante `catalog.getColumn(tabla,columna)`; si no existe `COLUMN_NOT_FOUND`. Guardar nombres normalizados en `std::unordered_set` para detectar `DUPLICATE_COLUMN` aunque cambie la capitalización.
3. **WHERE:** recorrer recursivamente el AST de expresiones mediante `inferExpression`. Resolver cada `IdentifierNode`, tomar tipo de `LiteralNode`, validar cada comparación y cada `AND`/`OR`.
4. **Tipado:** comparación válida -> `DataType::BOOLEAN`. `AND` y `OR` requieren BOOLEAN en ambos hijos. Valores con tipo `UNKNOWN` evitan diagnósticos de incompatibilidad en cascada.
5. **Coerción:** para INT vs FLOAT insertar `CastExprNode` en el hijo INT, manteniendo el literal o identificador original.
6. **`SELECT *`:** cuando no hay errores, reemplazar `WildcardNode` por `ColumnNode` en orden ordinal desde catálogo.
7. **Resultado:** `valid = errors.empty()`; si falla, `QueryService` devuelve `ERROR` y nunca llama al ejecutor.

## Matriz de tipos aplicada

| Pares de tipos | = / <> | < / > / <= / >= |
|---|---|---|
| INT / INT; FLOAT / FLOAT | sí | sí |
| INT / FLOAT; FLOAT / INT | sí, cast INT -> FLOAT | sí, cast |
| VARCHAR / VARCHAR | sí | sí (orden lexicográfico) |
| BOOLEAN / BOOLEAN | sí | **no** |
| VARCHAR / INT, BOOLEAN / FLOAT, etc. | no | no |

El código de la gramática exige `IDENTIFIER RELATIONAL_OPERATOR VALUE`; `WHERE activo` aislado no es válido, pero `WHERE activo = TRUE` sí. BOOLEAN admite solo igualdad/desigualdad. `NULL` y lógica de tres valores no están implementados.

## Estructura precisa del error

```cpp
enum class SemanticErrorCode {
  TABLE_NOT_FOUND, COLUMN_NOT_FOUND, DUPLICATE_COLUMN,
  INCOMPATIBLE_TYPES, INVALID_LOGICAL_OPERAND, INVALID_OPERATOR
};
struct SemanticError {
  SemanticErrorCode code;
  std::string message;
  std::string lexeme;
  Position pos;
};
```

`SemanticResult.errors` es un `std::vector`: permite acumular errores independientes; por ejemplo, varias columnas mal escritas en SELECT. Las posiciones se obtienen de `ColumnNode.pos`, `IdentifierNode.pos`, `BinaryExprNode.pos` o `tablePos`. `QueryService::formatSemanticErrors` serializa sus mensajes como texto después de `ERROR\n`.

## Ejemplos y explicación de cómo sabe qué falla

- `SELECT telefono FROM estudiantes;`: el parser acepta la secuencia, pero `catalog.getColumn("estudiantes","telefono") == nullptr`, por lo que se informa columna inexistente en la posición del identificador.
- `SELECT nombre FROM profesores;`: `catalog.getTable("profesores") == nullptr` y se informa tabla inexistente en `tablePos`.
- `SELECT edad FROM estudiantes WHERE edad='veinte';`: el catálogo informa `edad: INT`, el nodo literal tiene `VARCHAR`; la matriz de compatibilidad rechaza el par con `INCOMPATIBLE_TYPES` en la posición del operador `=`.
- `SELECT promedio FROM estudiantes WHERE promedio >= 14;`: el catálogo informa `promedio: FLOAT`, el literal 14 es INT; se agrega `CastExprNode(INT -> FLOAT)` y el resultado de `>=` es BOOLEAN.

## Relación con el almacenamiento

La semántica **sí usa `catalog/schema.json`**, pero **no lee registros**. El mismo catálogo sirve a `TableScanner` para localizar `storage` y conocer el orden/tamaño de las columnas; es otra etapa. Es posible que la semántica acepte una tabla que aparece en JSON pero cuyo `.tbl` no existe: se trata de error de ejecución, no semántico.

## Frontera con el servidor

`QueryService::run(sql)` ejecuta `parser.parse(false,false)`, luego `analyzer.analyze(*parsed.ast)` únicamente cuando `accepted && ast`. Este aislamiento evita que una consulta inválida llegue al escáner de filas. La respuesta al cliente es textual; el AST permanece en el servidor.


Para INSERT, `SemanticAnalyzer::analyze(InsertStmtNode, Tuple&)` valida tabla, lista completa de columnas sin duplicados, cantidad, tipos, rango numérico y longitud VARCHAR. Produce una tupla en orden ordinal. La unicidad de la clave primaria se comprueba posteriormente bajo el bloqueo exclusivo de la tabla, antes de escribir; véase [15](15-insert-y-actualizacion-del-indice.md).

Para DDL, `SemanticAnalyzer::analyze(DDLStmtNode)` valida nombres, columnas, tipos, tamaño de registro y PRIMARY KEY INT única; la existencia de bases se comprueba en `DatabaseManager`.

Los literales numéricos de SELECT también se comprueban antes de ejecutar: INT debe caber en 32 bits y FLOAT debe ser finito. Esto evita discrepancias entre Index Scan y Seq Scan por conversiones fuera de rango.
