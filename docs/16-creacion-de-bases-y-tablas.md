# 16. Creación de bases y tablas

El servidor admite `CREATE DATABASE nombre;`, `USE nombre;` y `CREATE TABLE nombre (columna tipo [PRIMARY KEY], ...);`. Los nombres son identificadores del lexer (letras, dígitos y `_`, sin comenzar por dígito), de hasta 63 caracteres; se comparan sin distinguir mayúsculas y se guardan en minúsculas. Las palabras reservadas no son identificadores. Los tipos son INT, FLOAT, VARCHAR y BOOLEAN; solo puede declararse una clave primaria, de tipo INT. Se admiten tablas sin PK, consultadas con Seq Scan. Las tablas requieren al menos una columna y el tamaño de registro fijo no puede superar 4092 bytes. VARCHAR ocupa 32 bytes, con un máximo de 31 bytes de contenido. No se admiten NULL, valores por defecto, PK compuestas ni claves foráneas.

## Arquitectura y almacenamiento

`DatabaseManager` es el punto de entrada con sesiones del servidor. Cada conexión TCP obtiene un `Session` con selección inicial `default`. La base `default` usa exactamente los argumentos `schema` y `data_dir` existentes. Al crear otra base se crea `<data_dir>/databases/<nombre>/`, que contiene `schema.json` y `data/`; las tablas se guardan en `data/<tabla>.tbl`. El catálogo vacío contiene `{"tables":[]}`. Las bases se abren bajo demanda después de reiniciar y sus índices se reconstruyen al acceder a cada tabla. No se generan datos automáticamente.

`Lexer`, `Grammar`, `FirstFollow`, `ParsingTable`, `Parser` y `ASTTranslator` procesan las sentencias DDL con el mismo parser LL(1): P39–P47 producen `DDLStmtNode`, con tokens y posiciones. `SemanticAnalyzer` comprueba nombres, columnas, tipos, PK y tamaño; el gestor comprueba existencia y duplicados en el catálogo adecuado. El protocolo sigue usando tramas de longitud y respuestas `OK\n...` / `ERROR\n...`.

## Flujos y persistencia

- **CREATE DATABASE:** bajo el mutex del registro se comprueba que no existe, se crea el directorio de base y su directorio de datos, y se escribe un catálogo vacío mediante un archivo temporal en el mismo directorio seguido de `rename`. Un nombre existente no se sobrescribe.
- **USE:** se valida y abre la base; solo entonces se cambia `Session::selected` de esa conexión. Un USE fallido conserva la selección previa.
- **CREATE TABLE:** bajo bloqueo exclusivo de la base se vuelve a cargar y validar su catálogo; se crea el archivo heap vacío con `O_EXCL`, sin truncar archivos preexistentes. Se escribe el catálogo nuevo en un temporal junto al anterior, se prepara un `QueryService` con él y se inicializa el índice de la tabla. Finalmente se reemplaza el catálogo con `rename` y se intercambia el servicio. Se limpian los archivos nuevos si ocurre un error detectado antes de publicar el catálogo. Cada QueryService conserva su catálogo inmutable; al crear una tabla se descarta el servicio anterior y sus índices se reconstruyen perezosamente al volver a consultarlos.
- **SELECT/INSERT:** el gestor toma un bloqueo compartido de la base y delega en el `QueryService` correspondiente, que mantiene el bloqueo compartido/exclusivo por tabla y el índice B+ en memoria. Un INSERT sigue usando `HeapFileAppender` y conserva los RowID anteriores.

El reemplazo de un catálogo en el mismo sistema de archivos es atómico, pero no constituye una transacción con el heap. No se usa `fsync` ni WAL: una caída abrupta puede perder cambios o dejar archivos huérfanos, una base incompleta o inconsistencias; no hay recuperación automática. Un archivo de tabla preexistente impide crear la tabla y no se sobrescribe. Revisar manualmente los archivos antes de eliminar un huérfano o un marcador `.invalid`. Las garantías de INSERT y los riesgos de errores después de escribir se explican en [15](15-insert-y-actualizacion-del-indice.md).

## Concurrencia

El mutex del registro de bases protege creación y apertura; se libera antes de adquirir el de una base. Cada base tiene su propio `shared_mutex`: consultas e inserciones toman bloqueo compartido durante toda su ejecución y CREATE TABLE toma bloqueo exclusivo, protegiendo también la vida de catálogo e índices. Debajo se adquieren los bloqueos de tabla y después el mutex interno de `IndexManager`. El mutex que protege el registro de bloqueos de tablas se suelta antes de adquirir el bloqueo de una tabla. Por tanto, el orden es **registro de bases (liberado) → base → tabla → índice**. Tablas con igual nombre en bases diferentes pertenecen a servicios y bloqueos distintos. Operaciones en diferentes tablas pueden avanzar en paralelo; DDL espera a las operaciones activas de su base.

Los bloqueos son internos a una instancia de servidor; no coordinan procesos independientes sobre los mismos archivos. No ejecutar varios servidores que modifiquen el mismo directorio. WAL, recuperación automática, MVCC, transacciones ACID, buffer pool e índices persistentes quedan como mejoras futuras.

## Demostración con clientes

En la primera terminal, desde el repositorio, crear una copia temporal tanto del catálogo como de los datos (el generador trunca sus destinos):

```bash
cmake -S . -B build
cmake --build build -j 4
ctest --test-dir build --output-on-failure
DEMO_DIR=$(mktemp -d /tmp/sql_ddl_demo.XXXXXX)
cp catalog/schema.json "$DEMO_DIR/schema.json"
./build/gen_data "$DEMO_DIR/data" "$DEMO_DIR/schema.json"
echo "Directorio de demostración: $DEMO_DIR"
./build/db_server 5432 "$DEMO_DIR/schema.json" "$DEMO_DIR/data" 4
```

En una segunda terminal ejecutar `./build/db_client 127.0.0.1 5432` y después:

```sql
CREATE DATABASE universidad;
USE universidad;
CREATE TABLE alumnos (id INT PRIMARY KEY, nombre VARCHAR, edad INT);
INSERT INTO alumnos VALUES (1, 'Ana', 22);
SELECT * FROM alumnos WHERE id = 1;
```

En un tercer cliente, la sesión comienza en `default`: `SELECT * FROM alumnos;` falla hasta ejecutar `USE universidad;`; después la misma consulta devuelve a Ana. Para verificar persistencia, cerrar clientes con `exit;`, detener el servidor y volver a ejecutar el mismo comando `db_server` con la misma ruta temporal; un nuevo cliente debe ejecutar `USE universidad;` y consultar `alumnos`. Eliminar la carpeta temporal solo cuando ya no se necesite.
