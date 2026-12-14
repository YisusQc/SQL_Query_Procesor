# 11. Traducción dirigida por la sintaxis (SDT) de las 47 producciones

## Distinción esencial

El parser **reconoce** mediante LL(1) no recursivo y construye un árbol de derivación temporal; `ASTTranslator` **sintetiza** el AST desde los IDs de producción registrados. La traducción es diferida respecto de la acción `MATCH`: no existe un segundo parser en el recorrido del servidor. `SemanticAnalyzer` es una etapa distinta que revisa el AST frente al catálogo y lo decora con tipos.

## Atributos conceptuales

| Producción / grupo | Atributo sintetizado | Atributo heredado conceptual |
|---|---|---|
| QUERY | AST de SELECT | — |
| PROJECTION, COLUMN_LIST, COLUMN_TAIL | Lista de `ColumnNode` o `WildcardNode` | Lista acumulada |
| FROM_CLAUSE | Nombre y posición de tabla | — |
| WHERE_OPT | Subárbol de expresión o `nullptr` | — |
| EXPRESSION, OR_TAIL | Árbol OR | Subárbol izquierdo acumulado |
| AND_EXPRESSION, AND_TAIL | Árbol AND | Subárbol izquierdo acumulado |
| CONDITION | Comparación `BinaryExprNode` | — |
| RELATIONAL_OPERATOR | `TokenType` | — |
| VALUE | `IdentifierNode` / `LiteralNode` | — |

Los atributos heredados en colas se implementan como variables locales de acumulación en los bucles de `ASTTranslator`, no como campos especiales de `ParseTreeNode`.

## Acciones asociadas a producciones reales

| P | RHS resumido | Traducción |
|---:|---|---|
| 1 | QUERY: SELECT_CLAUSE FROM_CLAUSE WHERE_OPT `;` | `SelectStmtNode` (tabla/proyección/WHERE) |
| 2 | SELECT_CLAUSE: SELECT PROJECTION | Seleccionar proyección |
| 3 | PROJECTION: STAR | `WildcardNode` |
| 4 | PROJECTION: COLUMN_LIST | Heredar lista |
| 5 | COLUMN_LIST: IDENTIFIER COLUMN_TAIL | Crear primera `ColumnNode` |
| 6 | COLUMN_TAIL: COMMA IDENTIFIER COLUMN_TAIL | Agregar siguiente columna |
| 7 | COLUMN_TAIL: ε | Finalizar lista |
| 8 | FROM_CLAUSE: FROM IDENTIFIER | Nombre y posición de tabla |
| 9 | WHERE_OPT: WHERE EXPRESSION | Adjuntar condición |
| 10 | WHERE_OPT: ε | `whereCondition=nullptr` |
| 11 | EXPRESSION: AND_EXPRESSION OR_TAIL | Iniciar acumulador OR |
| 12 | OR_TAIL: OR AND_EXPRESSION OR_TAIL | Envolver acumulador en OR |
| 13 | OR_TAIL: ε | Terminar OR |
| 14 | AND_EXPRESSION: CONDITION AND_TAIL | Iniciar acumulador AND |
| 15 | AND_TAIL: AND CONDITION AND_TAIL | Envolver acumulador en AND |
| 16 | AND_TAIL: ε | Terminar AND |
| 17 | CONDITION: IDENTIFIER OP VALUE | `BinaryExprNode` (comparación) |
| 18–23 | RELATIONAL_OPERATOR: =, <>, <, >, <=, >= | Obtener operador `TokenType` |
| 24 | VALUE: IDENTIFIER | `IdentifierNode`, tipo UNKNOWN |
| 25 | VALUE: INTEGER_LITERAL | `LiteralNode`, INT |
| 26 | VALUE: DECIMAL_LITERAL | `LiteralNode`, FLOAT |
| 27 | VALUE: STRING_LITERAL | `LiteralNode`, VARCHAR |
| 28 | VALUE: BOOLEAN_LITERAL | `LiteralNode`, BOOLEAN |
| 29–38 | INSERT, columnas y literales | `InsertStmtNode`, tabla, columnas y tokens con posición |
| 39–47 | CREATE, USE y definiciones | `DDLStmtNode` con nombres y columnas |

## Traducción de AND/OR

Ejemplo conceptual:

```text
AND_EXPRESSION -> CONDITION AND_TAIL
acumulado = CONDITION.expr
while AND_TAIL aplica P15:
    acumulado = BinaryExprNode(AND, acumulado, condicion_siguiente)
retornar acumulado cuando P16 (ε)
```

Para OR se repite la estructura, pero cada operando es un grupo `AND_EXPRESSION`. Por tanto, `a=1 OR b=2 AND c=3` se convierte en `OR(EQ(a,1), AND(EQ(b,2), EQ(c,3)))`.

## Qué hace la pila doble

`Parser.cpp` mantiene `std::vector<Symbol> stack` y `std::vector<ParseTreeNode*> nodeStack` alineados. En una expansión `M[A,a]`, registra el ID de producción y crea los hijos del nodo en orden gramatical, pero empuja los símbolos en **orden inverso** para que el primer símbolo sea el tope. En el `MATCH`, copia el token al nodo terminal. Al aceptar EOF, llama a `ASTTranslator::build`.

El árbol de derivación contiene `std::unique_ptr` a hijos y `std::optional<Token>` en terminales. Se destruye automáticamente después de generar el AST.

## Fuente

`src/parser/Grammar.cpp`, `src/parser/Parser.cpp`, `src/parser/ParseTree.h`, `src/ast/ASTTranslator.cpp`.

