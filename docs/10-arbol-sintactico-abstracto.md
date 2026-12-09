# 10. Árbol de Sintaxis Abstracta (AST)

## 1. Propósito

El **AST** representa la consulta SQL de forma estructurada, independientemente de las producciones auxiliares usadas por el parser LL(1). Es la entrada del análisis semántico y, tras ser validado y decorado, puede convertirse en la entrada de un futuro planificador de ejecución.

A diferencia de un árbol de derivación, el AST no necesita nodos como `COLUMN_TAIL`, `AND_TAIL` u `OR_TAIL` ni los separadores sintácticos. Conserva conceptos: consulta, tabla, proyección, expresiones y literales.

## 2. Nodos del proyecto

| Clase | Significado | Información principal |
|---|---|---|
| `ASTNode` | Base polimórfica | `Position pos` y destructor virtual. |
| `SelectStmtNode` | Consulta SELECT | `tableName`, `tablePos`, `projection`, `whereCondition`. |
| `ProjectionItemNode` | Base de ítems SELECT | Posición de origen. |
| `ColumnNode` | Columna proyectada | Nombre y `inferredType`. |
| `WildcardNode` | `*` antes de validación | Posición del `*`. |
| `ExpressionNode` | Base de expresiones | `inferredType`. |
| `IdentifierNode` | Columna en una condición | Nombre y tipo resuelto. |
| `LiteralNode` | Constante | Lexema y tipo inicial. |
| `BinaryExprNode` | Operador relacional o lógico | Operador, izquierda y derecha. |
| `CastExprNode` | Coerción implícita | Expresión y tipo de destino. |

El `SelectStmtNode` representa el nombre de la tabla como una cadena con posición de origen, no como un nodo `TableNode`. Es una decisión de implementación válida para el subconjunto actual.

## 3. Propiedad de nodos y seguridad de memoria

Los hijos de cada nodo se poseen mediante `std::unique_ptr`. El AST pertenece al `ParseResult` hasta que se entregue a otra etapa mediante movimiento (`std::move`) o se destruya el resultado.

Este diseño evita liberar dos veces el mismo nodo y hace explícita la responsabilidad de cada fase. Los nodos no deben almacenar punteros a `Token` temporales; deben **copiar** las posiciones, lexemas u otros datos que necesiten conservar.

## 4. Origen del AST: parser LL(1) y traducción

1. El lexer produce `std::vector<Token>`.
2. El parser LL(1) aplica la tabla predictiva usando una pila explícita.
3. A medida que reconoce, construye un **árbol de derivación temporal** con ID de producción y tokens reconocidos.
4. Tras la aceptación, `ASTTranslator` sintetiza el AST a partir de esa derivación.
5. Se destruye la derivación temporal y queda el AST en `ParseResult`.

Se trata de **traducción dirigida por la sintaxis con evaluación diferida**: las acciones están asociadas a las producciones, aunque el AST final se construye al terminar la derivación válida. No se ejecuta un segundo reconocimiento gramatical de la consulta.

`ASTBuilder` fue un constructor independiente utilizado durante el desarrollo inicial; puede conservarse para pruebas históricas, pero la fuente de verdad del flujo integrado es `Parser` + `ASTTranslator`.

## 5. Ejemplo sin decoración semántica

```sql
SELECT nombre, promedio
FROM estudiantes
WHERE edad >= 18 AND promedio >= 14;
```

```text
SelectStmt
  Table: estudiantes
  Projection
    Column: nombre [UNKNOWN]
    Column: promedio [UNKNOWN]
  Where
    AND [UNKNOWN]
      >= [UNKNOWN]
        Identifier: edad [UNKNOWN]
        Literal: 18 [INT]
      >= [UNKNOWN]
        Identifier: promedio [UNKNOWN]
        Literal: 14 [INT]
```

Un nodo literal conoce su tipo gracias al token. Un identificador necesita una consulta al catálogo para obtener el suyo; el resultado de un operador binario será validado por el análisis semántico.

## 6. Ejemplo después de la validación semántica

Para el catálogo de prueba, el AST decorado incluirá:

```text
SelectStmt
  Table: estudiantes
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

El `CastExprNode` documenta que un literal INT se promueve a FLOAT para una comparación numérica. Se conserva el `LiteralNode` INT original como hijo del cast.

## 7. Precedencia y asociatividad

La gramática establece `AND` con mayor precedencia que `OR`. El traductor acumula las expresiones con asociación izquierda, por ejemplo:

```text
A OR B AND C  =>  OR(A, AND(B,C))
A AND B AND C => AND(AND(A,B),C)
```

No se admiten paréntesis de agrupación en esta fase.

## 8. `SELECT *` y los tipos

Antes de la verificación semántica, `SELECT *` es `WildcardNode`. Después de consultar `CatalogManager`, se sustituye por columnas explícitas en **orden ordinal**, cada una decorada con `DataType`. Para nombres repetidos de una proyección explícita, la política es rechazarlos (sin distinguir mayúsculas/minúsculas).

## 9. Ubicaciones de diagnóstico

Cada nodo conserva `Position` proveniente de los tokens: `SelectStmtNode.pos` proviene de SELECT; `tablePos` proviene del identificador de FROM; las columnas, literales, identificadores y operadores mantienen la posición del token correspondiente.

Esto permite asociar errores de tabla, columna u operador a una línea y columna precisas.

## 10. Límite del AST actual

El AST sirve para la gramática restringida de SELECT; no expresa JOIN, subconsultas, alias, funciones o NULL. Tampoco representa por sí solo un plan físico. Es la estructura que un futuro planificador deberá **consumir**, no ejecutar directamente.
