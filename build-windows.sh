#!/bin/sh
# Compile OpenPark pour Windows 64 bits depuis le Mac (ou Linux), avec mingw-w64.
# Résultat : dist/OpenPark-win64/ (OpenPark.exe + DLL SDL2) et dist/OpenPark-win64.zip
# Aucune donnée du jeu n'est incluse : au premier lancement, le joueur montre le dossier de sa copie de Theme Park.
set -e
cd "$(dirname "$0")"
SDL2_VER=2.30.9
TTF_VER=2.22.0
ARCH=x86_64-w64-mingw32
DEPS="$PWD/build-win/deps"

if ! command -v $ARCH-gcc >/dev/null; then
    if command -v brew >/dev/null; then brew install mingw-w64; else echo "Installe mingw-w64 (gcc $ARCH)"; exit 1; fi
fi
command -v cmake >/dev/null || { command -v brew >/dev/null && brew install cmake; }

# SDL2 et SDL2_ttf, versions « devel mingw » officielles (en-têtes, bibliothèques, DLL)
mkdir -p "$DEPS"
get() {   # get <url> <dossier attendu>
    [ -d "$DEPS/$2" ] && return
    echo "Téléchargement de $2…"
    curl -fL "$1" | tar xz -C "$DEPS"
}
get "https://github.com/libsdl-org/SDL/releases/download/release-$SDL2_VER/SDL2-devel-$SDL2_VER-mingw.tar.gz" "SDL2-$SDL2_VER"
get "https://github.com/libsdl-org/SDL_ttf/releases/download/release-$TTF_VER/SDL2_ttf-devel-$TTF_VER-mingw.tar.gz" "SDL2_ttf-$TTF_VER"

rm -f build-win/CMakeCache.txt
cmake -S . -B build-win -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake \
      -DSDL2_DIR="$DEPS/SDL2-$SDL2_VER/cmake" -DSDL2_ttf_DIR="$DEPS/SDL2_ttf-$TTF_VER/cmake"
cmake --build build-win -j --target openpark

OUT=dist/OpenPark-win64
rm -rf "$OUT" && mkdir -p "$OUT"
cp build-win/openpark.exe "$OUT/OpenPark.exe"
$ARCH-strip --strip-unneeded "$OUT/OpenPark.exe"
# SDL2, SDL2_ttf, libgcc et libstdc++ sont liées dans l'exe : il ne doit rester que des DLL de Windows.
# Au cas où (build non statique), on copie celles qu'on trouve chez SDL ou mingw.
for d in $($ARCH-objdump -p "$OUT/OpenPark.exe" | sed -n 's/.*DLL Name: //p'); do
    for f in "$DEPS/SDL2-$SDL2_VER/$ARCH/bin/$d" "$DEPS/SDL2_ttf-$TTF_VER/$ARCH/bin/$d" "$($ARCH-gcc -print-file-name="$d")"; do
        if [ -f "$f" ]; then cp "$f" "$OUT/"; $ARCH-strip --strip-unneeded "$OUT/$d"; echo "DLL ajoutée : $d"; break; fi
    done
done
echo "DLL demandées par l'exe : $($ARCH-objdump -p "$OUT/OpenPark.exe" | sed -n 's/.*DLL Name: //p' | tr '\n' ' ')"
cat > "$OUT/LISEZMOI.txt" <<'TXT'
OpenPark - remake libre de Theme Park (Bullfrog, 1994)

Aucun fichier du jeu d'origine n'est fourni. Il vous faut votre copie de Theme Park
(par exemple la version GOG). Lancez OpenPark.exe : au premier lancement, montrez
le dossier du jeu (celui qui contient MAIN.EXE et DATA), ou glissez-le sur la fenêtre.

Sauvegardes et réglages : %APPDATA%\OpenPark\OpenPark\
Pour changer de dossier du jeu : Options > Partie.

No original game files are included. You need your own copy of Theme Park (e.g. GOG).
On first launch, show the game folder (the one containing MAIN.EXE and DATA).
TXT
(cd dist && rm -f OpenPark-win64.zip && zip -qr OpenPark-win64.zip OpenPark-win64)
echo "Prêt : dist/OpenPark-win64.zip"
