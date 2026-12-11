# Índice de documentación del motor SQL

Este directorio contiene fundamentos del **analizador de consultas** y notas de integración con los módulos de ejecución, almacenamiento y redes. La secuencia recomendada de lectura para exponer el analizador es 01–12 y 14; 13 corresponde prioritariamente al subsistema de almacenamiento/índices.

| Archivo | Tema |
|---|---|
| [01-arquitectura](01-arquitectura.md) | Arquitectura actual y límites del módulo |
| [02-analizador-lexico](02-analizador-lexico.md) | Tokens, lexemas, posiciones y errores |
| [03-gramatica-sql](03-gramatica-sql.md) | 14 no terminales y 28 producciones |
| [04-first-follow](04-first-follow.md) | Algoritmo de punto fijo y SELECT de producciones |
| [05-tabla-predictiva](05-tabla-predictiva.md) | Construcción M[A,a] y errores esperados |
| [06-analizador-sintactico](06-analizador-sintactico.md) | Pila iterativa, derivación temporal y `ParseResult` |
| [07-pruebas](07-pruebas.md) | 12 suites y escenarios de demostración |
| [08-contrato-entre-fases](08-contrato-entre-fases.md) | Tipos/propiedad y contratos de las etapas |
| [09-catalogo-de-metadatos](09-catalogo-de-metadatos.md) | `schema.json`, metadatos y resolución `logical://` |
| [10-arbol-sintactico-abstracto](10-arbol-sintactico-abstracto.md) | Nodos, posiciones, tipos y casts |
| [11-traduccion-dirigida-por-la-sintaxis](11-traduccion-dirigida-por-la-sintaxis.md) | Atributos y acciones por producción |
| [12-analizador-semantico](12-analizador-semantico.md) | Nombres, tipos, `SELECT *`, duplicados y errores |
| [13-almacenamiento-e-indices](13-almacenamiento-e-indices.md) | Sistema físico (se conserva el original) |
| [14-integracion-analizador-ejecutor-red](14-integracion-analizador-ejecutor-red.md) | `QueryService`, ejecutor, `OK/ERROR`, red |

## Guiones para exponer

La distribución descargable incluye, en `exposicion/`, un guion del **flujo global**, otro **técnico** y respuestas de sustentación. Se entregan fuera de `docs/` para separar el material oral de la documentación técnica versionable.

## Base de revisión

[Repositorio en GitHub](https://github.com/YisusQc/SQL_Query_Procesor) — commit `34a6bc60337232eebe24729a52ec080e46026e80` (rama `main`). Las notas describen el código de esa revisión: no introducen cambios al ejecutor, índices ni sockets.
