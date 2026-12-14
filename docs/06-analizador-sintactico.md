# 06. Parser predictivo LL(1) no recursivo

## Contrato

Recibe `const std::vector<Token>&`, `const ParsingTable&`, `const Grammar&` y retorna `ParseResult`:

```cpp
struct ParseResult {
    bool accepted = false;
    bool lexicalError = false;
    Token found{};
    std::vector<TokenType> expected;
    std::string message;
    std::unique_ptr<SelectStmtNode> ast;
};
```

La llamada del servidor es `parser.parse(false, false)`: no imprime traza ni diagnósticos; devuelve datos para que `QueryService` construya la respuesta TCP. La consola de laboratorio puede habilitar mensajes.

## Reconocimiento LL(1)

1. Inspeccionar previamente todos los tokens por `TOKEN_ERROR`.
2. Comprobar que la tabla no tenga conflictos y que el vector acabe en `TOKEN_EOF`.
3. Inicializar `stack` con EOF al fondo y QUERY arriba, y `nodeStack` paralela con punteros a `ParseTreeNode`.
4. Iterar sin llamadas recursivas del parser: si el tope es terminal, hacer `MATCH`; si es no terminal, buscar `M[A,lookahead]` y expandir el lado derecho **en orden inverso**.
5. En una expansión, registrar `productionId` y crear hijos del árbol de derivación en orden original. En `MATCH`, copiar `Token` al terminal de la derivación.
6. Al consumir el EOF y vaciar la pila, llamar `ASTTranslator::build(parseTree)`; retornar `accepted=true` y AST no nulo.

## Diagnóstico

- **Léxico:** `TOKEN_ERROR` encontrado: se devuelve `lexicalError=true`, `found.lexeme`, `found.pos`. No se inicia la pila predictiva.
- **Sintáctico, terminal incorrecto:** devolver `found` y el terminal requerido.
- **Sintáctico, celda vacía:** devolver `found` y el conjunto de terminales de la fila de `ParsingTable`.
- **AST:** solo se construye si la sintaxis tuvo éxito. Ante fallo, `ast == nullptr`; se detiene la cadena de fases.

Ejemplo: `SELECT FROM estudiantes;` -> `KEYWORD_FROM` encontrado en `1:8`, se esperaba `STAR` o `IDENTIFIER`. `SELECT nombre FROM;` -> `SEMICOLON` encontrado donde se esperaba `IDENTIFIER`.

## Trazas

La opción `showTrace` de `parse(true, true)` imprime paso, pila, entrada restante y acción (producción aplicada o coincidencia). La opción `showDiagnostics` controla la impresión de mensajes. En el servicio TCP ambas se desactivan para no mezclar salidas de clientes.

## Complejidad

Con gramática fija y un único token de anticipación, el reconocimiento LL(1) consume una entrada de longitud n en orden lineal respecto de sus tokens. El árbol de derivación ocupa memoria proporcional a la cantidad de símbolos y producciones aplicadas; el AST usa `unique_ptr` para propiedad exclusiva. La implementación hace representaciones de pila/entrada únicamente cuando se solicita traza; ese coste de depuración no es parte del camino del servidor.

## AST y SDT

El parser es **no recursivo**; `ASTTranslator` recorre *después* el árbol de derivación. No utiliza el antiguo `ASTBuilder` en la ruta de producción; ver [11. SDT](11-traduccion-dirigida-por-la-sintaxis.md).


`ParseResult` también puede contener `insertAst` tras aplicar P29; el árbol se traduce mediante `ASTTranslator::buildInsert`, después de la validación LL(1), sin un parser alternativo. El AST SELECT anterior permanece disponible en `ast`.

Para CREATE y USE, `ParseResult::ddlAst` se construye desde P39–P47. El mismo parser LL(1) procesa todas las sentencias.
