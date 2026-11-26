#!/bin/sh
# Starts the standalone EasyMatrix app from the development build, building it first if needed.
#   scripts/run-app.sh                 opens the app (last show)
#   scripts/run-app.sh --show x.emshow passes the options to the app, in this terminal
#   scripts/run-app.sh --help          lists the options
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
build=${EASY_MATRIX_BUILD_DIR:-"$root/build"}
app="$build/EasyMatrix.app"
binary="$app/Contents/MacOS/EasyMatrix"

if [ ! -x "$binary" ]; then
  [ -f "$root/../suite-engine/CMakeLists.txt" ] || { echo "Manca ../suite-engine: serve per l'app autonoma." >&2; exit 1; }
  echo "App non compilata: compilo in $build"
  [ -f "$build/CMakeCache.txt" ] || cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=RelWithDebInfo
  cmake --build "$build" --target easy-matrix-app --parallel 6
fi

if [ "$#" -eq 0 ]; then
  open "$app"
else
  exec "$binary" "$@"
fi
