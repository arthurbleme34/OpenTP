#!/bin/sh
# Non-régression de la simulation : compile otp_regress, fait tourner le parc de démonstration et compare le relevé
# à la référence (tools/regress_ref.txt).
#   tools/regress.sh [dossier DATA] [ticks]      → compare (code de sortie 1 s'il y a une différence)
#   tools/regress.sh --update [DATA] [ticks]     → enregistre le relevé actuel comme nouvelle référence
# À lancer avant chaque version ; une différence n'est pas forcément un bug (correction volontaire de la simulation) :
# lire le diff, puis --update si c'est voulu.
set -e
cd "$(dirname "$0")/.."
UPDATE=0
if [ "$1" = "--update" ]; then UPDATE=1; shift; fi
DATA="${1:-../GAME/DATA}"
TICKS="${2:-60000}"
mkdir -p out
SRC=$(ls src/*.c | grep -v -e main_sdl -e music_mac -e headless -e regress -e doscmp)
cc -O1 -std=gnu99 -w -Isrc -o out/otp_regress src/regress.c $SRC -lm
out/otp_regress "$DATA" "$TICKS" > out/regress.txt
if [ $UPDATE = 1 ] || [ ! -f tools/regress_ref.txt ]; then
    cp out/regress.txt tools/regress_ref.txt
    echo "Référence enregistrée : tools/regress_ref.txt ($(wc -l < tools/regress_ref.txt) relevés)"
    exit 0
fi
if diff -u tools/regress_ref.txt out/regress.txt > out/regress.diff; then
    echo "OK : simulation identique à la référence ($TICKS ticks)"
else
    echo "DIFFÉRENCE avec la référence (premières lignes ; détail dans out/regress.diff) :"
    head -20 out/regress.diff
    exit 1
fi
