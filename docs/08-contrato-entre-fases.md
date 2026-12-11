# 08. Contratos entre fases: versión integrada con ejecución y red

## Principio

Dentro del proceso se transmiten **estructuras C++**, no texto formateado. El texto aparece únicamente en el límite de `QueryService`, donde se devuelve al cliente TCP el estado más una tabla o un diagnóstico.

| Origen | Destino | Contrato real |
|---|---|---|
| Cliente TCP → TCPServer | `proto::recvFrame()` | Trama `[uint32_t longitud big-endian][bytes SQL]` |
| TCPServer → QueryService | Callback `std::function<std::string(const std::string&)>` | SQL en `const std::string&` |
| QueryService → Lexer | `Lexer(sql).tokenize()` | `std::vector<Token>` |
| Lexer → Parser | `Parser(tokens, table, grammar)` | `const std::vector<Token>&` |
| Parser → ASTTranslator | `ParseTreeNode` | Derivación temporal con producción y token |
| Parser → servicio | `ParseResult` | `bool accepted`, `bool lexicalError`, `Token found`, esperados, `unique_ptr<SelectStmtNode> ast` |
| Servicio → SemanticAnalyzer | `analyze(*parsed.ast)` | `SelectStmtNode&` + `CatalogManager` |
| Semántico → servicio | `SemanticResult` | `valid` + `std::vector<SemanticError>`; AST decorado *in situ* |
| Servicio → QueryExecutor | `execute(*parsed.ast)` | `const SelectStmtNode&` ya validado |
| Ejecutor → servicio | `QueryResult` | `header`, `rows`, `ms`, `access`, `pagesRead`, `indexNodes` |
| Servicio → TCPServer → cliente | `std::string` | `OK\n<tabla y métricas>` o `ERROR\n<detalle>` |

## Tipos internos y propiedad

- `TokenType`, `NonTerminal`, `DataType` y `SemanticErrorCode`: enumeraciones fuertemente tipadas (`enum class`).
- `Token`: `TokenType`, `std::string lexeme`, `Position{int line,int column}`.
- `Production`: `int id`, `NonTerminal lhs`, `std::vector<Symbol> rhs`.
- `ParseTreeNode`: `std::optional<Token>` para terminales, `std::unique_ptr` para hijos.
- `ParseResult.ast`: `std::unique_ptr<SelectStmtNode>`; propiedad exclusiva del AST durante el análisis y la ejecución. **No se envía el AST por TCP**.
- `DataType`: `INT`, `FLOAT`, `VARCHAR`, `BOOLEAN`, `UNKNOWN`.
- `tbl::Value`: `std::variant<int32_t, double, std::string, bool>`; `tbl::Tuple = std::vector<tbl::Value>`; `QueryResult.rows = std::vector<tbl::Tuple>`.

## Reglas de paso

1. Si hay `TOKEN_ERROR`, **no se inicia** el reconocimiento sintáctico.
2. Si el parser falla o no hay AST, **no se analiza** semántica.
3. Si el catálogo no resuelve la consulta o la comprobación de tipos falla, **no se ejecuta**.
4. Si es válida, `QueryExecutor` aplica `WHERE` y `SELECT` sobre las filas; `QueryService` formatea el resultado.
5. Los errores del ejecutor o apertura de datos se capturan con `std::exception` en `QueryService` y se convierten en `ERROR\nError de ejecucion: ...`.

## Estado compartido y concurrencia

`QueryService` construye una sola vez `Grammar`, `FirstFollow`, `ParsingTable` y `CatalogManager`; mantiene `IndexManager` compartido. `run(sql) const` crea objetos locales por petición: `Lexer`, `tokens`, `Parser`, `ParseResult`/AST, `SemanticAnalyzer`, `QueryExecutor` y `TableScanner` dentro de éste. La vida de `tokens` cubre todo `Parser::parse`; la del AST cubre toda la semántica y ejecución. Un fallo de una consulta no modifica los resultados de otro cliente.

## Protocolo exacto del repositorio

**No es JSON** y no tiene `request_id`: la primera línea es `OK` o `ERROR`, seguida del cuerpo. La capa TCP lo encapsula con un prefijo de **4 bytes big-endian** para delimitar la trama. El cliente puede enviar más de una consulta en la misma conexión; cada una recibe una respuesta en orden.

Ver [14. Integración](14-integracion-analizador-ejecutor-red.md) para el recorrido real y el tratamiento del catálogo lógico/físico.

