# 09. Catálogo de metadatos (tabla de símbolos del esquema)

## 1. Propósito

El catálogo del sistema reúne información acerca de las tablas y sus atributos. En el **Lab 6** permite resolver nombres y verificar tipos **sin acceder a registros ni páginas de datos**. El catálogo de metadatos no debe confundirse con la pequeña tabla de palabras reservadas del lexer (`Keywords.h`).

La fuente inicial de datos es `catalog/schema.json`. `CatalogManager` carga ese archivo al iniciar el procesamiento o al preparar el servicio y conserva sus metadatos en memoria.

## 2. Organización de archivos

| Archivo | Función |
|---|---|
| `catalog/schema.json` | Esquema de prueba en JSON (tres tablas). |
| `src/catalog/DataType.h` | Enumeración `INT`, `FLOAT`, `VARCHAR`, `BOOLEAN`, `UNKNOWN`. |
| `src/catalog/ColumnMetadata.h` | Nombre, tipo, ordinal, PK y nulabilidad. |
| `src/catalog/TableMetadata.h` | Nombre de tabla, almacenamiento lógico y sus columnas. |
| `src/catalog/CatalogManager.h/.cpp` | Carga, validación y consultas del catálogo. |

## 3. Entidades y atributos

**Tabla:** `name` e identificador lógico `storage` (`logical://...`). No representa una tabla cargada en memoria ni un archivo de registros abierto.

**Columna:** `name`, `type`, `ordinal` (comenzando en 1), `primary_key`, `nullable`. La tabla propietaria se determina por la entrada `TableMetadata` que contiene la columna.

**Tipos:** `INT`, `FLOAT`, `VARCHAR` y `BOOLEAN`. `UNKNOWN` representa un tipo no resuelto en el AST; no es un tipo válido de columna definido en el esquema.

## 4. Esquema de prueba

La propuesta del laboratorio utiliza:

| Tabla | Almacenamiento lógico | Columnas, en orden ordinal |
|---|---|---|
| `estudiantes` | `logical://estudiantes` | `id INT`, `nombre VARCHAR`, `edad INT`, `promedio FLOAT`, `activo BOOLEAN` |
| `cursos` | `logical://cursos` | `id INT`, `nombre VARCHAR`, `creditos INT` |
| `matriculas` | `logical://matriculas` | `id INT`, `estudiante_id INT`, `curso_id INT`, `nota FLOAT`, `aprobada BOOLEAN` |

`PRIMARY KEY` y `nullable` son restricciones de esquema. La clave primaria `INT` se usa para decidir qué columna se indexa con el B+ Tree (ver `13-almacenamiento-e-indices.md`); ninguna de las dos se comprueba sobre las filas al leerlas, y no se implementan relaciones de clave foránea.

## 5. Estructuras internas

`CatalogManager` utiliza `std::unordered_map<std::string, TableMetadata>` para ubicar tablas. `TableMetadata` utiliza un `unordered_map` para ubicar columnas y un vector `orderedColumns` con los nombres normalizados en orden ordinal.

La búsqueda por nombre utiliza **O(1) promedio** en un mapa hash; **no garantiza O(1) en el peor caso**. Los nombres se normalizan para realizar búsquedas sin distinguir mayúsculas y minúsculas (política elegida para este subconjunto SQL).

No debe utilizarse el orden de iteración del `unordered_map` para resolver `SELECT *`: el orden correcto es el de los ordinales del catálogo.

## 6. API principal

```cpp
bool loadFromFile(const std::string& path);
const TableMetadata* getTable(const std::string& name) const;
const ColumnMetadata* getColumn(
    const std::string& table,
    const std::string& column
) const;
bool tableExists(const std::string& name) const;
bool columnExists(const std::string& table,
                  const std::string& column) const;
std::vector<const ColumnMetadata*> getColumnsInOrdinalOrder(
    const std::string& table
) const;
```

Si una entidad no existe se devuelve `nullptr` (o `false`); esto permite generar un error semántico en lugar de provocar un fallo de memoria.

**Vida útil de punteros:** los punteros a `TableMetadata`/`ColumnMetadata` son referencias a datos internos; no deben conservarse después de recargar o destruir el catálogo. Para un servidor concurrente, un catálogo cargado y tratado como inmutable por cada versión evita que una recarga invalide referencias utilizadas por consultas activas.

## 7. Validaciones al cargar JSON

El cargador debe rechazar, entre otros casos:

- Archivo inexistente o JSON mal formado.
- Ausencia del arreglo `tables`.
- Tablas sin nombre, `storage` o columnas.
- Tablas o columnas duplicadas después de normalizar el nombre.
- Tipos de columna desconocidos.
- Ordinales duplicados, cero o no consecutivos.
- Una columna marcada como PK y `nullable = true`.

La carga utiliza una estructura temporal y la publica solo si se completó con éxito; ante un error conserva el catálogo previo. El mensaje se consulta mediante `getLastError()`.

## 8. Uso desde el analizador semántico

1. Resolver la tabla de `FROM`.
2. Buscar las columnas proyectadas y las usadas en `WHERE` **en esa tabla**.
3. Expandir `SELECT *` siguiendo `orderedColumns`.
4. Obtener los `DataType` necesarios para validar operadores.

## 9. Pruebas

`catalog_tests.cpp` comprueba la carga de las tres tablas, búsquedas exitosas/fallidas, normalización de nombres, tipos y orden ordinal. Se recomienda agregar también pruebas de JSON inválido y recarga fallida, sin sobrescribir el catálogo válido anterior.

## 10. Límite de la etapa

El catálogo describe el esquema: **no lee archivos de datos**, no construye índices, no mantiene buffer pool y no valida integridad de filas. Esos componentes corresponderán al subsistema de almacenamiento y ejecución.
