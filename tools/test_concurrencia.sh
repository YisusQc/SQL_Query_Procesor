#!/usr/bin/env bash
# Demo de concurrencia y aislamiento de fallos contra un db_server YA levantado.
#   Terminal 1:  ./bin/db_server 5432 catalog/schema.json data
#   Terminal 2:  ./tools/test_concurrencia.sh [puerto=5432]
# Parte 1: 5 clientes simultaneos sobre la misma tabla (con resultados validos, 0 filas y errores).
# Parte 2: un cliente es terminado de forma abrupta (kill -9, como Ctrl+C) mientras otros consultan.
PORT=${1:-5432}
CLIENT=./bin/db_client
[ -x "$CLIENT" ] || CLIENT=./build/db_client
OUT=$(mktemp -d)

run() {  # run <n> <consulta>
  printf '%s\nexit;\n' "$2" | $CLIENT 127.0.0.1 "$PORT" > "$OUT/cliente$1.txt" 2>&1
}

echo "=== Parte 1: 5 clientes simultaneos ==="
run 1 "SELECT * FROM estudiantes WHERE edad = 20;" &
run 2 "SELECT nombre, promedio FROM estudiantes WHERE promedio >= 19.0 OR edad < 17;" &
run 3 "SELECT id FROM estudiantes WHERE edad > 100;" &
run 4 "SELECT * FROM estudiantes WHERE id >= 100 AND id <= 109;" &
run 5 "SELEC * FROM estudiantes;" &
wait
for i in 1 2 3 4 5; do
  echo "--- cliente $i"
  grep -E "fila\(s\)|Acceso:|\[ERROR\]|Error " "$OUT/cliente$i.txt" | sed 's/^sql> //'
done

echo
echo "=== Parte 2: cierre abrupto de un cliente mientras otros consultan ==="
FIFO="$OUT/fifo"; mkfifo "$FIFO"
$CLIENT 127.0.0.1 "$PORT" < "$FIFO" > "$OUT/victima.txt" 2>&1 &
VICTIMA=$!
exec 3> "$FIFO"
echo "SELECT * FROM matriculas;" >&3
sleep 1
echo "Terminando abruptamente al cliente (kill -9, pid $VICTIMA)..."
kill -9 $VICTIMA 2>/dev/null
exec 3>&-
for i in 6 7 8; do run $i "SELECT id FROM cursos WHERE id = $i;" & done
wait
for i in 6 7 8; do
  printf 'cliente %s tras la caida: ' "$i"
  grep -E "fila\(s\)" "$OUT/cliente$i.txt" | head -1
done
echo "El servidor debe haber registrado la desconexion y seguir activo."
rm -rf "$OUT"
