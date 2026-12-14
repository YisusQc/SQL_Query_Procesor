# 04. FIRST, FOLLOW y prueba de condición LL(1)

`FirstFollow` (`src/parser/FirstFollow.cpp`) calcula conjuntos a partir de las **47 producciones** mediante iteraciones hasta punto fijo. Usa `std::map<NonTerminal,std::set<TokenType>>` y un `std::set<NonTerminal>` para la nulabilidad: ε no es un token.

## FIRST

FIRST(A) reúne los terminales que pueden iniciar alguna derivación de A. Si A genera cadena vacía, se marca nullable.

| No terminal | FIRST |
|---|---|
| QUERY | SELECT, INSERT, CREATE, USE |
| SELECT_CLAUSE | SELECT |
| PROJECTION | STAR, IDENTIFIER |
| COLUMN_LIST | IDENTIFIER |
| COLUMN_TAIL | COMMA, ε |
| FROM_CLAUSE | FROM |
| WHERE_OPT | WHERE, ε |
| EXPRESSION | IDENTIFIER |
| OR_TAIL | OR, ε |
| AND_EXPRESSION | IDENTIFIER |
| AND_TAIL | AND, ε |
| CONDITION | IDENTIFIER |
| RELATIONAL_OPERATOR | =, <>, <, >, <=, >= |
| VALUE | IDENTIFIER, INTEGER_LITERAL, DECIMAL_LITERAL, STRING_LITERAL, **BOOLEAN_LITERAL** |
| INSERT_COLUMNS | LPAREN, ε |
| INSERT_VALUES | INTEGER_LITERAL, DECIMAL_LITERAL, STRING_LITERAL, BOOLEAN_LITERAL |
| INSERT_VALUE_TAIL | COMMA, ε |
| INSERT_LITERAL | INTEGER_LITERAL, DECIMAL_LITERAL, STRING_LITERAL, BOOLEAN_LITERAL |
| CREATE_BODY | DATABASE, TABLE |
| COLUMN_DEF | IDENTIFIER |
| COLUMN_DEF_TAIL | COMMA, ε |
| PRIMARY_OPT | PRIMARY, ε |

En la tabla se abrevia KEYWORD_SELECT como SELECT, etc.; los códigos exactos están en `Token.h`.

## FOLLOW

FOLLOW(A) reúne los terminales que pueden aparecer después de A. Se inicializa `FOLLOW(QUERY)={TOKEN_EOF}`.

| No terminal | FOLLOW |
|---|---|
| QUERY | TOKEN_EOF |
| SELECT_CLAUSE | KEYWORD_FROM |
| PROJECTION | KEYWORD_FROM |
| COLUMN_LIST | KEYWORD_FROM, RPAREN |
| COLUMN_TAIL | KEYWORD_FROM, RPAREN |
| FROM_CLAUSE | KEYWORD_WHERE, SEMICOLON |
| WHERE_OPT | SEMICOLON |
| EXPRESSION | SEMICOLON |
| OR_TAIL | SEMICOLON |
| AND_EXPRESSION | KEYWORD_OR, SEMICOLON |
| AND_TAIL | KEYWORD_OR, SEMICOLON |
| CONDITION | KEYWORD_AND, KEYWORD_OR, SEMICOLON |
| RELATIONAL_OPERATOR | IDENTIFIER, INTEGER_LITERAL, DECIMAL_LITERAL, STRING_LITERAL, BOOLEAN_LITERAL |
| VALUE | KEYWORD_AND, KEYWORD_OR, SEMICOLON |
| INSERT_COLUMNS | VALUES |
| INSERT_VALUES | RPAREN |
| INSERT_VALUE_TAIL | RPAREN |
| INSERT_LITERAL | COMMA, RPAREN |
| CREATE_BODY | SEMICOLON |
| COLUMN_DEF | COMMA, RPAREN |
| COLUMN_DEF_TAIL | RPAREN |
| PRIMARY_OPT | COMMA, RPAREN |

## Algoritmo de punto fijo

1. Inicializar FIRST/FOLLOW vacíos; colocar EOF en FOLLOW del símbolo inicial.
2. Para cada producción `A -> α`, añadir `FIRST(α)` a FIRST(A); si α puede desaparecer, marcar A nullable.
3. Repetir hasta que no haya cambios.
4. Para cada no terminal B en `A -> α B β`, añadir `FIRST(β) - {ε}` a FOLLOW(B); si β es nullable, añadir FOLLOW(A) a FOLLOW(B).
5. Repetir hasta convergencia.

## Validación LL(1)

Para alternativas de A se comprueba que sus conjuntos **SELECT** no se solapen. `SELECT(A -> α) = FIRST(α)` sin ε; si α es nullable, se añade FOLLOW(A). Por ejemplo:

- `PROJECTION -> STAR`: SELECT `{STAR}`; `PROJECTION -> COLUMN_LIST`: `{IDENTIFIER}`.
- `WHERE_OPT -> KEYWORD_WHERE EXPRESSION`: `{KEYWORD_WHERE}`; `WHERE_OPT -> ε`: `{SEMICOLON}`.
- `AND_TAIL -> KEYWORD_AND ...`: `{KEYWORD_AND}`; `AND_TAIL -> ε`: `{KEYWORD_OR,SEMICOLON}`.

`findLL1Conflicts()` devuelve el no terminal, lookahead y los ID de las dos producciones si existen conflictos. En el proyecto esta verificación se ejecuta cuando se crea `QueryService`, al crear el gestor o el servicio de consulta, no en cada consulta SQL.

