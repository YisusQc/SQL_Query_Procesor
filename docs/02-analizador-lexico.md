# 02. Analizador léxico

## Propósito

`src/lexer/Lexer.cpp` transforma el SQL original (`std::string`) en un `std::vector<Token>`; **no valida orden gramatical ni existencia de nombres**. Emite un token final `TOKEN_EOF`.

```cpp
struct Position { int line; int column; };
struct Token { TokenType type; std::string lexeme; Position pos; };
```

`line` y `column` empiezan en 1. `advance()` actualiza ambas; `skipWhitespace()` consume espacios y saltos de línea; `peek()` consulta sin consumir. `getNextToken()` reconoce la siguiente unidad y `tokenize()` repite hasta EOF.

## Tabla de categorías léxicas

| Categoría (`TokenType`) | Ejemplos de lexema |
|---|---|
| `KEYWORD_SELECT`, `KEYWORD_FROM`, `KEYWORD_WHERE`, `KEYWORD_AND`, `KEYWORD_OR` | SELECT, from, Where, AND, or |
| `IDENTIFIER` | estudiantes, edad, nombre_estudiante |
| `INTEGER_LITERAL` | 18, 100 |
| `DECIMAL_LITERAL` | 14.5, 0.25 |
| `STRING_LITERAL` | 'Ana' |
| `BOOLEAN_LITERAL` | TRUE, false |
| `OP_EQUAL`, `OP_NOT_EQUAL` | =, <> o != |
| `OP_LESS`, `OP_GREATER`, `OP_LESS_EQUAL`, `OP_GREATER_EQUAL` | <, >, <=, >= |
| `COMMA`, `SEMICOLON`, `STAR` | , ; * |
| `TOKEN_EOF`, `TOKEN_ERROR` | fin de entrada; secuencia inválida |

`Keywords.h` utiliza `std::unordered_map<std::string, TokenType>` y normaliza a mayúsculas con `std::transform` para identificar palabras reservadas de forma insensible a mayúsculas/minúsculas. `TRUE` y `FALSE` son literales booleanos, no identificadores. **Esta tabla de palabras reservadas no es el catálogo de metadatos** usado por la semántica.

## Máxima coincidencia y números

Ante `>=`, el lexer inspecciona el siguiente carácter y emite **un** `OP_GREATER_EQUAL`, no dos tokens. Análogamente agrupa `18` como entero en lugar de dos caracteres; los decimales requieren dígitos después del punto. Identificadores admiten letras y `_` inicial, seguidos de caracteres alfanuméricos o `_`.

## Ejemplo de ubicación

SQL: `SELECT edad FROM estudiantes WHERE edad >= 18;`

| Lexema | Tipo | Posición |
|---|---|---|
| SELECT | KEYWORD_SELECT | 1:1 |
| edad | IDENTIFIER | 1:8 |
| >= | OP_GREATER_EQUAL | 1:41 |
| 18 | INTEGER_LITERAL | 1:44 |

La línea/columna representan la posición inicial, antes de consumir el token. Si el lexer encuentra `#`, crea `TOKEN_ERROR` con `lexeme="#"` y su posición. `Parser::checkLexicalErrors()` detecta ese token y **bloquea el análisis sintáctico**. `QueryService` devuelve entonces `ERROR\n` con el diagnóstico léxico.

## Limitaciones implementadas

- Una cadena se delimita con comillas simples; no se implementan escapes SQL para comillas incrustadas.
- No reconoce comentarios SQL, literales negativos con signo, números con exponente, identificadores entrecomillados ni múltiples sentencias por petición.
- La posición de columna se calcula por carácter/byte del `std::string` procesado, no mediante una capa Unicode dedicada.

### Archivo de referencia

`src/common/Token.h`, `src/lexer/Keywords.h`, `src/lexer/Lexer.h`, `src/lexer/Lexer.cpp`.

