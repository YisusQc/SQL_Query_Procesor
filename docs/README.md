# Índice de documentación del motor SQL

Este directorio contiene fundamentos del **analizador de consultas** y notas de integración con los módulos de ejecución, almacenamiento y redes. El documento 13 corresponde prioritariamente al subsistema de almacenamiento/índices.

| Archivo | Tema |
|---|---|
| [01-arquitectura](01-arquitectura.md) | Arquitectura actual y límites del módulo |
| [02-analizador-lexico](02-analizador-lexico.md) | Tokens, lexemas, posiciones y errores |
| [03-gramatica-sql](03-gramatica-sql.md) | 22 no terminales y 47 producciones |
| [04-first-follow](04-first-follow.md) | Algoritmo de punto fijo y SELECT de producciones |
| [05-tabla-predictiva](05-tabla-predictiva.md) | Construcción M[A,a] y errores esperados |
| [06-analizador-sintactico](06-analizador-sintactico.md) | Pila iterativa, derivación temporal y `ParseResult` |
| [07-pruebas](07-pruebas.md) | 14 suites y escenarios de demostración |
| [08-contrato-entre-fases](08-contrato-entre-fases.md) | Tipos/propiedad y contratos de las etapas |
| [09-catalogo-de-metadatos](09-catalogo-de-metadatos.md) | `schema.json`, metadatos y resolución `logical://` |
| [10-arbol-sintactico-abstracto](10-arbol-sintactico-abstracto.md) | Nodos, posiciones, tipos y casts |
| [11-traduccion-dirigida-por-la-sintaxis](11-traduccion-dirigida-por-la-sintaxis.md) | Atributos y acciones por producción |
| [12-analizador-semantico](12-analizador-semantico.md) | Nombres, tipos, `SELECT *`, duplicados y errores |
| [13-almacenamiento-e-indices](13-almacenamiento-e-indices.md) | Sistema físico (se conserva el original) |
| [14-integracion-analizador-ejecutor-red](14-integracion-analizador-ejecutor-red.md) | `QueryService`, ejecutor, `OK/ERROR`, red |

| [15-insert-y-actualizacion-del-indice](15-insert-y-actualizacion-del-indice.md) | INSERT, índice y persistencia |
| [16-creacion-de-bases-y-tablas](16-creacion-de-bases-y-tablas.md) | DDL, USE y sesiones |
| [17-concurrencia-y-persistencia](17-concurrencia-y-persistencia.md) | Bloqueos, ciclo de vida y garantías |
| [18-demostracion-y-preguntas-del-profesor](18-demostracion-y-preguntas-del-profesor.md) | Demostración, medición y respuestas |
