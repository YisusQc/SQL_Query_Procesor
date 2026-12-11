# 09. Catálogo de metadatos: fuente de verdad del esquema

## Pregunta fundamental

**¿Se sigue usando `catalog/schema.json` ahora que hay datos físicos en disco? Sí.** `QueryService` ejecuta `catalog.loadFromFile(schemaPath)` en su constructor. El analizador semántico usa esos metadatos para resolver nombres y tipos; `TableScanner` también usa ese mismo esquema para deserializar correctamente las filas y localizar el archivo físico.

## Esquema real cargado

| Tabla | Identificador `storage` | Columnas según ordinal |
|---|---|---|
| estudiantes | `logical://estudiantes` | id INT (PK), nombre VARCHAR, edad INT, promedio FLOAT, activo BOOLEAN |
| cursos | `logical://cursos` | id INT (PK), nombre VARCHAR, creditos INT |
| matriculas | `logical://matriculas` | id INT (PK), estudiante_id INT, curso_id INT, nota FLOAT, aprobada BOOLEAN |

Cada columna conserva nombre, `DataType`, ordinal desde 1, `primaryKey` y `nullable`. Las relaciones `estudiante_id`/`curso_id` son **nombres de columnas**, no hay validación de claves foráneas.

## `CatalogManager` y estructuras

`std::unordered_map<std::string,TableMetadata> tables`: búsqueda por nombre normalizado a minúsculas, O(1) promedio. Dentro de `TableMetadata` hay otro `unordered_map` de columnas y un vector `orderedColumns` para respetar los ordinales, imprescindible para `SELECT *`. Las búsquedas inexistentes devuelven `nullptr`; no lanzan errores por sí mismas.

`loadFromFile` analiza JSON con `nlohmann/json`, valida formato, tipos, duplicados, PK no nullable y ordinales consecutivos. Prepara un catálogo temporal y lo intercambia por el antiguo solo si toda la lectura es válida, de forma que un JSON defectuoso no deja un estado a medio cargar.

## Del nombre lógico al archivo de datos

El campo `storage` **no es un puntero de memoria ni una ruta fija de disco**. El código de `src/storage/TupleSerializer.h` contiene:

```cpp
// Fuente: tbl::resolvePath
// "logical://estudiantes" + dataDir "data"
// -> "data/estudiantes.tbl"
```

`TableScanner` llama a `tbl::resolvePath(*catalog.getTable(tableName), dataDir)` y abre ese archivo con `HeapFileReader`. También obtiene `getColumnsInOrdinalOrder`, construye `TupleSerializer` y comprueba que el tamaño de registro del archivo coincida con el esperado para el esquema.

En otras palabras: **el catálogo no almacena las filas**; sí describe su forma y la ubicación lógica que el módulo de almacenamiento traduce a una ubicación real. Si el esquema indica una tabla existente pero falta `data/estudiantes.tbl`, la semántica puede aprobar la consulta, pero la ejecución falla al abrir el archivo y el servicio devuelve un error de ejecución.

## ¿Cómo se relacionan tipos SQL y bytes físicos?

| `DataType` | Tipo C++ en la tupla | Tamaño serializado |
|---|---|---:|
| INT | `int32_t` | 4 bytes |
| FLOAT | `double` | 8 bytes |
| VARCHAR | `std::string` | 32 bytes reservados; 31 útiles |
| BOOLEAN | `bool` | 1 byte |

El esquema define **tipos**, mientras que el serializador define la representación en disco. El proyecto no implementa semántica SQL de `NULL` aunque el JSON tenga `nullable`.

## Catálogo vs. tabla de palabras reservadas

- `Keywords.h`: identifica lexemas como SELECT, FROM, TRUE mediante un mapa de palabras; es parte del lexer.
- `CatalogManager`: identifica tablas, columnas y tipos del esquema; es parte de la semántica y se comparte con el almacenamiento.
- `ColumnIndex` del ejecutor: mapa de nombre de columna a **posición dentro de una tupla concreta** para evaluar WHERE/proyección; no es el catálogo global.

## Concurrencia

El servidor carga el catálogo una sola vez y lo consulta sin modificarlo. Los punteros a sus metadatos permanecen válidos mientras el catálogo no se recargue o destruya. La recarga concurrente de esquema no forma parte del funcionamiento actual.

