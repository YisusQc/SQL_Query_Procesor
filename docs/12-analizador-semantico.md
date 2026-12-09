# Analizador semántico (Lab 6)

## Entrada y salida

- Entrada: `SelectStmtNode` producido **solo** si el parser LL(1) acepta la consulta, y un `CatalogManager` cargado.
- Salida: `SemanticResult { valid, errors }`. El AST se decora **en el mismo objeto**; únicamente debe utilizarse como AST semántico cuando `valid == true`.
- El módulo no lee registros reales ni páginas en disco.

## Resolución de nombres

1. Se busca la tabla de `FROM` en el catálogo. Si no existe, se informa `TABLE_NOT_FOUND` y no se continúan las consultas de columnas.
2. Cada columna de `SELECT` se busca **solo** dentro de la tabla indicada en `FROM`.
3. Cada `IdentifierNode` de `WHERE` también se resuelve en esa misma tabla.
4. Los identificadores se comparan sin distinguir mayúsculas de minúsculas.
5. El lexema y la `Position` originales se conservan para los errores.

## Expansión de `SELECT *`

Se sustituye el nodo `WildcardNode` por una colección de `ColumnNode` obtenidos mediante `getColumnsInOrdinalOrder(table)`. Se asigna a cada columna el `DataType` del catálogo.

## Duplicados

Se rechazan las proyecciones explícitas de nombres de columna repetidos, ignorando mayúsculas/minúsculas. El `SELECT *` puro no se considera repetición explícita.

## Compatibilidad de tipos

| Tipo izquierdo | Tipo derecho | `=` y `<>` | `<`, `>`, `<=`, `>=` |
| --- | --- | --- | --- |
| INT | INT | sí | sí |
| FLOAT | FLOAT | sí | sí |
| INT | FLOAT | sí, promoción | sí, promoción |
| FLOAT | INT | sí, promoción | sí, promoción |
| VARCHAR | VARCHAR | sí | sí (orden lexicográfico) |
| BOOLEAN | BOOLEAN | sí | no |
| Otros | Otros | no | no |

- `INT → FLOAT` es la única coerción implícita admitida y se representa mediante `CastExprNode`.
- Cada comparación válida produce `BOOLEAN`.
- `AND` y `OR` requieren ambos operandos `BOOLEAN` y producen `BOOLEAN`.
- La gramática actual exige que `WHERE` contenga una o más comparaciones, por lo que una columna booleana aislada (`WHERE activo`) no es sintácticamente válida. `WHERE activo = TRUE` sí lo es.
- `NULL`, tipos SQL dependientes de `NULL` y funciones no forman parte del subconjunto.

## Errores

`SemanticError` conserva `code`, `message`, `lexeme` y `Position`. Se pueden acumular errores independientes. Para impedir errores en cascada, las expresiones cuyo tipo no pudo resolverse tienen `DataType::UNKNOWN` y no producen errores secundarios de incompatibilidad.

El análisis no se ejecuta si el parser informa error léxico o sintáctico.
