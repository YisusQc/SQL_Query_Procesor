# 07. Pruebas del analizador e integración

## Arquitectura de pruebas

El `CMakeLists.txt` registra las suites con `add_sql_test(target, TestName)` y `include(CTest)`. Cada ejecutable enlaza la biblioteca `sql_core`. Ejecución:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
ctest --test-dir build -V                 # detalles
```

## Catorce suites registradas en la versión actual

| CTest | Qué cubre |
|---|---|
| `LexerTests` | Keywords, identificadores, literales, errores, posiciones |
| `GrammarTests` | 47 producciones, FIRST, FOLLOW, ausencia de conflictos, tabla LL(1) |
| `ParserTests` | Consultas válidas e inválidas, reconocimiento no recursivo |
| `CatalogTests` | JSON, tablas, columnas, tipos y ordinales |
| `ASTTests` | Estructura, operadores y construcción histórica aislada |
| `ParserASTTests` | Parser LL(1) -> árbol de derivación -> AST |
| `SemanticTests` | Tablas/columnas, `*`, duplicados, BOOLEAN, casts y errores |
| `BTreeTests` | Inserción, splits, rangos, carga masiva |
| `StorageTests` | Serialización y archivos por páginas |
| `IntegrationTests` | Servicio extremo a extremo y 8 hilos × 100 consultas |
| `ExecutorTests` | Resultados de SELECT/WHERE y equivalencia con referencia independiente |
| `NetworkTests` | Tramas, errores recuperables, respuestas grandes, 8 clientes, desconexiones |
| `InsertTests` | INSERT, persistencia, split B+, concurrencia TCP y duplicados |
| `DDLTests` | CREATE DATABASE, USE, CREATE TABLE, persistencia y concurrencia |

**Alcance de este documento:** las siete primeras suites son principalmente responsabilidad del analizador; las últimas siete comprueban los límites con otros módulos. La lista refleja *pruebas registradas*, no una afirmación de haberlas ejecutado en este paquete documental.

## Casos demostrables y etapa responsable

| SQL | Resultado esperado | Etapa |
|---|---|---|
| `SELECT # FROM estudiantes;` | Token inválido `#` con posición | Lexer |
| `SELECT FROM estudiantes;` | Espera `STAR` o `IDENTIFIER` | Parser |
| `SELECT telefono FROM estudiantes;` | Columna inexistente | Semántico |
| `SELECT nombre FROM profesores;` | Tabla inexistente | Semántico |
| `SELECT edad FROM estudiantes WHERE edad='veinte';` | `INT` vs `VARCHAR` | Semántico |
| `SELECT promedio FROM estudiantes WHERE promedio >= 14;` | Inserta `CastExprNode(INT -> FLOAT)` | Semántico |
| `SELECT * FROM estudiantes;` | Expande columnas y consulta datos | Semántico + ejecutor |
| `SELECT id FROM estudiantes WHERE id=77;` | Puede utilizar índice PK INT | Ejecutor |

Una consulta con **cero filas** no es un error: `QueryService` responde `OK` con tabla vacía y contador cero. Un error de análisis devuelve `ERROR` pero no cierra la sesión TCP.

## Distinción entre resultados

- `Parser::parse(false,false)` evita impresiones, retorna `ParseResult`.
- `SemanticAnalyzer::analyze()` devuelve `SemanticResult` y tipa el AST in situ.
- `QueryService::run()` devuelve `std::string` comenzando con `OK\n` o `ERROR\n`.

## Regresión recomendada antes de subir cambios

```bash
./build.sh
ctest --test-dir build --output-on-failure
./bin/gen_data data
./bin/db_server 5432 catalog/schema.json data
# En otra terminal:
./bin/db_client 127.0.0.1 5432
```

`./build/sql_processor query.sql` es una **CLI de análisis**: valida e imprime AST, no lee tuplas. Para una respuesta con filas hay que usar servidor/cliente (o `QueryService`).

