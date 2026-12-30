/* otp_tic : comparaison tic par tic avec le vrai jeu.
   Usage : otp_tic <dossier DATA> <trace.trc> [détail : classe état champ]
   La trace vient de Theme Park DOS lui-même, joué dans un DOSBox modifié (tools/dos : pilot.cpp, prepare.py, pilote.py, trace.py) :
   au début de chaque tic, l'état au format des sauvegardes (table 0xB1515) ; avant chaque objet, son numéro et la graine ;
   à chaque tirage, l'adresse de l'appelant. Pour chaque tic : on importe l'état du jeu, on joue UN tic du remake (graine
   du jeu remise avant chaque objet), et on compare à l'état suivant du jeu, importé de la même façon. Un écart ne peut
   donc venir que du code de l'objet pendant ce tic (ou d'une approximation de l'import). */
#include "game.h"
#include "dosimport.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { SZ = 304668 };
typedef struct { int obj; uint32_t seed; int r0; } OSeed;
typedef struct { uint8_t s[SZ], x[64]; OSeed o[1300]; int no; uint32_t r[4000]; int nr; int ok; } Tic;
static Tic TA, TB; static int next_c = -1;
static Game g; static World wsim;

static int lit(FILE *f, Tic *t)
{
    if (next_c < 0) next_c = fgetc(f);
    if (next_c != 'S') return 0;
    if (fread(t->s, 1, SZ, f) != SZ || fread(t->x, 1, 64, f) != 64) return 0;
    t->no = t->nr = 0;
    for (;;) {
        int c = next_c = fgetc(f);
        if (c == 'O') { uint8_t b[6]; if (fread(b, 1, 6, f) != 6) return 0;
            if (t->no < 1300) t->o[t->no++] = (OSeed){ b[0] | b[1] << 8, (uint32_t)(b[2] | b[3] << 8 | b[4] << 16) | (uint32_t)b[5] << 24, t->nr }; }
        else if (c == 'R') { uint8_t b[4]; if (fread(b, 1, 4, f) != 4) return 0; if (t->nr < 4000) t->r[t->nr++] = (uint32_t)(b[0] | b[1] << 8 | b[2] << 16) | (uint32_t)b[3] << 24; }
        else if (c == 'E') continue;
        else break;
    }
    return 1;
}

typedef struct { const char *n; int off, sz; } Ch;
#define C(f) { #f, (int)offsetof(Obj, f), (int)sizeof(((Obj *)0)->f) }
static const Ch CH[] = { C(cls), C(state), C(saved), C(sub), C(x), C(y), C(dir), C(speed), C(steps), C(frame), C(link), C(next), C(follower), C(gx), C(gy),
    C(bx), C(by), C(bdir), C(detour), C(dx), C(dy), C(type), C(happy), C(food), C(drink), C(nausea), C(rides), C(carry), C(drop), C(mood), C(money), C(stay),
    C(born), C(last), C(since), C(ridden), C(owned), C(in_park), C(variant), C(pause_cd), C(resume), C(calls), C(bubble), C(bubble_timer), C(carry_anim),
    C(model), C(phase), C(timer), C(delay), C(ride_time), C(seats), C(aboard), C(depart), C(loops), C(nrides), C(wear), C(carried), C(served), C(prizes), C(owed),
    C(waiting), C(head), C(open), C(mech), C(player), C(serv_frame), C(show_idx), C(show_frame), C(nobub), C(fount), C(decor_t), C(qflag), C(cash), C(umbrella), C(tnext), C(tile) };
enum { NC = sizeof CH / sizeof CH[0] };
static long val(const Obj *o, const Ch *c)
{
    const uint8_t *p = (const uint8_t *)o + c->off;
    if (c->sz == 1) return *p;
    if (c->sz == 2) { int16_t v; memcpy(&v, p, 2); return v; }
    int32_t v; memcpy(&v, p, 4); return v;
}
static long hist[64][100][NC + 1], pas[64][100]; static char ex[64][100][NC + 1][110];
static int d_cls = -1, d_st = -1; static const char *d_f; static int d_n;

/* parc, concurrents, pays, carte : comparés champ par champ après chaque tic */
#define PK(f) { "park." #f, (int)offsetof(World, park.f), (int)sizeof(((World *)0)->park.f), 0 }
#define PA(f) { "park." #f, (int)offsetof(World, park.f), (int)sizeof(((World *)0)->park.f[0]), (int)(sizeof(((World *)0)->park.f) / sizeof(((World *)0)->park.f[0])) }
#define WA(f) { #f, (int)offsetof(World, f), (int)sizeof(((World *)0)->f[0]), (int)(sizeof(((World *)0)->f) / sizeof(((World *)0)->f[0])) }
typedef struct { const char *n; int off, sz, len; } Gl;
static const Gl GL[] = { PK(money), PK(loan), PK(committed), PK(prev_money), PK(profit), PK(open), PK(entry_price), PK(happy_hi), PK(happy_lo), PK(fw), PK(present),
    PK(year_visitors), PK(nrides), PK(ntoilets), PK(intruders), PK(ndecor), PK(lakes), PK(excite_sum), PK(seats_sum), PK(games_sum), PK(last_bus), PK(bus_level),
    PK(bus_cap), PK(size_s), PK(factor), PK(hunger), PK(dirtiness), PK(contagion), PK(tolerance), PK(rep), PK(rep_prev), PK(happy_out), PK(leaver_rides), PK(leavers),
    PK(penalty), PK(dirt), PK(toilet_use), PK(last_intruders), PK(value), PA(build_spend), PK(shares_total), PK(shares_avail), PK(share_price), PK(share_prev),
    PK(bankrupt_years), PK(warehouse_cap), PK(up_level), PK(nledger), PK(led_open), PK(m_income), PK(m_expense), PK(m_entries), PK(m_shops), PK(m_wages),
    { "park.hist", (int)offsetof(World, park.hist), 4, 216 }, { "park.ghist", (int)offsetof(World, park.ghist), 4, 324 },
    PA(res_budget), PA(res_points), PA(res_spent), PA(res_cost), PA(res_done), PK(price_pct), PA(wage), PK(wage_idx), PK(supply_idx), PK(t_wage), PK(t_supply), PK(fired),
    PK(strike), PK(fail_w), PK(fail_s), PK(res_done_pts), PK(destroyed), PK(bus_avg), WA(r_cost), WA(r_seats), WA(r_rel), WA(r_excite), WA(r_dur),
    WA(r_avail), WA(r_version), WA(s_avail), WA(s_cost), WA(d_avail), WA(st_level), WA(c_infl), WA(c_int), WA(c_tax), { "peep_base", (int)offsetof(World, peep_base), 2, 0 } };
enum { NG = sizeof GL / sizeof GL[0] };
static long gn[NG], jn[0x222], kn[0x250], mapn; static char gx[NG][120], jx[0x222][90], kx[0x250][90], mapx[120];
static long gv(const World *w, const Gl *g, int k)
{
    const uint8_t *p = (const uint8_t *)w + g->off + k * g->sz;
    if (g->sz == 1) return *p;
    if (g->sz == 2) { int16_t v; memcpy(&v, p, 2); return v; }
    int32_t v; memcpy(&v, p, 4); return v;
}
static void globals(const World *r, const World *d)
{
    for (int i = 0; i < NG; i++) for (int k = 0; k < (GL[i].len ? GL[i].len : 1); k++) {
        long a = gv(d, &GL[i], k), b = gv(r, &GL[i], k);
        if (a != b && !gn[i]++) snprintf(gx[i], sizeof gx[0], "c%d [%d] jeu %ld remake %ld", r->clock, k, a, b);
    }
    for (int p = 1; p < NPLAYERS; p++) {                       /* la fiche 0 vit dans Park */
        for (int k = 0; k < 0x222; k++) if (r->riv.J[p][k] != d->riv.J[p][k] && !jn[k]++) snprintf(jx[k], sizeof jx[0], "c%d joueur %d jeu %d remake %d", r->clock, p, d->riv.J[p][k], r->riv.J[p][k]);
        for (int k = 0; k < 0x250; k++) if (r->riv.K[p][k] != d->riv.K[p][k] && !kn[k]++) snprintf(kx[k], sizeof kx[0], "c%d parc %d jeu %d remake %d", r->clock, p, d->riv.K[p][k], r->riv.K[p][k]);
    }
    for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++)
        if (r->map[y][x].type != d->map[y][x].type && (getenv("OTP_CARTE") ? printf("c%d case %d,%d jeu %d remake %d\n", r->clock, x, y, d->map[y][x].type, r->map[y][x].type) : 0, !mapn++)) snprintf(mapx, sizeof mapx, "c%d case %d,%d jeu %d remake %d", r->clock, x, y, d->map[y][x].type, r->map[y][x].type);
}

/* graines : le nombre de tirages de chaque objet */
static int k_seed, prev_obj, prev_cls, prev_st; static uint32_t n0; static uint8_t st0[MAX_OBJ], cl0[MAX_OBJ];
static int dos_draws(int k) { return (k + 1 < TA.no ? TA.o[k + 1].r0 : TA.nr) - TA.o[k].r0; }
static void note(int cls, int st, int f, const char *t) { cls &= 63; st %= 100; if (!hist[cls][st][f]++) snprintf(ex[cls][st][f], sizeof ex[0][0][0], "%s", t); }
static void hook(Sim *s, int i)
{
    World *w = s->w; char t[110];
    if (prev_obj > 0) {
        int mine = (int)(s->rnd_count - n0), dos = dos_draws(k_seed);
        if (mine != dos) {
            int q = snprintf(t, sizeof t, "c%d o%d tirages jeu %d remake %d :", w->clock, prev_obj, dos, mine);
            for (int j = 0; j < dos && j < 6 && q < 100; j++) q += snprintf(t + q, sizeof t - (size_t)q, " %x", TA.r[TA.o[k_seed].r0 + j]);
            note(prev_cls, prev_st, NC, t);
            if (prev_cls == d_cls && prev_st == d_st && d_f && !strcmp(d_f, "tirages") && d_n++ < 40) puts(t);
        }
    } else if (prev_obj == 0 && TA.no) {
        int mine = (int)(s->rnd_count - n0), dos = TA.o[0].r0;
        if (mine != dos) { int q = snprintf(t, sizeof t, "c%d avant les objets : jeu %d remake %d :", w->clock, dos, mine);
            for (int j = 0; j < dos && j < 6 && q < 100; j++) q += snprintf(t + q, sizeof t - (size_t)q, " %x", TA.r[j]);
            note(0, 0, NC, t); }
    }
    prev_obj = -1;
    if (i >= MAX_OBJ) return;
    for (int k = 0; k < TA.no; k++) if (TA.o[k].obj == i) { k_seed = k; prev_obj = i; prev_cls = w->o[i].cls; prev_st = w->o[i].state; w->rng = TA.o[k].seed; break; }
    if (prev_obj < 0 && w->o[i].cls != CL_FREE) { prev_obj = -1; }
    n0 = s->rnd_count;
}

int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    if (argc > 5) { d_cls = atoi(argv[3]); d_st = atoi(argv[4]); d_f = argv[5]; }
    if (game_init(&g, argv[1])) return 2;
    FILE *f = fopen(argv[2], "rb"); if (!f || !lit(f, &TA)) { fprintf(stderr, "trace illisible\n"); return 2; }
    int n = 0;
    while (lit(f, &TB)) {
        DosSave a = { TA.s, SZ }, b = { TB.s, SZ };
        dos_import(&g.sim, &a, 4, NULL);
        g.w.wcount = TA.x[0x21]; g.w.weather = TA.x[0x1C]; g.w.wind = (int8_t)TA.x[0x1B];     /* 0xB14D1, 0xB14CC, 0xB14CB : absents des sauvegardes */
        g.w.wstart = (int32_t)(TA.x[0x1D] | TA.x[0x1E] << 8 | TA.x[0x1F] << 16 | (uint32_t)TA.x[0x20] << 24);
        if (n) { g.w.riv.conj2 = wsim.riv.conj2; g.w.park.econ_idx = wsim.park.econ_idx; }   /* 0xD668E, 0xD668C : idem, gardés du tic d'avant */
        for (int i = 1; i < MAX_OBJ; i++) { st0[i] = g.w.o[i].state; cl0[i] = g.w.o[i].cls; }
        g.sim.trace = hook; prev_obj = 0; n0 = g.sim.rnd_count;
        game_tick(&g);
        g.sim.trace = NULL; wsim = g.w;
        dos_import(&g.sim, &b, 4, NULL);
        globals(&wsim, &g.w);
        for (int i = 1; i < MAX_OBJ; i++) {
            const Obj *r = &wsim.o[i], *d = &g.w.o[i];
            if (r->cls == CL_FREE && d->cls == CL_FREE) continue;
            pas[cl0[i] & 63][st0[i] % 100]++;
            for (int k = 0; k < NC; k++) {
                long vr = val(r, &CH[k]), vd = val(d, &CH[k]);
                if (vr == vd) continue;
                if (cl0[i] == CL_STAFF && (!strcmp(CH[k].n, "timer") || !strcmp(CH[k].n, "steps")) && (r->timer == d->steps || r->steps == d->steps)) continue;   /* +0x14 : l'un ou l'autre côté remake */
                char t[110]; snprintf(t, sizeof t, "c%d o%d avant %ld jeu %ld remake %ld (état -> jeu %d remake %d)", wsim.clock, i, 0L, vd, vr, d->state, r->state);
                note(cl0[i], st0[i], k, t);
                if (cl0[i] == d_cls && st0[i] == d_st && d_f && !strcmp(d_f, CH[k].n) && d_n++ < 40) puts(t);
                if (r->cls != d->cls) break;
            }
        }
        n++; TA = TB;
    }
    printf("%d tics comparés\n", n);
    if (d_f) return 0;
    for (int i = 0; i < NG; i++) if (gn[i]) printf("PARC %6ld  %-20s %s\n", gn[i], GL[i].n, gx[i]);
    for (int k = 0; k < 0x222; k++) if (jn[k]) printf("PARC %6ld  J+0x%-3x %s\n", jn[k], k, jx[k]);
    for (int k = 0; k < 0x250; k++) if (kn[k]) printf("PARC %6ld  K+0x%-3x %s\n", kn[k], k, kx[k]);
    if (mapn) printf("PARC %6ld  carte %s\n", mapn, mapx);
    for (int c = 0; c < 64; c++) for (int s = 0; s < 100; s++) for (int k = 0; k <= NC; k++)
        if (hist[c][s][k]) printf("%6ld / %6ld  cl %2d ét %2d %-12s %s\n", hist[c][s][k], pas[c][s], c, s, k == NC ? "TIRAGES" : CH[k].n, ex[c][s][k]);
    return 0;
}
