# 11. Traducción Dirigida por la Sintaxis (SDT)

## 1. Objetivo y método elegido

Una **traducción dirigida por la sintaxis** asocia reglas para construir información a las producciones de una gramática. Este proyecto conserva el **reconocimiento predictivo LL(1) no recursivo** y construye una **derivación temporal**: los nodos de esa derivación recuerdan la producción aplicada y los tokens reconocidos. Después de la aceptación, `ASTTranslator` evalúa los atributos y produce el AST.

Se trata de una **evaluación diferida** de acciones semánticas, no de una segunda pasada de parsing. La validación semántica de tablas y tipos ocurre **después** en `SemanticAnalyzer`.

## 2. Atributos

### Sintetizados

| Símbolo | Atributo sintetizado | Contenido |
|---|---|---|
| `QUERY` | `ast` | `SelectStmtNode`. |
| `SELECT_CLAUSE` | `projection` | Lista de ítems proyectados. |
| `PROJECTION`, `COLUMN_LIST`, `COLUMN_TAIL` | `items` | Vector de `ColumnNode` o `WildcardNode`. |
| `FROM_CLAUSE` | `table` | Nombre y `Position` de la tabla. |
| `WHERE_OPT` | `expr?` | Expresión opcional o ausencia. |
| `EXPRESSION`, `AND_EXPRESSION`, `CONDITION` | `expr` | Subárbol `ExpressionNode`. |
| `RELATIONAL_OPERATOR` | `op` | `TokenType` del operador. |
| `VALUE` | `expr` | `IdentifierNode` o `LiteralNode`. |

### Heredados (modelo conceptual)

En las colas recursivas por la derecha, el AST se construye con un acumulador **heredado** de la expresión/lista previa. En la implementación actual, `ASTTranslator` materializa ese acumulador mediante variables locales y bucles; no es necesario añadir campos especiales a `ParseTreeNode`.

- `COLUMN_TAIL.items_in`: lista de columnas formada hasta ese punto.
- `AND_TAIL.left_in`: subárbol de condiciones acumuladas.
- `OR_TAIL.left_in`: subárbol de grupos AND acumulados.

La cola sintetiza la lista o expresión final. Se trata del **esquema de atributos equivalente** al recorrido realizado por el traductor.

## 3. Producciones y acciones de traducción

Los números corresponden exactamente a `Grammar.cpp`, **incluyendo P28 para `BOOLEAN_LITERAL`**.

| P | Producción | Traducción o acción conceptual |
|---:|---|---|
| 1 | `QUERY -> SELECT_CLAUSE FROM_CLAUSE WHERE_OPT SEMICOLON` | Crear `SelectStmtNode` con proyección, tabla, posición y WHERE. |
| 2 | `SELECT_CLAUSE -> KEYWORD_SELECT PROJECTION` | Sintetizar `projection = PROJECTION.items`. |
| 3 | `PROJECTION -> STAR` | Sintetizar `[WildcardNode(STAR.pos)]`. |
| 4 | `PROJECTION -> COLUMN_LIST` | Devolver `COLUMN_LIST.items`. |
| 5 | `COLUMN_LIST -> IDENTIFIER COLUMN_TAIL` | Iniciar lista con `ColumnNode(IDENTIFIER)` y procesar cola. |
| 6 | `COLUMN_TAIL -> COMMA IDENTIFIER COLUMN_TAIL` | Añadir nueva columna al acumulador. |
| 7 | `COLUMN_TAIL -> ε` | Finalizar y devolver acumulador. |
| 8 | `FROM_CLAUSE -> KEYWORD_FROM IDENTIFIER` | Sintetizar nombre/posición de la tabla. |
| 9 | `WHERE_OPT -> KEYWORD_WHERE EXPRESSION` | Sintetizar `EXPRESSION.expr`. |
| 10 | `WHERE_OPT -> ε` | Sintetizar ausencia de condición (`nullptr`). |
| 11 | `EXPRESSION -> AND_EXPRESSION OR_TAIL` | Iniciar expresión con el primer grupo AND. |
| 12 | `OR_TAIL -> KEYWORD_OR AND_EXPRESSION OR_TAIL` | Combinar acumulador y siguiente grupo AND con `BinaryExprNode(OR)`. |
| 13 | `OR_TAIL -> ε` | Devolver expresión acumulada. |
| 14 | `AND_EXPRESSION -> CONDITION AND_TAIL` | Iniciar acumulador con primera condición. |
| 15 | `AND_TAIL -> KEYWORD_AND CONDITION AND_TAIL` | Combinar acumulador y condición con `BinaryExprNode(AND)`. |
| 16 | `AND_TAIL -> ε` | Devolver expresión acumulada. |
| 17 | `CONDITION -> IDENTIFIER RELATIONAL_OPERATOR VALUE` | Crear `BinaryExprNode(op, IdentifierNode, VALUE.expr)`. |
| 18 | `RELATIONAL_OPERATOR -> OP_EQUAL` | Sintetizar `OP_EQUAL`. |
| 19 | `RELATIONAL_OPERATOR -> OP_NOT_EQUAL` | Sintetizar `OP_NOT_EQUAL`. |
| 20 | `RELATIONAL_OPERATOR -> OP_LESS` | Sintetizar `OP_LESS`. |
| 21 | `RELATIONAL_OPERATOR -> OP_GREATER` | Sintetizar `OP_GREATER`. |
| 22 | `RELATIONAL_OPERATOR -> OP_LESS_EQUAL` | Sintetizar `OP_LESS_EQUAL`. |
| 23 | `RELATIONAL_OPERATOR -> OP_GREATER_EQUAL` | Sintetizar `OP_GREATER_EQUAL`. |
| 24 | `VALUE -> IDENTIFIER` | Crear `IdentifierNode` con tipo `UNKNOWN`. |
| 25 | `VALUE -> INTEGER_LITERAL` | Crear `LiteralNode` con tipo inicial `INT`. |
| 26 | `VALUE -> DECIMAL_LITERAL` | Crear `LiteralNode` con tipo inicial `FLOAT`. |
| 27 | `VALUE -> STRING_LITERAL` | Crear `LiteralNode` con tipo inicial `VARCHAR`. |
| 28 | `VALUE -> BOOLEAN_LITERAL` | Crear `LiteralNode` con tipo inicial `BOOLEAN` (`TRUE`/`FALSE`). |

`ε` es una producción vacía, **no** un token real. `TOKEN_EOF` cierra la entrada y actúa como marcador de fondo de pila; no aparece en el cuerpo de P1.

## 4. Ejemplos de atributos heredados/sintetizados

Para la secuencia de AND:

```text
AND_EXPRESSION -> CONDITION AND_TAIL
AND_TAIL -> KEYWORD_AND CONDITION AND_TAIL | ε

AND_TAIL.left_in = CONDITION.expr

Al leer AND + CONDITION2:
    nuevo = BinaryExprNode(AND, left_in, CONDITION2.expr)
    AND_TAIL_siguiente.left_in = nuevo

En ε:
    AND_TAIL.expr_out = left_in
```

Para OR se aplica exactamente el mismo patrón, pero cada elemento es un grupo `AND_EXPRESSION`. Por tanto `A OR B AND C` se convierte en `OR(A, AND(B,C))`, que conserva la precedencia `AND > OR`. La acumulación izquierda produce `(A AND B) AND C` para cadenas de AND consecutivos.

## 5. Implementación sobre la pila predictiva

El parser mantiene dos pilas sincronizadas:

- **Pila sintáctica:** símbolos terminales y no terminales pendientes.
- **Pila de nodos:** punteros no propietarios a nodos de la derivación temporal; el árbol posee los nodos mediante `std::unique_ptr`.

Cuando una celda `M[A,a]` devuelve una producción, el parser:

1. Registra el ID de producción en el nodo actual.
2. Crea los hijos del lado derecho en **orden gramatical**.
3. Apila esos hijos en **orden inverso**, junto con los símbolos correspondientes.
4. Al hacer `MATCH`, copia el token completo al nodo terminal.

El parser **no intenta construir AST** si existe un `TOKEN_ERROR`, una celda vacía o un `MATCH` incorrecto. Tras el `MATCH` final de `TOKEN_EOF` y el consumo completo de la entrada, `ASTTranslator` evalúa la derivación y devuelve `ParseResult.ast`.

## 6. Posiciones, tipos y comprobaciones posteriores

Las posiciones provienen de los tokens reconocidos (`token.pos`). Los identificadores se crean con `DataType::UNKNOWN`; los literales se tipan a partir de su categoría léxica. El AST puede existir sintácticamente aunque una tabla o columna sea desconocida.

**La traducción sintáctica no equivale a la validación semántica.** `SemanticAnalyzer` utiliza `CatalogManager` para resolver identificadores, comprobar operaciones y decorar expresiones como `BOOLEAN`; cuando procede, inserta `CastExprNode(INT -> FLOAT)` y expande `SELECT *`.

## 7. Criterios de validación

- Las pruebas del lexer, FIRST/FOLLOW y tabla LL(1) siguen pasando tras añadir P28.
- Una consulta sintácticamente válida produce `ParseResult.accepted == true` y `ast != nullptr`.
- Un error léxico o sintáctico devuelve `accepted == false` y `ast == nullptr`.
- El árbol preserva la tabla, columnas, operadores, precedencia y posiciones.
- No hay segunda interpretación sintáctica independiente durante el flujo de producción.
