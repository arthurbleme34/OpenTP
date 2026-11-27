#!/bin/sh
# Compile OpenPark en arm64 natif sur Mac Apple Silicon, puis le lance.
set -e
cd "$(dirname "$0")"
command -v brew >/dev/null || { echo "Installe Homebrew d'abord : https://brew.sh"; exit 1; }
for p in sdl2 sdl2_ttf cmake; do brew list "$p" >/dev/null 2>&1 || brew install "$p"; done
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/openpark ../GAME/DATA
