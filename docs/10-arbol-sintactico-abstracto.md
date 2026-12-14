# 10. Árbol de Sintaxis Abstracta (AST) y decoración de tipos

## Por qué no basta con tokens

El vector de tokens describe *qué se escribió*; el AST describe *cómo se relacionan* las columnas, la tabla, los valores y las operaciones. El ejecutor necesita saber qué proyectar y qué condición evaluar, no recorrer una cadena SQL de nuevo.

## Nodos concretos (`src/ast/ASTNode.h`)

| Nodo | Datos relevantes |
|---|---|
| `ASTNode` | `Position pos`, destructor virtual |
| `SelectStmtNode` | `tableName`, `tablePos`, proyección y `whereCondition` |
| `ColumnNode` | Nombre y `inferredType` de columna de SELECT |
| `WildcardNode` | Comodín `*` pendiente de expansión |
| `IdentifierNode` | Columna usada en WHERE y tipo resuelto |
| `LiteralNode` | Lexema constante y tipo de origen |
| `BinaryExprNode` | `TokenType op`, `left`, `right`, tipo de resultado |
| `CastExprNode` | `expression`, `targetType` para INT -> FLOAT |

Nodos de expresión comienzan con `DataType::UNKNOWN`, excepto los literales (ya tipados léxicamente). Los hijos se gestionan con `std::unique_ptr` para propiedad exclusiva y destrucción automática.

## Construcción desde la derivación LL(1)

La ruta real es `Parser::parse()` -> árbol de derivación temporal (`ParseTreeNode`: `productionId`, `matchedToken`, hijos) -> `ASTTranslator::build()` -> `SelectStmtNode`. `ASTBuilder` continúa en la base como implementación histórica/probada, pero **no se usa en `QueryService`**. No se repite la gramática con un segundo parser en producción.

`ASTTranslator` elimina del AST colas auxiliares como `COLUMN_TAIL`, `AND_TAIL`, `OR_TAIL`; deja conceptos significativos. Su bucle de acumulación preserva asociatividad izquierda y `AND > OR`.

## Ejemplo de AST decorado

```sql
SELECT nombre, promedio FROM estudiantes
WHERE edad >= 18 AND promedio >= 14;
```

```text
SelectStmt [tabla=estudiantes]
  Projection
    Column: nombre [VARCHAR]
    Column: promedio [FLOAT]
  Where
    AND [BOOLEAN]
      >= [BOOLEAN]
        Identifier: edad [INT]
        Literal: 18 [INT]
      >= [BOOLEAN]
        Identifier: promedio [FLOAT]
        ImplicitCast: FLOAT [FLOAT]
          Literal: 14 [INT]
```

El `CastExprNode` **no altera el literal original**, sino que lo envuelve para documentar la conversión semántica. En tiempo de ejecución, `ExpressionEvaluator` evalúa ese nodo sobre el valor real.

## Expansión de `SELECT *`

Durante el parsing el proyecto genera `WildcardNode`. Solo después de validar la tabla, `SemanticAnalyzer` lo sustituye por `ColumnNode` explícitos obtenidos en orden `ordinal` de `CatalogManager`. Así el ejecutor no necesita interpretar `*`; consume una proyección concreta.

## Posiciones precisas

`SelectStmtNode.pos` viene de SELECT; `tablePos` del identificador después de FROM; cada columna, literal e identificador conserva `token.pos`; `BinaryExprNode` usa la posición del operador. Estos campos alimentan `SemanticError` y ayudan a señalar la parte responsable.

## Uso desde el ejecutor

`QueryExecutor::execute(const SelectStmtNode&)` no modifica el árbol. Extrae `tableName`, la proyección ya expandida y `whereCondition`; crea `ColumnIndex` para el esquema de la tupla y aplica `ExpressionEvaluator` fila por fila. El AST **no se envía por TCP**: viaja dentro del proceso del servidor entre funciones C++.

## Limitaciones

No hay nodo de join, subconsulta, agregado o agrupación; sin soporte de `NULL` ni semántica de tres valores. El AST tipado habilita la **ejecución inmediata**, no constituye por sí solo un plan físico optimizado.


`InsertStmtNode` conserva el token de la tabla y los tokens de las columnas y literales, incluidas sus posiciones. Se produce desde el árbol de derivación LL(1); la tupla ordenada y tipada se crea durante el análisis semántico.

`DDLStmtNode` conserva el tipo de sentencia, nombre y definiciones de columnas con sus tokens y posiciones.
