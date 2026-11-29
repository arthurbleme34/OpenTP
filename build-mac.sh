#!/bin/sh
# Compile OpenTP en arm64 natif sur Mac Apple Silicon, puis le lance.
set -e
cd "$(dirname "$0")"
command -v brew >/dev/null || { echo "Installe Homebrew d'abord : https://brew.sh"; exit 1; }
for p in sdl2 sdl2_ttf cmake; do brew list "$p" >/dev/null 2>&1 || brew install "$p"; done
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
# icône de l'appli (res/icone.png, dessin original : tools/icone.py)
if command -v iconutil >/dev/null && [ -f res/icone.png ]; then
    rm -rf build/OpenTP.iconset && mkdir -p build/OpenTP.iconset OpenTP.app/Contents/Resources
    for s in 16 32 128 256 512; do
        sips -z $s $s res/icone.png --out build/OpenTP.iconset/icon_${s}x${s}.png >/dev/null
        sips -z $((s*2)) $((s*2)) res/icone.png --out build/OpenTP.iconset/icon_${s}x${s}@2x.png >/dev/null
    done
    iconutil -c icns build/OpenTP.iconset -o OpenTP.app/Contents/Resources/OpenTP.icns
    touch OpenTP.app
fi
./build/opentp ../GAME/DATA
