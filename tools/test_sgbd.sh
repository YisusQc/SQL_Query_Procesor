#!/usr/bin/env bash
# Demostración autocontenida. No modifica catalog/ ni data/ del proyecto.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
BUILD_DIR=${BUILD_DIR:-"$ROOT/build"}
if [[ ! -x "$BUILD_DIR/db_server" || ! -x "$BUILD_DIR/gen_data" ]]; then
  echo "Faltan binarios. Ejecute: cmake -S . -B build && cmake --build build -j 4" >&2
  exit 1
fi
TMP_TASK_DIR=$(mktemp -d "${TMPDIR:-/tmp}/sql-sgbd-demo.XXXXXX")
trap 'rm -rf "$TMP_TASK_DIR"' EXIT
cp catalog/schema.json "$TMP_TASK_DIR/schema.json"
"$BUILD_DIR/gen_data" "$TMP_TASK_DIR/data" "$TMP_TASK_DIR/schema.json" 10 >/dev/null
python3 - "$BUILD_DIR/db_server" "$TMP_TASK_DIR" <<'PY'
import concurrent.futures
import os
import pathlib
import socket
import struct
import subprocess
import sys
import threading
import time

binary, temporary = sys.argv[1:]
root = pathlib.Path(temporary)
with socket.socket() as sock:
    sock.bind(('127.0.0.1', 0))
    port = sock.getsockname()[1]
process = None

def start():
    global process
    log = open(root / 'server.log', 'ab', buffering=0)
    try:
        env = os.environ.copy()
        env.pop('DB_NO_INDEX', None)
        process = subprocess.Popen([binary, str(port), str(root / 'schema.json'), str(root / 'data'), '4'], stdout=log, stderr=subprocess.STDOUT, env=env)
    finally:
        log.close()
    for _ in range(200):
        if process.poll() is not None:
            raise RuntimeError('El servidor termino al iniciar: ' + (root / 'server.log').read_text())
        try:
            with socket.create_connection(('127.0.0.1', port), timeout=0.1):
                return
        except OSError:
            time.sleep(0.05)
    raise RuntimeError('El servidor no inicio a tiempo')

def stop(require_running=False):
    global process
    if process is not None:
        if process.poll() is not None and require_running:
            raise RuntimeError('El servidor termino inesperadamente: ' + (root / 'server.log').read_text())
        if process.poll() is None:
            process.terminate()
            try:
                process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                process.kill(); process.wait()
                raise RuntimeError('El servidor no termino a tiempo')
        process = None

class Client:
    def __enter__(self):
        self.sock = socket.create_connection(('127.0.0.1', port), timeout=10)
        self.sock.settimeout(20)
        return self
    def __exit__(self, *unused):
        self.sock.close()
    def read_exact(self, count):
        data = bytearray()
        while len(data) < count:
            chunk = self.sock.recv(count - len(data))
            if not chunk:
                raise RuntimeError('Conexion cerrada antes de recibir la respuesta')
            data.extend(chunk)
        return bytes(data)
    def ask(self, sql):
        payload = sql.encode('utf-8')
        self.sock.sendall(struct.pack('!I', len(payload)) + payload)
        length = struct.unpack('!I', self.read_exact(4))[0]
        return self.read_exact(length).decode('utf-8')

def expect(response, status, *parts):
    if not response.startswith(status + '\n') or any(part not in response for part in parts):
        raise AssertionError('Respuesta inesperada: ' + response)

def log(message):
    print('[OK] ' + message, flush=True)

try:
    start()
    with Client() as a, Client() as b:
        expect(a.ask('CREATE DATABASE universidad;'), 'OK')
        expect(a.ask('USE universidad;'), 'OK')
        expect(a.ask('CREATE TABLE alumnos (id INT PRIMARY KEY, nombre VARCHAR, edad INT);'), 'OK')
        expect(a.ask("INSERT INTO alumnos VALUES (1, 'Ana', 22);"), 'OK')
        expect(a.ask('SELECT * FROM alumnos WHERE id = 1;'), 'OK', 'Ana', 'Index Scan', '1 fila(s)')
        expect(a.ask("INSERT INTO alumnos VALUES (1, 'Otro', 22);"), 'ERROR', 'duplicada')
        log('CREATE DATABASE, USE, CREATE TABLE, INSERT, Index Scan y clave duplicada')
        expect(b.ask('SELECT * FROM estudiantes WHERE id = 1;'), 'OK', '1 fila(s)')
        expect(b.ask('SELECT * FROM alumnos;'), 'ERROR')
        expect(b.ask('CREATE DATABASE otra;'), 'OK')
        expect(b.ask('USE otra;'), 'OK')
        expect(b.ask('CREATE TABLE alumnos (id INT PRIMARY KEY, nombre VARCHAR, edad INT);'), 'OK')
        expect(b.ask("INSERT INTO alumnos VALUES (1, 'Otra', 30);"), 'OK')
        expect(a.ask('SELECT * FROM alumnos WHERE id = 1;'), 'OK', 'Ana')
        expect(b.ask('SELECT * FROM alumnos WHERE id = 1;'), 'OK', 'Otra')
        log('Dos sesiones conservan bases y tablas homónimas independientes')

    barrier = threading.Barrier(5, timeout=15)
    def worker(number):
        with Client() as client:
            expect(client.ask('USE universidad;'), 'OK')
            barrier.wait()
            if number == 4:
                for _ in range(80):
                    expect(client.ask('SELECT * FROM alumnos WHERE id = 1;'), 'OK', 'Ana', 'Index Scan')
            else:
                for i in range(30):
                    key = 1000 + number * 30 + i
                    expect(client.ask("INSERT INTO alumnos VALUES (%d, 'Concurrente', 22);" % key), 'OK')
    with concurrent.futures.ThreadPoolExecutor(max_workers=5) as pool:
        futures = [pool.submit(worker, i) for i in range(5)]
        for future in futures:
            future.result()
    with Client() as client:
        expect(client.ask('USE universidad;'), 'OK')
        expect(client.ask('SELECT * FROM alumnos;'), 'OK', '121 fila(s)')
    log('Cinco clientes concurrentes: 120 inserciones y 80 lecturas verificadas')
    stop(require_running=True)
    start()
    with Client() as client:
        expect(client.ask('USE universidad;'), 'OK')
        expect(client.ask('SELECT * FROM alumnos WHERE id = 1;'), 'OK', 'Ana', 'Index Scan')
        expect(client.ask('SELECT * FROM alumnos;'), 'OK', '121 fila(s)')
        expect(client.ask('USE otra;'), 'OK')
        expect(client.ask('SELECT * FROM alumnos WHERE id = 1;'), 'OK', 'Otra')
    log('Persistencia y reconstrucción del índice tras reiniciar el proceso servidor')
    stop(require_running=True)
    print('Demostración completada sin errores.', flush=True)
except Exception as exc:
    print('[FALLO] ' + str(exc), file=sys.stderr, flush=True)
    sys.exit(1)
finally:
    stop()
PY
