#!/usr/bin/env bash
# Compila el proyecto desde cero con soporte de hilos (-pthread via CMake/Threads)
# y deja los ejecutables en ./bin:  db_server, db_client, gen_data.
# Uso:  ./build.sh        (desde la raiz del repo)
set -e
cd "$(dirname "$0")"

PREFIX_ARG=""
if command -v brew >/dev/null 2>&1; then          # macOS/Homebrew: ayuda a CMake a encontrar nlohmann_json
  PREFIX_ARG="-DCMAKE_PREFIX_PATH=$(brew --prefix)"
fi

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release $PREFIX_ARG
cmake --build build -j

mkdir -p bin
cp build/db_server build/db_client build/gen_data bin/
echo
echo "Listo. Ejecutables en ./bin:"
ls -1 bin
