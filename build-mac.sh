#!/bin/sh
# Compile OpenTP en arm64 natif sur Mac Apple Silicon, puis le lance.
set -e
cd "$(dirname "$0")"
command -v brew >/dev/null || { echo "Installe Homebrew d'abord : https://brew.sh"; exit 1; }
for p in sdl2 sdl2_ttf cmake; do brew list "$p" >/dev/null 2>&1 || brew install "$p"; done
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
# appli autonome : OpenTP.app contient le programme (on peut la glisser dans Applications ; le dossier du jeu
# d'origine est retenu dans les réglages, ou demandé au premier lancement)
APP=OpenTP.app/Contents
rm -rf OpenTP.app && mkdir -p "$APP/MacOS" "$APP/Resources"
cp build/opentp "$APP/MacOS/OpenTP"
cat > "$APP/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>OpenTP</string>
<key>CFBundleIdentifier</key><string>org.opentp.launcher</string>
<key>CFBundleName</key><string>OpenTP</string>
<key>CFBundleIconFile</key><string>OpenTP</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>0.1</string>
<key>NSHighResolutionCapable</key><true/>
</dict></plist>
PLIST
# icône (res/icone.png, dessin original : tools/icone.py)
if command -v iconutil >/dev/null && [ -f res/icone.png ]; then
    rm -rf build/OpenTP.iconset && mkdir -p build/OpenTP.iconset
    for s in 16 32 128 256 512; do
        sips -z $s $s res/icone.png --out build/OpenTP.iconset/icon_${s}x${s}.png >/dev/null
        sips -z $((s*2)) $((s*2)) res/icone.png --out build/OpenTP.iconset/icon_${s}x${s}@2x.png >/dev/null
    done
    iconutil -c icns build/OpenTP.iconset -o "$APP/Resources/OpenTP.icns"
fi
codesign --force --deep -s - OpenTP.app >/dev/null 2>&1 || true
echo "OpenTP.app prête : glissez-la dans Applications si vous voulez."
./build/opentp ../GAME/DATA
