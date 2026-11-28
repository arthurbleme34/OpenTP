#!/bin/sh
# Compilation native sous Windows, dans MSYS2 (environnement UCRT64). Lancé par build-windows.bat,
# ou à la main depuis le terminal « MSYS2 UCRT64 » : sh tools/build-msys2.sh
# Résultat : dist/OpenTP-win64/ (OpenTP.exe + les DLL de SDL2 / SDL2_ttf qu'il demande).
set -e
cd "$(dirname "$0")/.."
if [ "$MSYSTEM" != "UCRT64" ]; then echo "À lancer dans MSYS2 UCRT64 (ou via build-windows.bat)"; exit 1; fi
P=mingw-w64-ucrt-x86_64
pacman -S --needed --noconfirm $P-gcc $P-cmake $P-ninja $P-SDL2 $P-SDL2_ttf
cmake -S . -B build-msys2 -G Ninja -DCMAKE_BUILD_TYPE=Release -DOTP_WIN_STATIC=OFF
cmake --build build-msys2 --target opentp
OUT=dist/OpenTP-win64
rm -rf "$OUT" && mkdir -p "$OUT"
cp build-msys2/opentp.exe "$OUT/OpenTP.exe"
strip --strip-unneeded "$OUT/OpenTP.exe"
# les DLL de MSYS2 dont l'exe a besoin (SDL2, SDL2_ttf, freetype, harfbuzz…), pas celles de Windows
for d in $(ldd "$OUT/OpenTP.exe" | awk '$3 ~ /^\/ucrt64\// { print $3 }'); do cp "$d" "$OUT/"; done
echo "DLL copiées : $(ls "$OUT" | grep -ci '\.dll$')"
cat > "$OUT/LISEZMOI.txt" <<'TXT'
OpenTP - remake libre de Theme Park (Bullfrog, 1994)

Aucun fichier du jeu d'origine n'est fourni. Il vous faut votre copie de Theme Park
(par exemple la version GOG). Lancez OpenTP.exe : au premier lancement, montrez
le dossier du jeu (celui qui contient MAIN.EXE et DATA), ou glissez-le sur la fenêtre.

Sauvegardes et réglages : %APPDATA%\OpenTP\OpenTP\

No original game files are included. You need your own copy of Theme Park (e.g. GOG).
On first launch, show the game folder (the one containing MAIN.EXE and DATA).
TXT
echo "Prêt : $OUT/OpenTP.exe"
