#!/usr/bin/env bash
# Uso (desde la raiz del repo, con db_server ya levantado):
#   ./tools/test_concurrencia.sh [puerto=5432]
# Lanza 5 clientes simultaneos sobre la misma tabla y guarda la salida de cada uno.
PORT=${1:-5432}
CLIENT=./build/db_client
mkdir -p /tmp/salidas
run() { printf "$2\nexit;\n" | $CLIENT 127.0.0.1 $PORT > /tmp/salidas/cliente$1.txt 2>&1; }
run 1 "SELECT * FROM estudiantes WHERE edad = 20;" &
run 2 "SELECT nombre, promedio FROM estudiantes WHERE promedio >= 19.0 OR edad < 17;" &
run 3 "SELECT id FROM estudiantes WHERE edad > 100;" &
run 4 "SELECT * FROM estudiantes WHERE activo = true AND edad <> 25;" &
run 5 "SELEC * FROM estudiantes;" &
wait
for i in 1 2 3 4 5; do echo "== cliente $i =="; tail -n 3 /tmp/salidas/cliente$i.txt; done
