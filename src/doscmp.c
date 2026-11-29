/* Comparaison DOS / remake : importe une sauvegarde d'origine (G0), fait tourner le remake jusqu'à l'horloge d'une
   seconde sauvegarde (G1) prise plus tard dans la même partie, puis compare les compteurs.
   Usage : otp_dos <dossier DATA> <G0> <G1> [étape 1-4] [graines] [sans-meteo]
     sans-meteo : pas de mauvais temps pendant la reprise (la météo 0xB14CC n'est pas sauvée ; une pluie tirée par le
                  remake et pas par le jeu enlève du bonheur à tous les visiteurs)
     étape   : import partiel (4 = tout, par défaut) ; en dessous de 3 on ne fait que vérifier l'import
     graines : nombre de reprises avec une graine du hasard décalée (dispersion du remake ; 1 = graine sauvée seule)
   Rien des sauvegardes n'est écrit : le relevé va sur la sortie standard. */
#include "game.h"
#include "dosimport.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Game g;

#define NF 30
static const char *FN[NF] = { "horloge", "compteur 0xD3AF8", "argent J+0x0A", "prêt J+0x12", "bonheur moyen K+0xAE",
    "présents K+0x1F", "visiteurs (objets)", "employés", "attractions", "boutiques", "passagers Σ+0x3C", "ventes Σ+0x14",
    "usure Σ+0x2E", "cases sales", "partis B+0x6BC", "Σ bonheur partis K+0x43", "visiteurs de l'année K+0x33",
    "Σ tours des partis B+0x6B8", "Σ bonheur visiteurs", "Σ argent visiteurs", "Σ faim visiteurs", "Σ séjour visiteurs",
    "dernier bus K+0x47", "pénalité du bus B+0x6C0", "réputation K+0x21", "bus : x (+6)", "bus : état", "bonus de décor K+0x37", "Σ appels de l'humeur +0xB3", "éjectés (bonheur ≤ −900)" };
static void vec(const DosStats *s, long v[NF])
{
    long t[NF] = { s->clock, s->ticks, s->money, s->loan, s->k_happy, s->present, s->peeps, s->staff, s->rides, s->shops,
                   s->carried, s->served, s->wear, s->dirt_tiles, s->leavers, s->happy_out, s->year_visitors, s->rides_out,
                   s->peep_happy, s->peep_money, s->peep_food, s->peep_stay,
                   s->last_bus, s->penalty, s->rep, s->bus_x, s->bus_state, s->k_decor, s->peep_calls, s->flung };
    memcpy(v, t, sizeof t);
}

int main(int argc, char **argv)
{
    if (argc < 4) { fprintf(stderr, "usage : %s <dossier DATA> <G0> <G1> [étape 1-4] [graines]\n", argv[0]); return 2; }
    int stage = argc > 4 ? atoi(argv[4]) : 4, seeds = argc > 5 ? atoi(argv[5]) : 1, no_weather = 0;
    for (int k = 4; k < argc; k++) if (!strcmp(argv[k], "sans-meteo")) no_weather = 1;
    if (seeds < 1) seeds = 1;
    if (game_init(&g, argv[1])) { fprintf(stderr, "données introuvables\n"); return 2; }
    DosSave a, b;
    if (dos_load(&a, argv[2]) || dos_load(&b, argv[3])) { fprintf(stderr, "sauvegarde illisible (304 668 octets attendus)\n"); return 2; }
    DosStats s0, s1, r0, rr[64]; long draws[64]; int same[64];
    dos_stats_save(&a, &s0); dos_stats_save(&b, &s1);
    printf("Import de la 1re sauvegarde (étape %d) :\n", stage);
    dos_import(&g.sim, &a, stage, stdout);
    dos_stats_world(&g.sim, &r0);
    long v0[NF], v1[NF], vr0[NF];
    vec(&s0, v0); vec(&s1, v1); vec(&r0, vr0);
    printf("\nContrôle de l'import (G0 / remake juste après l'import) :\n");
    int bad = 0;
    for (int k = 0; k < NF; k++) if (v0[k] != vr0[k]) { printf("  %-30s %10ld  %10ld\n", FN[k], v0[k], vr0[k]); bad++; }
    for (int st = 0; st < 96; st++) if (s0.pst[st] != r0.pst[st]) { printf("  visiteurs en état %-12d %10d  %10d\n", st, s0.pst[st], r0.pst[st]); bad++; }
    if (!bad) printf("  identique\n");
    if (stage < 4) { dos_free(&a); dos_free(&b); return 0; }
    if (seeds > 64) seeds = 64;
    for (int k = 0; k < seeds; k++) {
        if (k) { dos_import(&g.sim, &a, stage, NULL); g.w.rng ^= (uint32_t)k * 0x9E3779B9u; }
        if (no_weather) g.w.wcount = 4;                /* 0x12B1F : plus de nouvel épisode cette année */
        g.paused = 0; g.screen = SCREEN_GAME;
        long guard = 0; uint32_t r0 = g.sim.rnd_count;
        while (g.w.clock < s1.clock && guard++ < 200000) game_tick(&g);
        draws[k] = g.sim.rnd_count - r0; same[k] = g.w.rng == (uint32_t)(b.d[DS_RNG] | b.d[DS_RNG + 1] << 8 | b.d[DS_RNG + 2] << 16 | (uint32_t)b.d[DS_RNG + 3] << 24);
        dos_stats_world(&g.sim, &rr[k]);
    }
    printf("\nAprès %ld tops (horloge %ld → %ld)%s :\n", (long)(s1.clock - s0.clock), (long)s0.clock, (long)s1.clock,
           seeds > 1 ? " ; remake = graine sauvée [min .. max sur les graines]" : "");
    printf("  %-30s %10s %10s %10s %10s\n", "compteur", "G0", "G1 (DOS)", "remake", "écart");
    for (int k = 0; k < NF; k++) {
        long vr[NF], lo = 0, hi = 0;
        for (int j = 0; j < seeds; j++) { vec(&rr[j], vr); if (!j || vr[k] < lo) lo = vr[k]; if (!j || vr[k] > hi) hi = vr[k]; }
        vec(&rr[0], vr);
        printf("  %-30s %10ld %10ld %10ld %+10ld", FN[k], v0[k], v1[k], vr[k], vr[k] - v1[k]);
        if (seeds > 1) printf("   [%ld .. %ld]%s", lo, hi, v1[k] < lo || v1[k] > hi ? "  hors plage" : "");
        printf("\n");
    }
    if (getenv("OTP_DETAIL"))                          /* une ligne par graine : bonheur, décor, éjectés */
        for (int j = 0; j < seeds; j++) printf("    graine %2d : Σ bonheur %ld, décor %ld, éjectés %ld\n", j, (long)rr[j].peep_happy, (long)rr[j].k_decor, (long)rr[j].flung);
    {   /* la graine est sauvée : on retrouve le nombre de tirages faits par le jeu entre les deux sauvegardes */
        uint32_t x = (uint32_t)(a.d[DS_RNG] | a.d[DS_RNG + 1] << 8 | a.d[DS_RNG + 2] << 16 | (uint32_t)a.d[DS_RNG + 3] << 24);
        uint32_t y = (uint32_t)(b.d[DS_RNG] | b.d[DS_RNG + 1] << 8 | b.d[DS_RNG + 2] << 16 | (uint32_t)b.d[DS_RNG + 3] << 24);
        long n = -1; for (long k = 0; k < 50000000L; k++) { if (x == y) { n = k; break; } x *= 0xBB40E62Du; }
        printf("  tirages du hasard : jeu %ld, remake %ld%s\n", n, draws[0], same[0] ? " (graine identique à G1)" : "");
    }
    printf("  visiteurs par état (+0x0C) :     G0  G1  remake\n");
    for (int st = 0; st < 96; st++) if (s0.pst[st] || s1.pst[st] || rr[0].pst[st]) printf("    état %-3d %22d %3d %5d\n", st, s0.pst[st], s1.pst[st], rr[0].pst[st]);
    printf("  par attraction (passagers / usure / tours) :\n");
    for (int k = 0; k < s1.nride; k++) printf("    objet %3d (mode %2d) : G0 %d / %d / %d   G1 %d / %d / %d   remake %d / %d / %d%s\n", s1.ride_obj[k], g.rules.ride[g.w.o[s1.ride_obj[k]].model].mode,
        s0.ride_carried[k], s0.ride_wear[k], s0.ride_nrides[k], s1.ride_carried[k], s1.ride_wear[k], s1.ride_nrides[k],
        rr[0].ride_carried[k], rr[0].ride_wear[k], rr[0].ride_nrides[k],
        s1.ride_carried[k] != rr[0].ride_carried[k] || s1.ride_nrides[k] != rr[0].ride_nrides[k] ? "   ≠" : "");
    printf("  ventes par boutique :");
    for (int k = 0; k < s1.nshop; k++) printf("  G0 %d G1 %d remake %d ;", s0.shop_served[k], s1.shop_served[k], rr[0].shop_served[k]);
    printf("  livre de comptes, mouvements par catégorie depuis G0 (G1 / remake) :\n");
    for (int c = 0; c < 32; c++) {
        long dd = (long)s1.led[c] - s0.led[c], dr = (long)rr[0].led[c] - s0.led[c];
        if (dd || dr) printf("    catégorie %2d : %9ld %9ld%s\n", c, dd, dr, dd != dr ? "   ≠" : "");
    }
    printf("  (comparable seulement si le livre n'a pas été remis à zéro ni décalé entre les deux)\n");
    {   /* employés : même état et même case qu'en G1 (graine sauvée) */
        int n = 0, same = 0;
        for (int i = 1; i < DS_NOBJ; i++) {
            const uint8_t *q = b.d + DS_OBJ + i * DS_OBJSZ; const Obj *o = &g.w.o[i];
            if (q[4] != 8 || a.d[DS_OBJ + i * DS_OBJSZ + 4] != 8) continue;
            n++;
            if (o->cls == CL_STAFF && o->state == q[0x0C] && (o->x >> 8) == q[7] && (o->y >> 8) == q[9]) same++;
            else printf("    employé %d (type %d) : G1 état %d (%d,%d), remake état %d (%d,%d)\n", i, q[0x59], q[0x0C], q[7], q[9], o->state, o->x >> 8, o->y >> 8);
        }
        if (n) printf("  employés : %d sur %d au même état et sur la même case (graine sauvée)\n", same, n);
    }
    {   /* concurrents : fiches J et K du remake (graine sauvée) contre celles de G1, octet par octet */
        int nr = 0, nj = 0, nk = 0;
        for (int p = 1; p < NPLAYERS; p++) {
            const uint8_t *J1 = b.d + DS_J + p * DS_JSZ, *Jr = g.w.riv.J[p];
            if (!J1[0]) continue;
            int kp = J1[2] | J1[3] << 8; if (kp >= NPLAYERS) continue;
            const uint8_t *K1 = b.d + DS_K + kp * DS_KSZ, *Kr = g.w.riv.K[kp];
            nr++;
            for (int k = 0; k < DS_JSZ; k++) if (J1[k] != Jr[k]) { if (nj++ < 12) printf("    J%d+0x%X : G1 %02x remake %02x\n", p, k, J1[k], Jr[k]); }
            for (int k = 0; k < DS_KSZ; k++) if (K1[k] != Kr[k]) { if (nk++ < 12) printf("    K%d+0x%X : G1 %02x remake %02x\n", kp, k, K1[k], Kr[k]); }
        }
        if (nr) printf("  concurrents : %d parcs, %d octets différents dans les fiches J, %d dans les fiches K (graine sauvée)\n", nr, nj, nk);
    }
    printf("\n  stocks :");
    for (int k = 0; k < NSTOCK; k++) printf("  %d→%d/%d", s0.stock[k], s1.stock[k], rr[0].stock[k]);
    printf("\n");
    dos_free(&a); dos_free(&b);
    return 0;
}
