/* Test de non-régression : fait tourner le parc de démonstration (données du joueur) pendant N ticks, sans fenêtre,
   et écrit un relevé tous les 2000 ticks (horloge, visiteurs, bonheur, argent, passagers, clients, éjectés,
   empreinte de tous les objets). Deux versions du moteur qui simulent pareil écrivent exactement le même relevé.
   Usage : otp_regress <dossier DATA> [ticks]  (voir tools/regress.sh) */
#include "game.h"
#include <stdio.h>
#include <stdlib.h>

static Game g;

static uint32_t fnv(uint32_t h, int32_t v)
{
    for (int k = 0; k < 4; k++) { h ^= (uint8_t)(v >> (8 * k)); h *= 16777619u; }
    return h;
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage : %s <dossier DATA> [ticks]\n", argv[0]); return 2; }
    if (game_init(&g, argv[1])) { fprintf(stderr, "données introuvables\n"); return 2; }
    game_demo_rebuilt(&g);                 /* base fixe : le parc reconstruit, pas DEMO.GY chargé tel quel par le menu */
    long T = argc > 2 ? atol(argv[2]) : 30000;
    World *w = &g.w;
    for (long t = 0; t <= T; t++) {
        if (t % 2000 == 0) {
            int np = 0; long hs = 0, car = 0, srv = 0, wear = 0; uint32_t h = 2166136261u;
            for (int i = 1; i < MAX_OBJ; i++) {
                const Obj *o = &w->o[i];
                if (o->cls == CL_FREE) continue;
                if (o->cls == CL_PEEP) { np++; hs += o->happy; }
                if (o->cls == CL_RIDE) { car += o->carried; wear += o->wear; }
                if (o->cls == CL_SHOP) srv += o->served;
                h = fnv(h, i); h = fnv(h, o->cls); h = fnv(h, o->state); h = fnv(h, o->x); h = fnv(h, o->y); h = fnv(h, o->frame);
            }
            printf("t=%ld horloge=%ld visiteurs=%d presents=%d bonheur=%ld argent=%ld passagers=%ld clients=%ld usure=%ld ejectes=%ld objets=%08x\n",
                   t, (long)w->clock, np, (int)w->park.present, np ? hs / np : 0, (long)w->park.money, car, srv, wear,
                   (long)w->park.ejected, h);
        }
        game_tick(&g);
    }
    return 0;
}
