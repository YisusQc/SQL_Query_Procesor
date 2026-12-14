# 05. Tabla predictiva LL(1)

`ParsingTable` construye `M[A,a]` como `std::map<NonTerminal,std::map<TokenType,int>>` (`int` = ID de producción). El mapa es disperso: una celda ausente implica error sintáctico. El código la calcula desde `Grammar` y `FirstFollow`, no mediante una matriz codificada a mano.

## Construcción

Para `A -> α`:

1. Registrar la producción en `M[A,a]` para cada `a ∈ FIRST(α)` que sea terminal.
2. Si α es nullable, registrarla en `M[A,b]` para todo `b ∈ FOLLOW(A)`.
3. Si una celda ya tiene **otra** producción, marcar la tabla inválida e informar el conflicto.

## Extracto verificable (los demás operadores son análogos)

| Fila A | Lookahead a | M[A,a] | Interpretación |
|---|---|---|---|
| QUERY | KEYWORD_SELECT | P1 | Inicio de consulta |
| QUERY | KEYWORD_INSERT | P29 | Inicio de inserción |
| QUERY | KEYWORD_CREATE / KEYWORD_USE | P39 / P40 | DDL o cambio de base |
| CREATE_BODY | KEYWORD_DATABASE / KEYWORD_TABLE | P41 / P42 | Crear base o tabla |
| COLUMN_DEF | IDENTIFIER | P43 | Nombre, tipo y PK opcional |
| COLUMN_DEF_TAIL | COMMA / RPAREN | P44 / P45 | Siguiente columna o ε |
| PRIMARY_OPT | KEYWORD_PRIMARY / COMMA / RPAREN | P46 / P47 / P47 | PK o ε |
| INSERT_COLUMNS | LPAREN / VALUES | P30 / P31 | Lista o ε |
| INSERT_VALUES | literales | P32 | Primer valor |
| INSERT_VALUE_TAIL | COMMA / RPAREN | P33 / P34 | Continuar o ε |
| INSERT_LITERAL | INTEGER / DECIMAL / STRING / BOOLEAN | P35 / P36 / P37 / P38 | Valor literal |
| COLUMN_TAIL | RPAREN | P7 | Terminar columnas de INSERT |
| PROJECTION | STAR | P3 | Seleccionar todas las columnas |
| PROJECTION | IDENTIFIER | P4 | Lista explícita |
| COLUMN_TAIL | COMMA | P6 | Continuar columnas |
| COLUMN_TAIL | KEYWORD_FROM | P7 | Terminar lista (ε) |
| WHERE_OPT | KEYWORD_WHERE | P9 | Entrar al WHERE |
| WHERE_OPT | SEMICOLON | P10 | Omitir WHERE (ε) |
| OR_TAIL | KEYWORD_OR | P12 | Continuar OR |
| OR_TAIL | SEMICOLON | P13 | Terminar OR (ε) |
| AND_TAIL | KEYWORD_AND | P15 | Continuar AND |
| AND_TAIL | KEYWORD_OR / SEMICOLON | P16 | Terminar AND (ε) |
| RELATIONAL_OPERATOR | OP_GREATER_EQUAL | P23 | Comparación >= |
| VALUE | BOOLEAN_LITERAL | P28 | TRUE o FALSE |

## Papel en los errores

Si se espera `PROJECTION` y llega `KEYWORD_FROM`, `getProduction(PROJECTION, KEYWORD_FROM)` devuelve `nullptr`. El parser llama a `getExpectedTokens(PROJECTION)`, que recoge las claves de esa fila: `{STAR, IDENTIFIER}`. Esto da un diagnóstico preciso **sin codificar un mensaje especial para SELECT**.

Si el tope es terminal y no coincide con el lookahead, el esperado es ese **único** terminal. Ambos casos conservan `Token.pos` para línea y columna.

## API

`getProduction(nt, lookahead)`, `hasEntry(...)`, `getExpectedTokens(nt)`, `isValid()`, `printTable()` y `getTerminals()`. No confundir una tabla LL(1) con el catálogo de tablas/columnas ni con los datos SQL.

