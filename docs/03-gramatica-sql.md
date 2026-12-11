# 03. Gramática libre de contexto del subconjunto SQL

## Alcance y notación

La gramática se declara en `src/parser/Grammar.cpp` como `std::vector<Production>`, con `Production {int id; NonTerminal lhs; std::vector<Symbol> rhs;}`. `Symbol` distingue terminal (`TokenType`) y no terminal (`NonTerminal`). Hay **14 no terminales y 28 producciones**; un `rhs` vacío representa ε.

## BNF idéntica al código

```bnf
(1)  QUERY -> SELECT_CLAUSE FROM_CLAUSE WHERE_OPT SEMICOLON
(2)  SELECT_CLAUSE -> KEYWORD_SELECT PROJECTION
(3)  PROJECTION -> STAR
(4)  PROJECTION -> COLUMN_LIST
(5)  COLUMN_LIST -> IDENTIFIER COLUMN_TAIL
(6)  COLUMN_TAIL -> COMMA IDENTIFIER COLUMN_TAIL
(7)  COLUMN_TAIL -> ε
(8)  FROM_CLAUSE -> KEYWORD_FROM IDENTIFIER
(9)  WHERE_OPT -> KEYWORD_WHERE EXPRESSION
(10) WHERE_OPT -> ε
(11) EXPRESSION -> AND_EXPRESSION OR_TAIL
(12) OR_TAIL -> KEYWORD_OR AND_EXPRESSION OR_TAIL
(13) OR_TAIL -> ε
(14) AND_EXPRESSION -> CONDITION AND_TAIL
(15) AND_TAIL -> KEYWORD_AND CONDITION AND_TAIL
(16) AND_TAIL -> ε
(17) CONDITION -> IDENTIFIER RELATIONAL_OPERATOR VALUE
(18) RELATIONAL_OPERATOR -> OP_EQUAL
(19) RELATIONAL_OPERATOR -> OP_NOT_EQUAL
(20) RELATIONAL_OPERATOR -> OP_LESS
(21) RELATIONAL_OPERATOR -> OP_GREATER
(22) RELATIONAL_OPERATOR -> OP_LESS_EQUAL
(23) RELATIONAL_OPERATOR -> OP_GREATER_EQUAL
(24) VALUE -> IDENTIFIER
(25) VALUE -> INTEGER_LITERAL
(26) VALUE -> DECIMAL_LITERAL
(27) VALUE -> STRING_LITERAL
(28) VALUE -> BOOLEAN_LITERAL
```

`TOKEN_EOF` **no** aparece en P1: el parser lo pone en el fondo de la pila y el lexer al final del vector.

## Por qué es LL(1)

- Las repeticiones utilizan recursión por la **derecha** (`AND_TAIL`, `OR_TAIL`, `COLUMN_TAIL`), no recursión izquierda.
- Las alternativas se eligen mediante un token de anticipación: `PROJECTION` empieza por `STAR` o `IDENTIFIER`.
- Las producciones ε se eligen con FOLLOW, por ejemplo `WHERE_OPT -> ε` ante `SEMICOLON`.
- Los conjuntos de selección de producciones de un mismo no terminal no se intersectan; ver [FIRST/FOLLOW](04-first-follow.md) y [tabla](05-tabla-predictiva.md).

## Precedencia y sentido de las expresiones

`EXPRESSION` concatena grupos `AND_EXPRESSION` mediante `OR`. `AND_EXPRESSION` concatena comparaciones mediante `AND`; por ello `a=1 OR b=2 AND c=3` corresponde a `OR(EQ(a,1), AND(EQ(b,2), EQ(c,3)))`. El AST combina cadenas de AND/OR de izquierda a derecha.

**Nota de precisión:** la producción 17 exige que el operando izquierdo de una comparación sea `IDENTIFIER`. El lado derecho puede ser **otro identificador** o un literal. Por tanto, `edad > promedio` es sintácticamente admisible; `18 < edad` no lo es. El analizador semántico decide después si los tipos son compatibles.

## Construcciones no soportadas

Sin `JOIN`, varias tablas en FROM, `ORDER BY`, `GROUP BY`, `INSERT`, `UPDATE`, `DELETE`, alias, paréntesis, `NULL`, expresiones aritméticas ni subconsultas. El `SELECT *` no se combina con una lista explícita porque la propia gramática lo excluye.

