# Procesador de consultas SQL — Lexer, Parser LL(1) y Semántica

Proyecto educativo en **C++17** que implementa tres etapas del procesamiento de sentencias SQL `SELECT`: análisis léxico, análisis sintáctico predictivo **LL(1) no recursivo** y análisis semántico sobre un **catálogo de metadatos**. El resultado de la tercera etapa es un **AST decorado con tipos** y validado frente al esquema de prueba.

> **Alcance actual:** se comprueba la validez de la consulta, pero **todavía no se leen registros, se ejecutan consultas ni se devuelven filas**. La generación de planes de ejecución, el almacenamiento y el servidor multiusuario pertenecen a etapas posteriores.

## Características

- **Lexer (Lab 4):** reconoce tokens y sus posiciones (línea/columna); palabras reservadas sin distinción entre mayúsculas y minúsculas; identificadores, literales `INT`, `FLOAT`, `VARCHAR` y `BOOLEAN` (`TRUE`/`FALSE`), operadores, coma, punto y coma y `*`.
- **Parser LL(1) (Lab 5):** gramática de `SELECT ... FROM ... [WHERE ...];`, cálculo automático de FIRST/FOLLOW, detección de conflictos, tabla predictiva y motor iterativo basado en pila; traza opcional y diagnósticos sintácticos.
- **AST y traducción dirigida por la sintaxis (Lab 6):** el parser registra la derivación y la transforma en un AST con `SelectStmtNode`, columnas, literales y expresiones binarias; se preservan las posiciones.
- **Catálogo (Lab 6):** metadatos desde `catalog/schema.json` para tres tablas, con tipos, ordinales, identificador lógico de almacenamiento y restricciones básicas.
- **Analizador semántico (Lab 6):** existencia de tablas, resolución de columnas, alcance de `FROM`, expansión ordenada de `SELECT *`, duplicados, tipos de comparaciones, operadores lógicos BOOLEAN y coerción numérica `INT -> FLOAT` mediante `CastExprNode`.
- **Pruebas automatizadas** con CTest para los módulos y la integración.

## Subconjunto SQL

```sql
SELECT nombre, edad
FROM estudiantes
WHERE edad >= 18 AND activo = TRUE;
```

Se admiten una sola tabla en `FROM`, proyección explícita o `*`, comparaciones `=`, `<>` / `!=`, `<`, `>`, `<=`, `>=`, y operadores `AND`, `OR` (con precedencia `AND` > `OR`). La gramática no admite `JOIN`, subconsultas, paréntesis, `ORDER BY`, `GROUP BY`, alias, funciones, ni consultas distintas de `SELECT`. La nulabilidad existe como metadato, pero aún no se implementa la lógica SQL de tres valores (`NULL`).

## Organización

```text
src/common/      Tokens y posiciones
src/lexer/       Analizador léxico
src/parser/      Gramática, FIRST/FOLLOW, tabla LL(1), parser y derivación
src/ast/         Nodos del AST, traductor e impresor
src/catalog/     Metadatos y CatalogManager
src/semantic/    Validaciones y diagnósticos semánticos
src/app/         Entrada de la aplicación de consola
catalog/         Esquema JSON de prueba
tests/           Pruebas con CTest
docs/            Documentación técnica
```

## Requisitos

- Compilador compatible con **C++17**.
- **CMake >= 3.16**.
- Biblioteca de desarrollo **nlohmann/json** disponible para CMake (`nlohmann_json::nlohmann_json`).

En Arch Linux, por ejemplo: `sudo pacman -S nlohmann-json`.

## Compilación

```bash
cmake -S . -B build
cmake --build build
```

## Ejecutar el procesador

Desde la entrada estándar:

```bash
./build/sql_processor
```

O desde un archivo, ejecutándolo desde la raíz del proyecto para que se resuelva `catalog/schema.json`:

```bash
./build/sql_processor query.sql
```

La CLI puede imprimir la traza de parsing y, cuando la consulta supera las validaciones, el AST decorado. Una consulta rechazada muestra el diagnóstico de la fase que falló (léxica, sintáctica o semántica). **Un AST válido no significa que la consulta ya se haya ejecutado.**

## Pruebas

```bash
ctest --test-dir build --output-on-failure
```

Para ver la salida detallada:

```bash
ctest --test-dir build -V
```

Para ejecutar solo las pruebas semánticas:

```bash
ctest --test-dir build -R SemanticTests --output-on-failure
```

## Documentación

- `docs/01-arquitectura.md` a `docs/08-contrato-entre-fases.md`: fundamentos de lexer y parser.
- `docs/09-catalogo-de-metadatos.md`: estructura del catálogo y esquema.
- `docs/10-arbol-sintactico-abstracto.md`: AST, nodos y tipos.
- `docs/11-traduccion-dirigida-por-la-sintaxis.md`: acciones asociadas a las 28 producciones y traducción diferida.
- `docs/12-analizador-semantico.md`: reglas y errores semánticos.
- `docs/13-integracion-servidor.md`: propuesta de contrato para servidor multiusuario y futuras etapas de ejecución.

## Futuras etapas

El AST validado podrá alimentar un planificador y, posteriormente, un ejecutor conectado al gestor de almacenamiento. Un servicio reutilizable de consultas deberá separar esa lógica del `main.cpp`; el servidor de red llamará al servicio y serializará sus resultados y errores en un protocolo acordado.
