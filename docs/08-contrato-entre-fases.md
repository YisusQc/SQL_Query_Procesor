# 08. Contrato entre fases (versión actualizada, Lab 6)

## 1. Principio

Cada etapa recibe estructuras de datos y devuelve un resultado **sin depender de mensajes impresos por consola**. La CLI es un adaptador que muestra los resultados; las futuras interfaces de red deberán invocar la lógica como biblioteca.

## 2. Contratos implementados

| Etapa | Entrada | Salida |
|---|---|---|
| Lexer | `std::string` (consulta SQL) | `std::vector<Token>` terminado en `TOKEN_EOF`; puede contener `TOKEN_ERROR`. |
| Parser LL(1) | `const std::vector<Token>&`, `Grammar`, `ParsingTable` | `ParseResult`: aceptación, diagnóstico y `std::unique_ptr<SelectStmtNode> ast` si es válida. |
| Catálogo | `catalog/schema.json` | `CatalogManager` con tablas y columnas. |
| Analizador semántico | `SelectStmtNode&`, `const CatalogManager&` | `SemanticResult`: validez, errores; AST decorado *in situ* cuando procede. |
| Impresor | `const SelectStmtNode&`, `std::ostream&` | Representación textual para depuración / demostración. |

El parser produce el AST a partir de una derivación LL(1) registrada durante el reconocimiento; `ASTTranslator` sintetiza sus nodos después de la aceptación.

## 3. Reglas de paso entre etapas

1. Si hay `TOKEN_ERROR`, no se realiza parsing sintáctico.
2. Si la sintaxis es inválida o `ParseResult.ast == nullptr`, no se realiza análisis semántico.
3. Si el análisis semántico falla, no se ejecuta ni se planifica la consulta.
4. Solo el AST validado y decorado puede entregarse a una futura fase de planificación.

`std::unique_ptr` implica propiedad exclusiva del AST. Si un futuro planificador necesita poseerlo, debe recibirlo por movimiento o trabajar con referencias cuya vida útil esté garantizada.

## 4. Tipos y metadatos

La etapa semántica utiliza `DataType` (`INT`, `FLOAT`, `VARCHAR`, `BOOLEAN`, `UNKNOWN`), resuelve identificadores respecto a la tabla de `FROM` y puede incorporar casts `INT -> FLOAT`. La expansión de `SELECT *` reemplaza el comodín con columnas ordenadas por ordinal del catálogo.

## 5. Contrato futuro para la ejecución

Este módulo **valida** una consulta, pero **no ejecuta SELECT ni devuelve filas**. En una fase posterior:

```text
AST validado -> Planner -> ExecutionPlan -> Executor -> QueryResult
                                      |             |
                                 Catalogo       Storage/Indices/Buffer
```

Para un servidor, la recomendación es encapsular este flujo en una API de biblioteca reutilizable (`QueryService` o `SQLProcessor`), separada del `main.cpp`. No transmitir punteros C++ del AST a través de la red. Serializar respuestas y errores como datos estructurados; ver `13-almacenamiento-e-indices.md`.

## 6. Diagnósticos

Los errores se categorizan por etapa (léxica, sintáctica, semántica) y conservan, cuando proceda, `line`, `column`, `lexeme`, `error_code`, `message` y conjunto de `expected_tokens`. El registro de la traza y la impresión del AST son opciones de visualización, no componentes del protocolo.
