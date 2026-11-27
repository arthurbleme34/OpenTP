/* Test sans fenêtre : joue un scénario et écrit des captures complètes (monde + interface)
   en PPM, avec un rastériseur logiciel et la police bitmap de secours.
   Usage : otp_headless <dossier DATA> <dossier sortie> */
#include "game.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t canvas[UI_REF_W * UI_REF_H];

static void blend(int x, int y, uint32_t c)
{
    if (x < 0 || y < 0 || x >= UI_W || y >= UI_H) return;
    uint32_t a = c >> 24, d = canvas[y * UI_W + x];
    if (a == 0) return;
    uint32_t r = (((c >> 16) & 255) * a + ((d >> 16) & 255) * (255 - a)) / 255;
    uint32_t gg = (((c >> 8) & 255) * a + ((d >> 8) & 255) * (255 - a)) / 255;
    uint32_t b = ((c & 255) * a + (d & 255) * (255 - a)) / 255;
    canvas[y * UI_W + x] = 0xFF000000u | r << 16 | gg << 8 | b;
}

static uint32_t lerp_col(uint32_t a, uint32_t b, int j, int n)
{
    if (n <= 1) return a;
    uint32_t r = 0;
    for (int k = 0; k < 32; k += 8) { int ca = (a >> k) & 255, cb = (b >> k) & 255; r |= (uint32_t)(ca + (cb - ca) * j / (n - 1)) << k; }
    return r;
}

static void fill_round(int x, int y, int w, int h, int r, uint32_t c, uint32_t c2)
{
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    for (int j = 0; j < h; j++) {
        uint32_t c0 = c; if (c2) c = lerp_col(c0, c2, j, h);
        int inset = 0;
        int dy = j < r ? r - j : j >= h - r ? j - (h - r - 1) : 0;
        if (dy) { while (inset < r && (r - inset) * (r - inset) + dy * dy > r * r) inset++; }
        for (int i = inset; i < w - inset; i++) blend(x + i, y + j, c);
        c = c0;
    }
}

static uint32_t text_col;
static void plot(void *ctx, int x, int y, int w, int h) { (void)ctx; for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) blend(x + i, y + j, text_col); }

static void draw_ui(Game *g)
{
    Ui *u = &g->ui;
    for (int i = 0; i < u->ncmds; i++) {
        UiCmd *c = &u->cmds[i];
        if (c->type == UC_RECT) fill_round(c->x, c->y, c->w, c->h, c->radius, c->color, c->color2);
        else if (c->type == UC_TEXT) {
            int w = ui_bitmap_measure(NULL, c->text, c->size, c->font);
            int x = c->align == ALIGN_CENTER ? c->x - w / 2 : c->align == ALIGN_RIGHT ? c->x - w : c->x;
            text_col = c->color;
            ui_bitmap_text(c->text, x, c->y, c->size, plot, NULL);
        } else if (c->type == UC_TILE && c->image >= 0 && c->image < u->nimages) {
            ImageRGBA *im = &u->images[c->image]; int s = c->size > 0 ? c->size : 1;
            for (int j = 0; j < c->h; j++)
                for (int i2 = 0; i2 < c->w; i2++) {
                    uint32_t p = im->px[((j / s) % im->h) * im->w + (i2 / s) % im->w];
                    if (p >> 24) blend(c->x + i2, c->y + j, p);
                }
        } else if (c->type == UC_IMAGE && c->image >= 0 && c->image < u->nimages) {
            ImageRGBA *im = &u->images[c->image];
            for (int j = 0; j < c->h; j++)
                for (int i2 = 0; i2 < c->w; i2++) {
                    uint32_t p = im->px[(j * im->h / c->h) * im->w + i2 * im->w / c->w];
                    if (p >> 24) blend(c->x + i2, c->y + j, p);
                }
        }
    }
}

static void shot(Game *g, const char *dir, const char *name)
{
    for (int y = 0; y < UI_H; y++)
        for (int x = 0; x < UI_W; x++) {
            int z = game_world_scale(g);
            uint8_t c = x / z < WORLD_W && y / z < WORLD_H ? g->fb.px[(y / z) * WORLD_W + x / z] : 0;
            canvas[y * UI_W + x] = 0xFF000000u | (uint32_t)g->vpal.rgb[c*3] << 16 | (uint32_t)g->vpal.rgb[c*3+1] << 8 | g->vpal.rgb[c*3+2];
        }
    draw_ui(g);
    char path[1024]; snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6\n%d %d\n255\n", UI_W, UI_H);
    for (int i = 0; i < UI_W * UI_H; i++) { uint8_t px[3] = { canvas[i] >> 16, canvas[i] >> 8, canvas[i] }; fwrite(px, 1, 3, f); }
    fclose(f);
}

static void frame(Game *g, int mx, int my, int pressed)
{
    g->ui.mx = mx; g->ui.my = my; g->ui.pressed = pressed; g->ui.down = pressed; g->ui.rpressed = 0; g->ui.wheel = 0;
    game_frame(g);
}

static void ride_with_queue(Game *g, int model, int ax, int ay)
{
    Sim *s = &g->sim;
    int r = place_ride(s, model, ax, ay);
    if (r <= 0) { printf("  attraction %d : pose refusée (%d)\n", model, r); return; }
    place_door(s, r, ax - 1, ay + 2);            /* entrée */
    place_door(s, r, ax - 2, ay + 2);            /* sortie */
    place_queue(s, ax - 1, ay + 2); place_queue(s, ax - 1, ay + 3);
    place_path(s, ax - 2, ay + 1); place_path(s, ax - 2, ay + 2); place_path(s, ax - 2, ay + 3);
    Obj *o = &g->w.o[r];
    printf("  attraction %-2d en (%d,%d) : entrée %s, sortie %s ; objet (%d,%d) sous (%d,%d), guichet (%d,%d) côté %d, sortie (%d,%d) côté %d\n", model, ax, ay, o->door ? "oui" : "NON", o->exitdoor ? "oui" : "NON",
           o->x >> 8, o->y >> 8, o->x & 255, o->y & 255, g->w.o[o->door].ax, g->w.o[o->door].ay, g->w.o[o->door].dir, o->bx, o->by, o->bdir);
    for (int y = ay - 4; y <= ay + 3; y++) { printf("     %2d:", y); for (int x = ax - 5; x <= ax + 1; x++) printf(" %3d", g->w.map[y][x].type); printf("\n"); }
}

static void report(Game *g, const char *when)
{
    Park *p = &g->w.park;
    int day, month, year; day_month_year(&g->sim, &day, &month, &year);
    int counts[100] = { 0 }, staff = 0;
    for (int i = 1; i < MAX_OBJ; i++) {
        if (g->w.o[i].cls == CL_PEEP && g->w.o[i].state < 100) counts[g->w.o[i].state]++;
        if (g->w.o[i].cls == CL_STAFF) staff++;
    }
    printf("[%s] %d/%d/an %d  argent %ld  prêt %ld  présents %d  entrées %ld  dernier bus %d  contents %d moyens %d mécontents %d  saleté %ld  toilettes %ld  employés %d\n",
           when, day, month + 1, year, (long)p->money, (long)p->loan, p->present, (long)p->total_visitors, p->last_bus,
           p->n_happy, p->n_meh, p->n_unhappy, (long)p->dirt, (long)p->toilet_use, staff);
    printf("   états :");
    for (int k = 0; k < 100; k++) if (counts[k]) printf(" %d×%d", k, counts[k]);
    printf("\n");
    for (int i = 1; i < MAX_OBJ; i++) {
        Obj *o = &g->w.o[i];
        if (o->cls == CL_RIDE) printf("   attraction %-2d : transportés %ld, tours %d, usure %ld, phase %d, file %ld, ouverte %d\n", o->model, (long)o->carried, o->nrides, (long)o->wear, o->phase, (long)o->waiting, o->open);
        if (o->cls == CL_SHOP) printf("   boutique %-2d : clients %ld, lots %ld\n", o->model, (long)o->served, (long)o->prizes);
        if (o->cls == CL_STAFF) printf("   employé type %d : état %d, compteur %d\n", o->type, o->state, o->count_b);
    }
}

static int show_ride;
int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage: %s DATA OUT [ticks]\n", argv[0]); return 1; }
    static Game g;
    int r = game_init(&g, argv[1]);
    if (r) { fprintf(stderr, "échec du chargement (%d)\n", r); return 1; }
    long ticks = argc > 3 ? atol(argv[3]) : 12000;
    char sp[1024]; snprintf(sp, sizeof sp, "%s/test.sav", argv[2]); remove(sp);
    game_set_save_path(&g, sp);
    const Rules *R = &g.rules;
    printf("%d modèles d'attraction, %d de boutique, %d types d'employés, %d décors ; %d éléments de menu\n",
           R->nride, R->nshop, R->nstaff, R->ndecor, g.ndefs);
    for (int i = 0; i < R->nride; i++)
        printf("  A%-2d %-22s coût %6d places %2d excit %2d fiab %3d durée %4d mode %2d dispo %d\n", i, lang_get(&g.lang, R->ride[i].lang),
               R->ride[i].cost, R->ride[i].seats, R->ride[i].excite, R->ride[i].rel, R->ride[i].dur, R->ride[i].mode, R->ride[i].avail);
    for (int i = 0; i < R->nshop; i++)
        printf("  B%-2d %-22s coût %6d cases %d prix %3d valeur %4d stock %2d dispo %d\n", i, lang_get(&g.lang, R->shop[i].lang),
               R->shop[i].cost, R->shop[i].ntiles, R->shop[i].price, R->shop[i].value, R->shop[i].stock, R->shop[i].avail);

    for (int i = 0; i < 30; i++) frame(&g, 200, 380, 0);
    shot(&g, argv[2], "ui_menu");
    g.new_diff = 0; g.new_mode = 2;
    g.form_init = 1; g.new_mode = 2; g.new_diff = 1; g.new_vis = 1; g.new_rivals = 2; g.new_force = 1;
    snprintf(g.np_name, sizeof g.np_name, "Joueur"); snprintf(g.np_park, sizeof g.np_park, "Parc des Merveilles");
    g.screen = SCREEN_SETUP; g.ui.focus = 3; frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_setup");
    g.screen = SCREEN_WORLD; g.sel_country = 21; frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_world");
    for (int i = 0; i < g.rules.ncountry; i++) if (!g.rules.country[i].land) g.sel_country = i;
    g.new_mode = 1; g.new_diff = 0; g.new_vis = 0;
    if (getenv("OTP_MODE")) g.new_mode = atoi(getenv("OTP_MODE"));
    if (getenv("OTP_RIVALS")) g.new_rivals = atoi(getenv("OTP_RIVALS"));      /* la suite du test garde ses réglages habituels */
    game_new(&g);
    g.w.park.open = 1;
    printf("partie : argent %ld, prêt %ld\n", (long)g.w.park.money, (long)g.w.park.loan);
    Sim *s = &g.sim;
    /* allées */
    for (int x = 18; x <= 46; x++) place_path(s, x, 50);
    for (int x = 24; x <= 46; x++) place_path(s, x, 54);
    for (int y = 51; y <= 53; y++) place_path(s, 32, y);   /* liaison avec les voies d'entrée (31/33, 54-59) */
    /* trois attractions disponibles au départ (plus une débloquée pour le test) */
    int models[3] = { -1, -1, -1 }, nm = 0;
    for (int i = 0; i < R->nride && nm < 3; i++) if (g.w.r_avail[i] && R->ride[i].mode == 2 && R->ride[i].ntiles == 16) models[nm++] = i;
    for (int i = 0; i < R->nride && nm < 3; i++) if (!g.w.r_avail[i] && R->ride[i].mode == 2 && R->ride[i].ntiles == 16) { g.w.r_avail[i] = 1; models[nm++] = i; }
    int ax[3] = { 27, 35, 43 };
    for (int k = 0; k < nm; k++) ride_with_queue(&g, models[k], ax[k], 46);
    {   /* 0x28E5A : une file posée à côté d'une entrée libre la fait tourner vers elle */
        int r = place_ride(s, 14, 52, 46);
        if (r > 0) { place_door(s, r, 51, 48); place_door(s, r, 50, 48);
            int d0 = g.w.o[g.w.o[r].door].dir; place_queue(s, 52, 47);
            printf("  château mou : guichet (%d,%d) côté %d -> file posée en (52,47) -> côté %d\n", g.w.o[g.w.o[r].door].ax, g.w.o[g.w.o[r].door].ay, d0, g.w.o[g.w.o[r].door].dir); }
    }
    for (int i = 1; i < MAX_OBJ; i++)        /* panneau au carrefour (32,50) vers la dernière attraction */
        if (g.w.o[i].cls == CL_RIDE && g.w.o[i].model == models[nm - 1]) {
            int ok = place_sign(s, 32, 50, i);
            printf("  panneau (32,50) -> attraction %d : %s, sens %d\n", models[nm - 1], ok ? "posé" : "REFUSÉ", g.w.o[sign_at(s, 32, 50)].sign_dir[0]);
        }
    {   /* rivière (0x29340 / 0x3006A) : boucle creusée d'abord, station (12,47) contre elle (entrée au sud, sortie à l'est) */
        for (int x = 10; x < 18; x++) place_path(s, x, 50);
        g.w.r_avail[7] = 1;
        static const int8_t L[][2] = { {12,46},{12,45},{12,44},{12,43},{11,43},{10,43},{9,43},{9,44},{9,45},{9,46},{9,47},{10,47},{11,47},{11,46} };
        int ok = 0; for (int k = 0; k < 14; k++) ok += place_water(s, L[k][0], L[k][1]);
        int r = place_ride(s, 7, 12, 47);
        if (r > 0) {
            place_queue(s, 12, 48); place_queue(s, 12, 49);
            place_path(s, 13, 48); place_path(s, 13, 49);
            printf("  rivière : station %d, eau %d/14, entrée (%d,%d) sens %d, sortie (%d,%d)\n", r, ok,
                   g.w.o[g.w.o[r].door].ax, g.w.o[g.w.o[r].door].ay, g.w.o[g.w.o[r].door].dir, g.w.o[r].bx, g.w.o[r].by);
            for (int y = 42; y <= 48; y++) { printf("     %2d:", y); for (int x = 8; x <= 13; x++) printf(" %3d", g.w.map[y][x].type); printf("\n"); }
        } else printf("  rivière : pose refusée %d (eau %d)\n", r, ok);
    }
    {   /* circuit auto (0x29686 / 0x30480) : boucle d'abord, station (17,47) */
        g.w.r_avail[8] = 1;
        static const int8_t L[][2] = { {17,46},{17,45},{17,44},{17,43},{16,43},{15,43},{14,43},{14,44},{14,45},{14,46},{14,47},{15,47},{16,47},{16,46} };
        int ok = 0; for (int k = 0; k < 14; k++) ok += place_kart(s, L[k][0], L[k][1]);
        int r = place_ride(s, 8, 17, 47);
        if (r > 0) { place_queue(s, 17, 48); place_queue(s, 17, 49); place_path(s, 18, 48); place_path(s, 18, 49); }
        printf("  circuit auto : station %d, piste %d/14\n", r, ok);
    }
    {   /* montagnes russes : station (56,47) orientation 2 -> 5 pièces en (54..58, 46), entrée au sud, sortie à l'est */
        g.w.r_avail[9] = 1;
        int r = place_ride(s, 9, 56, 47);
        if (r > 0) {
            static const int8_t L[][2] = { {53,46},{53,45},{53,44},{53,43},{54,43},{55,43},{56,43},{57,43},{58,43},{59,43},{59,44},{59,45},{59,46} };
            int ok = 0; for (int k = 0; k < 13; k++) ok += place_track(s, r, L[k][0], L[k][1]) > 0;
            int hr = 0;
            g.w.r_avail[10] = 1;
            int lp = place_loop(s, 10, 53, 43);               /* refusé : (53,43) est un virage */
            int lp2 = place_loop(s, 10, 55, 46);              /* refusé : pièces de la station (bloquées) */
            int lp3 = place_loop(s, 10, 54, 43);              /* accepté : 54..56 droites à plat */
            for (int k = 0; k < 2; k++) hr += track_height(s, 59, 45, +1);
            printf("  looping : virage %d, station %d, ok %d (formes %d %d %d)\n", lp, lp2, lp3,
                   g.w.o[track_at(s, 54, 43)].state, g.w.o[track_at(s, 55, 43)].state, g.w.o[track_at(s, 56, 43)].state);
            if (getenv("OTP_UNLOOP")) {   /* 0x2C6B8 / 0x2C913 : 1 = pièce voisine (53,43) retirée, 2 = pièce du looping (55,43) */
                int bs = g.w.park.build_spend[0], nc = g.w.r_count[10], u = atoi(getenv("OTP_UNLOOP"));
                int rr = u == 1 ? remove_track(s, 53, 43) : remove_track(s, 55, 43);
                int t53 = track_at(s, 53, 43), t52 = track_at(s, 53, 44);
                printf("  retrait %d : %d, formes %d %d %d, (53,43) %d, (53,44) forme %d, compteur %d -> %d, J+0x37 %+d\n", u, rr,
                       g.w.o[track_at(s, 54, 43)].state, g.w.o[track_at(s, 55, 43)].state, g.w.o[track_at(s, 56, 43)].state,
                       t53 ? g.w.o[t53].state : -1, t52 ? g.w.o[t52].state : -1, nc, g.w.r_count[10], g.w.park.build_spend[0] - bs);
            }
            place_queue(s, 56, 48); place_queue(s, 56, 49);
            for (int x = 47; x <= 57; x++) place_path(s, x, 50);
            place_path(s, 57, 48); place_path(s, 57, 49);
            int e = coaster_open(s, r);
            printf("  montagnes russes : station %d, pièces %d/13, bosse %d, ouverture %d, voitures %d, entrée sens %d, sortie (%d,%d)\n",
                   r, ok, hr, e, g.w.o[r].seats, g.w.o[g.w.o[r].door].dir, g.w.o[r].bx, g.w.o[r].by);
        } else printf("  montagnes russes : refusée %d\n", r);
    }
    if (getenv("OTP_SHOW")) {   /* spectacle (mode 0x1E) posé pour la capture */
        int sm = atoi(getenv("OTP_SHOW"));
        g.w.r_avail[sm] = 1;
        int r = place_ride(s, sm, 20, 30);
        printf("  spectacle %d : %d (cases %d)\n", sm, r, g.rules.ride[sm].ntiles);
        show_ride = r;
    }
    {   /* monorail : 2 stations sur une boucle (rangées 35 et 39, colonnes 37 et 46) */
        g.w.r_avail[18] = 1;
        int a = place_ride(s, 18, 40, 36), b = place_ride(s, 18, 42, 40);
        static const int8_t L[][2] = { {43,35},{44,35},{45,35},{46,35},{46,36},{46,37},{46,38},{46,39},{45,39},
                                       {37,35},{37,36},{37,37},{37,38},{37,39},{38,39},{39,39} };
        int ok = 0; for (int k = 0; k < 16; k++) ok += a > 0 && place_track(s, a, L[k][0], L[k][1]) > 0;
        for (int x = 40; x <= 48; x++) place_path(s, x, 42);
        for (int y = 43; y <= 49; y++) place_path(s, 48, y);
        place_queue(s, 42, 41);
        place_path(s, 43, 41); place_path(s, 41, 37); place_path(s, 41, 38);
        int e = a > 0 ? coaster_open(s, a) : -9;
        int nc = 0; for (int k = 1; k < MAX_OBJ; k++) if (g.w.o[k].cls == CL_CAR && g.w.o[k].link > 0 && g.w.o[g.w.o[k].link].model == 18) nc++;
        printf("  monorail : stations %d %d, pièces %d/16, ouverture %d, voitures %d, chaîne %d -> %d\n", a, b, ok, e, nc,
               a > 0 ? g.w.o[a].lp_list : 0, a > 0 ? g.w.o[g.w.o[a].lp_list].lp_next : 0);
        if (getenv("OTP_MONODEM") && a > 0 && b > 0) {   /* 0x31748 : démolition d'une station, la ligne continue */
            for (int t = 0; t < 3000; t++) game_tick(&g);
            int st = atoi(getenv("OTP_MONODEM")) == 1 ? a : b, other = st == a ? b : a;
            demolish(s, st);
            int np = 0, nl = 0, ncar = 0;
            for (int k = 1; k < MAX_OBJ; k++) {
                if (g.w.o[k].cls == CL_TRACK) { np++; if (g.w.o[k].link == other) nl++; }
                if (g.w.o[k].cls == CL_CAR && g.w.o[k].link == other) ncar++;
            }
            printf("  monorail démoli %d : autre station %d ouverte %d, chaîne %d -> %d, pièces %d (liées à elle %d), ses voitures %d\n",
                   st, other, g.w.o[other].open, g.w.o[other].lp_list, g.w.o[other].lp_next, np, nl, ncar);
            for (int t = 0; t < 3000; t++) game_tick(&g);
            printf("  après 3000 tops : autre station ouverte %d\n", g.w.o[other].open);
        }
    }
    {   /* équipements : haie en L, lac 3 × 3, fontaine */
        int fm = -1, lm = -1, om = -1;
        for (int k = 0; k < g.rules.ndecor; k++) {
            if (g.rules.decor[k].tool == 1 && fm < 0) fm = k;
            if (g.rules.decor[k].tool == 12) lm = k;
            if (g.rules.decor[k].kind == 4) om = k;
        }
        int nf = 0;
        for (int x = 2; x <= 6; x++) nf += place_fence(s, fm, x, 40);
        for (int y = 41; y <= 43; y++) nf += place_fence(s, fm, 6, y);
        int lk = place_lake(s, lm, 3, 46, 0), fo = place_toilet(s, om, 4, 52);
        printf("  équipements : haie %d/8, lac %d (cases %d), fontaine %d\n", nf, lk, g.w.park.lakes, fo);
        for (int y = 39; y <= 48; y++) { printf("     %2d:", y); for (int x = 1; x <= 7; x++) printf(" %3d", g.w.map[y][x].type); printf("\n"); }
    }
    /* boutiques : glaces et coffee shop au nord de l'allée, tir aux canards au sud de y 54 */
    printf("  boutique 0 : %d\n", place_shop(s, 0, 20, 49));
    printf("  boutique 6 : %d\n", place_shop(s, 6, 45, 53));
    printf("  boutique 14 : %d\n", place_shop(s, 14, 28, 53));
    { int ok = 0; for (int y = 49; y > 44 && ok <= 0; y--) for (int x = 23; x < 44 && ok <= 0; x++) { ok = place_shop(s, 8, x, y); if (ok > 0) printf("  boutique 8 (ballons) en (%d,%d)\n", x, y); } }
    g.w.s_avail[4] = 1; printf("  boutique 4 : %d\n", place_shop(s, 4, 36, 53));
    printf("  toilettes : %d\n", place_toilet(s, 16, 30, 51));
    int e1 = hire_staff(s, 1, 31, 52), e2 = hire_staff(s, 2, 25, 50), e3 = hire_staff(s, 4, 33, 52), e4 = hire_staff(s, 8, 35, 51);
    printf("  mécanicien : %d, nettoyeur : %d, artiste : %d, garde : %d\n", e1, e2, e3, e4);
    report(&g, "construit");
    g.w.camx = 32 * 24 + 50 * 8 - 330; g.w.camy = 50 * 16 - 220;
    static long nsfx[64];
    static int nshot = 0;
    for (long t = 1; t <= ticks; t++) {
        game_tick(&g);
        if (getenv("OTP_STRIKE") && t % 500 == 0 && t > 41000 && t < 46000) {   /* diagnostic : personnel en grève */
            int a = 0, b = 0, c = 0; for (int k = 1; k < MAX_OBJ; k++) if (g.w.o[k].cls == CL_STAFF) {
                Obj *o = &g.w.o[k]; if (o->state == S_STRIKE_GO) a++; else if (o->state == S_STRIKE) { b++; if (t % 2000 == 0) printf("   gréviste %d en (%d,%d), rassemblement (%d,%d)\n", k, o->x >> 8, o->y >> 8, g.w.meet_x, g.w.meet_y); } else if (o->state == S_STRIKE_BACK) a += 100; else c++; }
            printf("[t=%ld] grève : %d en route, %d rassemblés, %d autres\n", t, a, b, c); }
        if (getenv("OTP_RIV") && t % 12000 == 11999) {    /* diagnostic : concurrents */
            Rivals *R = &g.w.riv;
            printf("[t=%ld] concurrents (formulaire %d) :\n", t, g.w.park.rivals);
            for (int k = 0; k < NPLAYERS; k++) { uint8_t *J = R->J[k], *K = R->K[k]; if (!J[0]) continue;
                int32_t money, loan, price, vis, hap; int16_t tot, av, pres; memcpy(&money, J + 10, 4); memcpy(&loan, J + 0x12, 4);
                memcpy(&price, K + 0x66, 4); memcpy(&tot, K + 0x62, 2); memcpy(&av, K + 0x60, 2); memcpy(&pres, K + 0x1F, 2); memcpy(&hap, K + 0xAE, 4);
                int16_t y; memcpy(&y, K + 0x35, 2); (void)vis;
                printf("  %2d type %d pays %3d argent %8d prêt %7d attractions %2d boutiques %2d présents %4d bonheur %5d entrée %3d cours %5d (%d/%d dispo) visiteurs an passé %d rép %d\n",
                       k, J[0], J[5], money, loan, K[0x82], K[0xE0], pres, hap, *(int16_t *)(K + 0x1D), price, av, tot, y, (int8_t)K[0x21]); } }
        if (g.w.park.aw_year > 0 && g.aw_seen != g.w.park.aw_year) {   /* récompenses de l'année */
            Park *pp = &g.w.park;
            printf("[t=%ld] récompenses an %d : sécurité %d, popularité %d, technologie %d, variété %d, ambiance %d, montagnes russes %d, coté %d, rivière %d, circuit %d ; prime %d (records h %d n %d v %d, rivière %d, circuit %d)\n",
                   t, pp->aw_year, pp->aw[0], pp->aw[1], pp->aw[2], pp->aw[3], pp->aw[4], pp->aw[6], pp->aw[7], pp->aw[8], pp->aw[5], pp->aw_prize, pp->cst_h, pp->cst_n, pp->cst_v, pp->riv_len, pp->kart_len);
            if (pp->aw_year == 1) { frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_awards"); }
            g.aw_seen = pp->aw_year;
            if (getenv("OTP_SALE") && rivals_can_sell(s)) {          /* vente aux enchères puis parc suivant */
                g.auc_on = 1; g.auc_done = 0; g.auc_bidder = -1; g.auc_left = 0x744; g.auc_last = 0; g.auc_price = rivals_sale_price(s); g.auc_paid = 0;
                long start = g.auc_price; int f = 0;
                g.aw_seen = pp->aw_year - 1;                      /* la fenêtre de fin d'année reste ouverte */
                while (!g.auc_done && f < 3000) { frame(&g, 0, 0, 0); f++; if (f == 200) shot(&g, argv[2], "ui_auction"); }
                printf("[t=%ld] enchère : mise à prix %ld, adjugé à %d pour %ld (%d images)\n", t, start, g.auc_bidder, g.auc_paid, f);
                long before = pp->money;
                if (g.auc_bidder >= 0) {
                    g.carry = rivals_settle_sale(s, g.auc_bidder, (int32_t)g.auc_paid);
                    int c = pp->country; if (c >= 0 && c < 32) { g.owned[c]++; g.nparks++; }
                    printf("   argent avant %ld, prêt %d → départ du parc suivant %ld\n", before, pp->loan, g.carry);
                    for (int i = 0; i < g.rules.ncountry; i++) if (!g.owned[i] && (long)g.rules.country[i].land * 100000 <= g.carry) { g.sel_country = i; break; }
                    game_new(&g);
                    printf("   nouveau parc : pays %d, argent %d, prêt %d, pays possédés %d\n", g.w.park.country, g.w.park.money, g.w.park.loan, g.w.park.nparks);
                    break;
                }
                g.auc_on = 0; g.aw_seen = pp->aw_year;
            }
        }
        if (g.w.neg_req) {                                /* négociation : on monte l'offre (ou rien avec OTP_NEG=0) */
            static int nneg = 0; int k = g.w.neg_req, mode = getenv("OTP_NEG") ? atoi(getenv("OTP_NEG")) : 1, up = mode == 1 || (mode == 2 && nneg > 0); nneg++;   /* 2 : échec puis accord */
            negot_start(s, k);
            int f = 0;
            while (!negot_frame(s, up ? 1 : 0) && f < 2000) {
                f++;
                if (f == 100 && nshot < 2) { frame(&g, 0, 0, 0); shot(&g, argv[2], k == 2 ? "ui_neg_w" : "ui_neg_s"); nshot++; }
            }
            printf("[t=%ld] négociation %s : %s à %d (demande %d, plancher %d), %d images\n", t, k == 2 ? "salaires" : "marchandises",
                   g.w.neg.result == 2 ? "accord" : "échec", g.w.neg.offer, g.w.neg.demand, g.w.neg.floor, f);
            if (nshot < 3) { frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_neg_end"); nshot = 3; }
            negot_close(s);
        }
        if (getenv("OTP_CYC")) for (int k = 1; k < MAX_OBJ; k++) {   /* diagnostic : liste de passagers qui boucle */
            Obj *r = &g.w.o[k]; if (r->cls != CL_RIDE) continue;
            int n = 0; for (int q = r->next; q && n < MAX_OBJ + 2; q = g.w.o[q].next) n++;
            if (n > MAX_OBJ) { printf("CYCLE t=%ld attraction %d (modèle %d) phase %d\n", t, k, r->model, r->phase);
                int q = r->next; for (int z = 0; z < 12; z++) { printf("  %d cls %d etat %d link %d next %d\n", q, g.w.o[q].cls, g.w.o[q].state, g.w.o[q].link, g.w.o[q].next); q = g.w.o[q].next; }
                return 2; }
        }
        for (int k = 0; k < g.sim.sfx_n; k++) nsfx[g.sim.sfx_q[k] & 63]++;
        g.sim.sfx_n = 0;
        if (t == ticks) { printf("  file du bus :"); for (int k = 1; k < MAX_OBJ; k++) if (g.w.o[k].cls == CL_PEEP && (g.w.o[k].state == P_BUSQ || g.w.o[k].state == P_EXIT)) printf(" %s(%d,%d)%d", g.w.o[k].state == P_BUSQ ? "F" : "M", g.w.o[k].x >> 8, g.w.o[k].y >> 8, g.w.o[k].dir); printf("\n"); }
        if (t % 1000 == 0) { int nb = 0, nq = 0; for (int k = 1; k < MAX_OBJ; k++) if (g.w.o[k].cls == CL_PEEP) { nb += g.w.o[k].state == P_BOAT || g.w.o[k].state == P_KART; } for (int k = 1; k < MAX_OBJ; k++) if (g.w.o[k].cls == CL_RIDE && (g.w.o[k].model == 7 || g.w.o[k].model == 8)) nq += g.w.o[k].carried; int cr = 0, ns = 0; for (int k = 1; k < MAX_OBJ; k++) if (g.w.o[k].cls == CL_RIDE && g.w.o[k].model == 9) { cr = g.w.o[k].carried; ns = g.w.o[k].phase; }
            int mc = 0; for (int k = 1; k < MAX_OBJ; k++) if (g.w.o[k].cls == CL_RIDE && g.w.o[k].model == 18) { mc = g.w.o[k].carried; break; } printf("  [t=%ld] monorail transportés %d\n", t, mc); printf("  [t=%ld] bateaux %d, rivière transportés %d, montagnes russes %d (phase %d)\n", t, nb, nq, cr, ns); }
        if (t >= 8000 && getenv("OTP_ACC")) for (int k = 1; k < MAX_OBJ; k++) if (g.w.o[k].cls == CL_RIDE && (g.w.o[k].model == 7 || g.w.o[k].model == 8)) g.w.o[k].wear = 0xF0;
        if (t % 2000 == 0 && t >= 8000 && getenv("OTP_ACC")) { int nf = 0, nfl = 0, ns = 0; for (int k = 1; k < MAX_OBJ; k++) { Obj *q = &g.w.o[k]; if (q->cls != CL_PEEP) continue; nf += q->state == P_FLY || q->state == P_FLY2 || q->state == P_FLY3; nfl += q->state == P_FLOOR; ns += (q->state == P_BOAT || q->state == P_KART) && q->variant == 2; }
            printf("    [t=%ld] éjectés %d, en vol %d, au sol %d, bateaux coulants / karts en tête-à-queue %d\n", t, g.w.park.ejected, nf, nfl, ns); }
        if (t % 2000 == 0) { int nq = 0, off = 0; for (int k = 1; k < MAX_OBJ; k++) { Obj *q = &g.w.o[k]; if (q->cls == CL_PEEP && q->state == P_QWAIT) { nq++; if (!(props_at(s, q->x >> 8, q->y >> 8) & TP_QUEUE)) off++; } } if (off) printf("    [t=%ld] ATTENTION : %d/%d visiteurs en file hors de la file\n", t, off, nq); }
        { static int ps = -1, nsp = 0, nun = 0; Obj *bb = &g.w.o[g.w.bus]; if (bb->state != ps) { if (bb->state == BUS_DRIVE && ps == BUS_ABSENT) nsp++; if (bb->state == BUS_UNLOAD) nun++; ps = bb->state; }
          if (t == ticks) printf("  bus : %d passages, %d arrêts ; arrêt en (%d,%d)\n", nsp, nun, g.w.stop_x, g.w.stop_y); }
        if (t == ticks && getenv("OTP_Q")) for (int k = 1; k < MAX_OBJ; k++) if (g.w.o[k].cls == CL_RIDE && g.w.o[k].model == 13) { Obj *r = &g.w.o[k]; printf("  R13 head %d (etat %d) aboard %d depart %d timer %d anim %d frame %d\n", r->head, r->head ? g.w.o[r->head].state : -1, r->aboard, r->depart, r->timer, r->anim, r->frame);
            int hist[80] = {0}; for (int q = 1; q < MAX_OBJ; q++) if (g.w.o[q].cls == CL_PEEP && g.w.o[q].link == k) hist[g.w.o[q].state & 63]++; for (int z = 0; z < 80; z++) if (hist[z]) printf("   etat %d x%d\n", z, hist[z]);
            for (int yy = 46; yy <= 51; yy++) { int ty_ = g.w.map[yy][42].type, sh = g.rules.shape[ty_]; printf("   case (42,%d) type %d forme %d qx %d props %x occ %d bld %d\n", yy, ty_, sh, sh < 32 ? g.rules.qx[sh] : -1, g.rules.props[ty_], g.w.map[yy][42].occ, g.w.map[yy][42].bld); }
            printf("   porte (%d,%d) dir %d etat %d\n", g.w.o[r->door].ax, g.w.o[r->door].ay, g.w.o[r->door].dir, g.w.o[r->door].state);
            for (int q = 1; q < MAX_OBJ; q++) if (g.w.o[q].cls == CL_PEEP && g.w.o[q].link == k) printf("   v%d (%d,%d sub %d,%d) etat %d suiv %d dir %d\n", q, g.w.o[q].x>>8, g.w.o[q].y>>8, g.w.o[q].x&255, g.w.o[q].y&255, g.w.o[q].state, g.w.o[q].follower, g.w.o[q].dir); }
        if (t % 2000 == 0) { int out = 0, inn = 0; for (int k = 1; k < MAX_OBJ; k++) { Obj *q = &g.w.o[k]; if (q->cls != CL_PEEP) continue; if (q->in_park && (q->y >> 8) > g.w.wall_y + 1 && q->state != P_EXIT && q->state != P_BUSQ && q->state != P_LEAVE && q->state != P_BUS) out++; if (!q->in_park && (q->y >> 8) < g.w.wall_y) inn++; } if (out || inn) { printf("    [t=%ld] FUITE : %d dedans sortis, %d dehors entrés sans payer\n", t, out, inn); for (int k = 1; k < MAX_OBJ; k++) { Obj *q = &g.w.o[k]; if (q->cls == CL_PEEP && q->in_park && (q->y >> 8) > g.w.wall_y && q->state != P_EXIT && q->state != P_BUSQ && q->state != P_LEAVE && q->state != P_BUS) printf("      v (%d,%d) état %d dir %d\n", q->x>>8, q->y>>8, q->state, q->dir); } static int once; if (!once) { once = 1; for (int yy = 54; yy <= 61; yy++) { printf("      y%d:", yy); for (int xx = 27; xx <= 37; xx++) printf(" %3d/%04x", g.w.map[yy][xx].type, g.rules.props[g.w.map[yy][xx].type]); printf("\n"); } printf("      wall_y %d\n", g.w.wall_y); } } }
        if (t == ticks) { printf("  bruitages :"); for (int k = 0; k < 64; k++) if (nsfx[k]) printf(" %d×%ld", k, nsfx[k]); printf("\n"); }
        if (t == 7000) for (int k = 1; k < MAX_OBJ; k++) { Obj *q = &g.w.o[k]; if (q->cls == CL_PEEP && (q->x >> 8) < 14 && (q->x >> 8) > 5 && (q->y >> 8) > 40 && (q->y >> 8) < 50) printf("    visiteur (%d,%d) état %d dir %d lien %d\n", q->x >> 8, q->y >> 8, q->state, q->dir, q->link); }
        if (getenv("OTP_FAST")) for (int k = 1; k < MAX_OBJ; k++) if (g.w.o[k].cls == CL_CAR && !g.w.o[k].follower && g.w.o[k].state == 10 && g.w.o[k].speed > 0) g.w.o[k].speed = 0x90;
        if (t % 250 == 0 && t >= 4500 && t <= 6500) { int n12 = 0; for (int k = 1; k < MAX_OBJ; k++) if (g.w.o[k].cls == CL_CAR && g.w.o[k].state == 12) n12++; if (n12) printf("    [t=%ld] voitures dans le looping : %d\n", t, n12); }
        if (t == 7000) for (int k = 1; k < MAX_OBJ; k++) if (g.w.o[k].cls == CL_CAR) { Obj *c = &g.w.o[k]; int tt = track_at(s, c->x >> 8, c->y >> 8); printf("    voiture %d (%d,%d) sous (%d,%d) état %d sens %d vit %d pièce %d forme %d type %d passager %d anim %d\n", k, c->x >> 8, c->y >> 8, c->x & 255, c->y & 255, c->state, c->dir, c->speed, tt, tt ? g.w.o[tt].state : -1, tt ? g.w.o[tt].type : -1, c->head, c->head ? g.w.o[c->head].anim : 0); }
        if (t == 7400) { int n = 0; for (int x = 24; x < 34 && n < 4; x++) for (int y = 48; y < 53 && n < 4; y++) if (place_oneway(s, x, y, 0)) { for (int k = 0; k < n; k++) place_oneway(s, x, y, 0); printf("  flèche en (%d,%d) sens %d\n", x, y, g.w.map[y][x].flags >> 6); n++; } }
        if (t == 7500) { int cx = g.w.camx, cy = g.w.camy; g.w.camx = 26 * 24 + 50 * 8 - 320; g.w.camy = 50 * 16 - 150; g.paused = 1;
            frame(&g, 640, 300, 0); shot(&g, argv[2], "ui_items"); g.w.camx = cx; g.w.camy = cy; g.paused = 0;
            int no = 0; for (int k = 1; k < MAX_OBJ; k++) if (g.w.o[k].cls == CL_PEEP && g.w.o[k].owned) no++; printf("  visiteurs avec un objet : %d\n", no); }
        if (t == 7000) { int cx = g.w.camx, cy = g.w.camy; g.w.camx = 42 * 24 + 37 * 8 - 320; g.w.camy = 37 * 16 - 150; g.paused = 1;
            frame(&g, 640, 300, 0); shot(&g, argv[2], "ui_mono"); g.w.camx = cx; g.w.camy = cy; g.paused = 0; }
        if (t == 7000) { int cx = g.w.camx, cy = g.w.camy; g.w.camx = 4 * 24 + 46 * 8 - 320; g.w.camy = 46 * 16 - 150; g.paused = 1;
            frame(&g, 640, 300, 0); shot(&g, argv[2], "ui_equip"); g.w.camx = cx; g.w.camy = cy; g.paused = 0; }
        if (t == (getenv("OTP_FAST") ? 5000 : 7000)) { int cx = g.w.camx, cy = g.w.camy; g.w.camx = 1728 - 320; g.w.camy = 720 - 150; g.paused = 1;
            frame(&g, 640, 300, 0); shot(&g, argv[2], "ui_coaster"); g.w.camx = cx; g.w.camy = cy; g.paused = 0; }
        if (getenv("OTP_SHOW") && t == 3000 && getenv("OTP_SHOWANIM")) { g.w.o[show_ride].show_frame = (int16_t)anim_first(&g.anim, atoi(getenv("OTP_SHOWANIM"))); g.w.o[show_ride].phase = 1; }
        if (getenv("OTP_SHOW") && (t == 300 || t == 3000)) { int cx = g.w.camx, cy = g.w.camy; g.w.camx = 20 * 24 + 30 * 8 - 320; g.w.camy = 30 * 16 - 150; g.paused = 1;
            frame(&g, 640, 300, 0); shot(&g, argv[2], t == 300 ? "ui_show" : "ui_show2"); g.w.camx = cx; g.w.camy = cy; g.paused = 0; }
        if (t == 7000 || t == 7040) { int cx = g.w.camx, cy = g.w.camy; g.w.camx = 624 - 320 + 90; g.w.camy = 720 - 150; g.paused = 1;
            frame(&g, 640, 300, 0); shot(&g, argv[2], t == 7000 ? "ui_river" : "ui_river2"); g.w.camx = cx; g.w.camy = cy; g.paused = 0; }
        if (t % 2000 == 0) { char w[32]; snprintf(w, sizeof w, "t=%ld", t); report(&g, w); }
        if (t == (ticks > 9000 ? 9000 : 3000)) { frame(&g, 640, 300, 0); g.paused = 1; shot(&g, argv[2], "ui_park");
            int cx = g.w.camx, cy = g.w.camy; g.w.camx = 32 * 24 + 57 * 8 - 500; g.w.camy = 57 * 16 - 150;
            frame(&g, 640, 300, 0); shot(&g, argv[2], "ui_gate"); g.w.camx = cx; g.w.camy = cy; g.paused = 0; }
    }
    g.paused = 1;
    for (int i = 1; i < MAX_OBJ; i++) if (g.w.o[i].cls == CL_RIDE) { g.selected = i; break; }
    frame(&g, 640, 300, 0);
    shot(&g, argv[2], "ui_info");
    g.selected = 0; g.window = WIN_FIN;
    g.w.nnews = 1; g.w.news_kind[0] = 1; g.w.news_model[0] = 9;
    frame(&g, 640, 300, 0);
    shot(&g, argv[2], "ui_fin");
    for (int i = 1; i < MAX_OBJ; i++) if (g.w.o[i].cls == CL_PEEP) g.w.o[i].seen = 1;
    g.paused = 0; for (int k = 0; k < 400; k++) game_tick(&g); g.paused = 1;
    g.window = WIN_THOUGHTS; g.w.nnews = 0;
    frame(&g, 640, 300, 0);
    shot(&g, argv[2], "ui_thoughts");
    g.window = WIN_NONE; g.menu_open = 1; g.w.res_flash = 1; g.w.clock |= 8;
    frame(&g, 640, 300, 0);
    shot(&g, argv[2], "ui_pause");
    g.menu_open = 0; g.adv_open = 1; frame(&g, 640, 300, 0); shot(&g, argv[2], "ui_advisor"); g.adv_open = 0;
    for (int k = 0; k < g.adv_hn; k++) printf("  conseiller : %s\n", g.adv_hist[k]);
    if (getenv("OTP_MULTI")) {                            /* plusieurs fenêtres ouvertes, une repliée */
        g.paused = 1; int ids[4] = { 1, 2, 12, 3 };
        for (int k = 0; k < 4; k++) { g.open[ids[k]] = 1; g.zord[k] = ids[k]; } g.nz = 4; g.winshade[3] = 1; g.winshade[2] = 1;
        g.winset[2] = 1; g.winx[2] = 40; g.winy[2] = 640; g.winset[3] = 1; g.winx[3] = 40; g.winy[3] = 690;
        frame(&g, 0, 0, 0); frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_multi"); memset(g.open, 0, sizeof g.open); g.nz = 0; g.paused = 0; }
    if (getenv("OTP_WINS")) {
        g.paused = 1;
        g.open[2] = 1; g.zord[0] = 2; g.nz = 1; g.fin_tab = 1; g.graph_mask = 1 | 4 | 64; g.graph_scale = 0;
        frame(&g, 0, 0, 0); frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_graph");
        g.graph_mask = 1; frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_graph1");
        g.open[2] = 0; g.open[13] = 1; g.zord[0] = 13; frame(&g, 0, 0, 0); frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_orders");
        g.open[13] = 0; g.nz = 0;
        for (int k = 1; k < MAX_OBJ; k++) if (g.w.o[k].cls == CL_RIDE && g.rules.ride[g.w.o[k].model].mode == 2) { g.selected = k; break; }
        frame(&g, 0, 0, 0); frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_ride");
        g.ride_details = 1; frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_ride2"); g.ride_details = 0;
        g.selected = 0; frame(&g, 0, 0, 0); memset(g.open, 0, sizeof g.open); g.nz = 0; g.paused = 0; }
    if (getenv("OTP_THEMES")) {                           /* les trois thèmes en jeu, puis la fenêtre Options */
        g.screen = SCREEN_GAME; g.paused = 1;
        for (int t = 0; t < THEME__COUNT; t++) {
            g.theme = t; g.legacy = 0; ui_theme = t;
            if (!g.open[2]) win_toggle_pub(&g, WIN_FIN);
            frame(&g, 0, 0, 0); frame(&g, 0, 0, 0);
            char nm[32]; snprintf(nm, sizeof nm, "ui_theme%d", t); shot(&g, argv[2], nm);
        }
        g.opt_open = 1; frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_options"); g.opt_open = 0;
        if (g.open[2]) win_toggle_pub(&g, WIN_FIN);
        g.legacy = 1; ui_theme = THEME_ORIGINAL; frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_legacy");
        {   /* icône 6 (attractions) dans l'image 640 × 480 agrandie */
            double sx = UI_W / 640.0, sy = UI_H / 480.0, ls = sx < sy ? sx : sy; int lx = (int)((UI_W - 640 * ls) / 2), ly = (int)((UI_H - 480 * ls) / 2);
            int x0 = g.rules.tab[0xB93C3 + 6 * 12 - 0xB0000] | g.rules.tab[0xB93C4 + 6 * 12 - 0xB0000] << 8;
            frame(&g, lx + (int)((x0 + 20) * ls), ly + (int)(460 * ls), 1);
        } frame(&g, 0, 0, 0); frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_legacy_rides");
        printf("legacy : icône choisie %d, catégorie %d, écran %d\n", g.legacy_sel, g.cat, g.lg_scr);
        for (int sc = 1; sc <= 4; sc++) {
            g.lg_scr = sc; g.lg_cur = sc == 1 ? 9 : 1; frame(&g, 0, 0, 0); frame(&g, 0, 0, 0);
            char nm[32]; snprintf(nm, sizeof nm, "ui_buy%d", sc); shot(&g, argv[2], nm);
        }
        g.lg_scr = 1; g.lg_cur = 9; frame(&g, 0, 0, 0);
        { double s = UI_H / 480.0; int ox = (int)((UI_W - 640 * s) / 2);   /* clic sur la coche (568,318)-(616,348) */
          frame(&g, ox + (int)(590 * s), (int)(330 * s), 1); frame(&g, 0, 0, 0); }
        printf("legacy : après la coche, écran %d, outil %d, objet %d\n", g.lg_scr, g.tool, g.tool_def);
        g.lg_scr = 0;
        {   /* autres écrans d'origine : banque, visiteurs, listes, fiches d'objets */
            static const int CLS[6][2] = { { CL_RIDE, 0xD }, { CL_SHOP, 0xC }, { CL_STAFF, 7 }, { CL_PEEP, 6 }, { CL_TOILET, 0x15 }, { -1, 0 } };
            int scr[10] = { 0, 0x13, 0xE, 0xF, 0x10, 0x40, 0x41, 0x44, 0x4E, 0x52 };
            for (int k = 0; k < 10; k++) {
                g.lg_scr = 0x100 | scr[k]; g.lg_obj = 0; g.paused = 0; if (scr[k] == 0x13) game_lg_vinit(&g); if (scr[k] == 0x44) game_lg_sinit(&g); if (scr[k] == 0x4E) game_lg_rinit(&g); if (scr[k] == 0x52) game_lg_stinit(&g); frame(&g, 0, 0, 0); frame(&g, 0, 0, 0);
                char nm[32]; snprintf(nm, sizeof nm, "ui_scr%02x", scr[k]); shot(&g, argv[2], nm);
            }
            {   /* recherche avec des budgets, de l'avancement et des dépenses (état rendu ensuite) */
                Park sv = g.w.park; int32_t nx[6]; memcpy(nx, g.sim.res_next, sizeof nx);
                Park *pp = &g.w.park; static const int16_t B[6] = { 600, 400, 0, 300, 100, 0 };
                pp->res_total = 2000; pp->res_free = 600;
                for (int d = 0; d < 6; d++) { pp->res_budget[d] = B[d]; pp->res_points[d] = d * 30; g.sim.res_next[d] = 150; pp->res_spent[d] = pp->res_cost[d] / 6 * d; }
                pp->res_points[5] = 200; pp->res_done[2] = 1;
                g.lg_scr = 0x14E; g.lg_obj = 0; game_lg_rinit(&g); frame(&g, 0, 0, 0); frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_scr4e_b");
                g.w.park = sv; memcpy(g.sim.res_next, nx, sizeof nx); g.lg_scr = 0;
            }
            {   /* entrepôt : une livraison en route sur la marchandise 0 (état rendu ensuite) */
                Park sv = g.w.park; Stock *st = &g.w.park.stock[0];
                st->ordered = 40; st->delay = 3000; st->elapsed = 1200; g.order_q[0] = 30;
                g.lg_scr = 0x152; g.lg_obj = 0; game_lg_stinit(&g); frame(&g, 0, 0, 0); frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_scr52_b");
                g.w.park = sv; g.order_q[0] = 0; g.lg_scr = 0;
            }
            {   /* listes rapides (clic droit sur les icônes d'achat) : attractions et chemins ; survol, puis clic sur la 1re case */
                double sx = UI_W / 640.0, sy = UI_H / 480.0, ls = sx < sy ? sx : sy; int lx = (int)((UI_W - 640 * ls) / 2), ly = (int)((UI_H - 480 * ls) / 2);
                g.legacy = 1; g.lg_scr = 0; g.tool = TOOL_NONE; g.paused = 1;
                frame(&g, lx + (int)(300 * ls), ly + (int)(200 * ls), 0);
                int qx, qy, qn; game_test_qw(&g, 0, &qx, &qy, &qn); game_test_qw(&g, 1, &qx, &qy, &qn);
                int cx = qx + 4 + 0x69 / 2, cy = qy + 0x14 + 0x20;
                frame(&g, lx + (int)(cx * ls), ly + (int)(cy * ls), 0); frame(&g, lx + (int)(cx * ls), ly + (int)(cy * ls), 0);
                shot(&g, argv[2], "ui_qw");
                frame(&g, lx + (int)(cx * ls), ly + (int)(cy * ls), 1); frame(&g, lx + (int)(cx * ls), ly + (int)(cy * ls), 0);
                printf("liste rapide : fenêtre 1 en (%d,%d), %d attractions ; après clic : outil %d, objet %d (%s)\n", qx, qy, qn, g.tool, g.tool_def, g.tool_def >= 0 ? g.defs[g.tool_def].name : "-");
                g.tool = TOOL_NONE; g.paused = 0; game_test_qw(&g, -1, &qx, &qy, &qn);
            }
            {   /* renommer une attraction : clic sur le titre de sa fiche (gabarit 0x9A, cadre 5), saisie, Entrée */
                int ri = 0; for (int i = 1; i < MAX_OBJ && !ri; i++) if (g.w.o[i].cls == CL_RIDE) ri = i;
                if (ri) {
                    double sx = UI_W / 640.0, sy = UI_H / 480.0, ls = sx < sy ? sx : sy; int lx = (int)((UI_W - 640 * ls) / 2), ly = (int)((UI_H - 480 * ls) / 2);
                    g.lg_scr = 0x10D; g.lg_obj = ri; frame(&g, 0, 0, 0);
                    frame(&g, lx + (int)(319 * ls), ly + (int)(37 * ls), 1); frame(&g, lx + (int)(319 * ls), ly + (int)(37 * ls), 0);
                    g.ui.backspace = 40; strcpy(g.ui.typed, "Grand 8"); frame(&g, 0, 0, 0);
                    strcpy(g.ui.typed, "x"); game_key(&g, K_LEFT, 1); frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_rename");
                    game_key(&g, K_ENTER, 1); frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_renamed");
                    printf("renommage : modèle %d → « %s »\n", g.w.o[ri].model, g.w.mname[0][g.w.o[ri].model]);
                    g.w.mname[0][g.w.o[ri].model][0] = 0; g.lg_scr = 0; g.lg_obj = 0;
                }
            }
            {   /* zoom à la molette (thème OpenPark) : 2 → 3 → 1 → 2, point sous la souris fixe */
                int lg0 = g.legacy; g.legacy = 0; g.lg_scr = 0; frame(&g, 0, 0, 0);
                int mx = UI_W / 2, my = UI_H / 2, wx0 = g.w.camx + mx / world_zoom;
                g.ui.mx = mx; g.ui.my = my; g.ui.wheel = 1; game_frame(&g);
                printf("zoom : ×%d, vue %d × %d, point sous la souris %d → %d\n", world_zoom, world_w, world_h, wx0, g.w.camx + mx / world_zoom);
                frame(&g, mx, my, 0); shot(&g, argv[2], "ui_zoom3");
                g.ui.mx = mx; g.ui.my = my; g.ui.wheel = -1; game_frame(&g); g.ui.wheel = -1; game_frame(&g);
                printf("zoom : ×%d, vue %d × %d\n", world_zoom, world_w, world_h);
                frame(&g, mx, my, 0); shot(&g, argv[2], "ui_zoom1");
                g.ui.wheel = 1; game_frame(&g); g.legacy = lg0; frame(&g, 0, 0, 0);
                printf("zoom : ×%d (Legacy %d), vue %d × %d\n", world_zoom, g.legacy, world_w, world_h);
            }
            {   /* thème OpenPark : fenêtres Listes et Carte, emplacements de sauvegarde */
                int lg0 = g.legacy; g.legacy = 0; g.lg_scr = 0; g.selected = 0;
                game_test_win(&g, WIN_LISTS); frame(&g, 0, 0, 0); frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_lists"); game_test_win(&g, WIN_LISTS);
                game_test_win(&g, WIN_MAP); frame(&g, 0, 0, 0); frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_map"); game_test_win(&g, WIN_MAP);
                long m0 = g.w.park.money; int ok = game_test_slot(&g, 3, 1);
                g.w.park.money += 12345; int ld = game_test_slot(&g, 3, 0);
                printf("emplacement 3 : sauvé %d, rechargé %d, argent %ld → %ld\n", ok, ld, m0, (long)g.w.park.money);
                g.slots_mode = 2; frame(&g, 0, 0, 0); frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_slots"); g.slots_mode = 0;
                g.legacy = lg0; frame(&g, 0, 0, 0);
            }
            {   /* arbres sur la carte (0x3F975 : occupant négatif, animation 0xB44C1) */
                int tm = -1; for (int i = 0; i < g.rules.ndecor; i++) { printf("décor %d outil %d id %d\n", i, g.rules.decor[i].tool, g.rules.decor[i].id); if (g.rules.decor[i].tool == 7 && tm < 0) tm = i; }
                int np = 0; g.w.park.money += 100000;
                for (int y = 20; y < 44 && tm >= 0; y += 2) for (int x = 10; x < 54; x += 3) np += place_tree(&g.sim, x, y, tm + (x / 3) % 3);
                printf("arbres posés : %d (modèle %d)\n", np, tm);
                g.lg_scr = 0x140; g.lg_obj = 0; frame(&g, 0, 0, 0); frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_map_trees"); g.lg_scr = 0;
            }
            {   /* pince (outil 0x13) : prendre un employé, la simulation tourne, il ne bouge pas ; puis le poser */
                int si = 0; for (int i = 1; i < MAX_OBJ && !si; i++) if (g.w.o[i].cls == CL_STAFF && (g.w.o[i].state < 10 || g.w.o[i].state > 16)) si = i;
                if (si) {
                    Obj *o = &g.w.o[si]; int x0 = o->x, y0 = o->y, st0 = o->state;
                    int ok = game_test_pince(&g, si, 0, 0, 0);
                    for (int k = 0; k < 40; k++) frame(&g, UI_W / 2, UI_H / 2, 0);
                    printf("pince : employé %d état %d → pris %d, état %d, bougé %d, lg_tool %x\n", si, st0, ok, o->state, o->x != x0 || o->y != y0, g.lg_tool);
                    shot(&g, argv[2], "ui_pince");
                    int tx = (x0 >> 8) + 1, ty = y0 >> 8, d = game_test_pince(&g, si, 1, tx, ty);
                    if (!d) { tx = x0 >> 8; d = game_test_pince(&g, si, 1, tx, ty); }
                    printf("pince : posé %d en (%d,%d), état %d (initial %d), case (%d,%d)\n", d, tx, ty, o->state, g.rules.staff[o->type].init, o->x >> 8, o->y >> 8);
                }
            }
            for (int c = 0; CLS[c][0] >= 0; c++) for (int i = 1; i < MAX_OBJ; i++) if (g.w.o[i].cls == CLS[c][0] && (CLS[c][0] != CL_PEEP || g.w.o[i].in_park)) {
                g.lg_scr = 0; g.lg_obj = 0; g.selected = i; g.legacy = 1;
                g.lg_scr = 0; frame(&g, 0, 0, 0);
                printf("legacy : objet %d classe %d → écran %x\n", i, g.w.o[i].cls, g.lg_scr);
                if (!g.lg_scr) { g.lg_scr = 0x100 | CLS[c][1]; g.lg_obj = i; g.lg_camx = g.w.camx; g.lg_camy = g.w.camy; }
                g.selected = 0; frame(&g, 0, 0, 0); frame(&g, 0, 0, 0);
                char nm[32]; snprintf(nm, sizeof nm, "ui_obj%02x", g.lg_scr & 0xFF); shot(&g, argv[2], nm);
                break;
            }
            g.lg_newk = 4; g.lg_newm = 6; g.lg_scr = 0x112; g.lg_obj = 0; frame(&g, 0, 0, 0); frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_scr12");
            g.lg_scr = 0; g.lg_obj = 0; g.paused = 1;
        }
        g.legacy = 0;
        ui_theme = 0;
    }
    if (getenv("OTP_ALLTRACK")) {                         /* toutes les attractions à circuit, partie neuve, par l'interface */
        g.new_played = 0; g.carry = -1; for (int k = 0; k < g.rules.ncountry; k++) if (g.rules.country[k].land == 0) { g.sel_country = k; break; }
        game_new(&g); g.w.park.money = 5000000;
        for (int m = 0; m < g.rules.nride; m++) g.w.r_avail[m] = 1;
        static const int COAST[3] = { 9, 16, 18 };
        int bx = 6, by = 12;                                 /* une zone par attraction */
        for (int c = 0; c < 3; c++, bx += 18) {
            int model = COAST[c], def = game_find_def(&g, ITEM_RIDE, model), st = 0;
            g.w.track_orient = 0;
            for (int y = by + 6; y < by + 9 && !st; y++) for (int x = bx + 6; x < bx + 9 && !st; x++) st = game_place(&g, def, x, y);
            if (st <= 0) { printf("%-16s : station impossible (%s)\n", lang_get(&g.lang, g.rules.ride[model].lang), g.toast); continue; }
            /* bouts libres des 5 pièces de la station */
            int ex[2], ey[2], ne = 0, row = -1, vertical = 0;
            for (int i = 1; i < MAX_OBJ; i++) if (g.w.o[i].cls == CL_TRACK && g.w.o[i].link == st) {
                int open = g.w.o[i].state < 24 ? g.rules.tr_open[g.w.o[i].state] : 0;
                for (int d = 0; d < 4; d++) if (open & (1 << d)) { ex[ne & 1] = (g.w.o[i].x >> 8) + DX[(d + 2) & 3]; ey[ne & 1] = (g.w.o[i].y >> 8) + DY[(d + 2) & 3]; ne++; }
                row = g.w.o[i].y >> 8;
            }
            vertical = ne == 2 && ex[0] == ex[1];
            for (int i = 1; i < MAX_OBJ; i++) if (g.w.o[i].cls == CL_TRACK && g.w.o[i].link == st) printf("    pièce (%d,%d) forme %d ouv %d\n", g.w.o[i].x >> 8, g.w.o[i].y >> 8, g.w.o[i].state, g.rules.tr_open[g.w.o[i].state]);
            printf("    bouts (%d,%d) (%d,%d) ; essai %d\n", ex[0], ey[0], ex[1], ey[1], place_track_model(&g.sim, model, ex[0], ey[0]));
            /* boucle rectangulaire : bout A, 3 cases sur le côté, en travers, retour au bout B (outil voie, bouton Circuit) */
            g.tool = TOOL_TRACK; g.track_model = model; g.track_ride = 0;
            int ok = 0, tot = 0, sx = vertical ? 1 : 0, sy = vertical ? 0 : -1;
            if (ne == 2) {
                int ax = ex[0], ay = ey[0], bx2 = ex[1], by2 = ey[1], x = ax, y = ay;
                #define PUT(X, Y) do { tot++; ok += place_track_model(&g.sim, model, (X), (Y)) > 0; } while (0)
                PUT(x, y);
                for (int k = 1; k <= 6; k++) PUT(ax + sx * k, ay + sy * k);
                x = ax + sx * 6; y = ay + sy * 6;
                int dx = bx2 > ax ? 1 : bx2 < ax ? -1 : 0, dy = by2 > ay ? 1 : by2 < ay ? -1 : 0;
                while (x != bx2 + sx * 6 || y != by2 + sy * 6) { x += dx; y += dy; PUT(x, y); }
                for (int k = 5; k >= 0; k--) PUT(bx2 + sx * k, by2 + sy * k);
            }
            int op = coaster_open(&g.sim, st), cars = 0;
            for (int i = 1; i < MAX_OBJ; i++) cars += g.w.o[i].cls == CL_CAR && g.w.o[i].link == st;
            printf("%-16s : station %d, bouts %d, voie %d/%d, ouverture %d, voitures %d\n", lang_get(&g.lang, g.rules.ride[model].lang), st, ne, ok, tot, op, cars);
            (void)row;
            /* pièces spéciales sur cette voie (modèles d'outil 18 du même type de voie) */
            for (int lm = 0; lm < g.rules.nride; lm++) {
                if (g.rules.ride[lm].mode != 6 || (g.rules.ride[lm].track & 3) != (g.rules.ride[model].track & 3) || lm == model || g.rules.ride[lm].ntiles) continue;
                if (op == 0) { coaster_close(&g.sim, st); }
                int ld = game_find_def(&g, ITEM_LOOP, lm), lp = 0;
                for (int y = by - 2; y < by + 14 && !lp; y++) for (int x = bx - 2; x < bx + 16 && !lp; x++) lp = ld >= 0 && game_place(&g, ld, x, y) > 0;
                int op2 = coaster_open(&g.sim, st);
                printf("  + %-14s : posé %d, réouverture %d\n", lang_get(&g.lang, g.rules.ride[lm].lang), lp, op2);
            }
        }
        /* rivière (7) et circuit auto (8) : creuser, puis station en tournant */
        static const int FLAT[2] = { 7, 8 };
        for (int c = 0; c < 2; c++) {
            int model = FLAT[c], X0 = 8 + c * 14, Y0 = 32, X1 = X0 + 6, Y1 = Y0 + 4, n = 0;
            g.tool = TOOL_TRACK; g.track_model = model;
            #define DIG(X, Y) n += (model == 7 ? place_water(&g.sim, (X), (Y)) : place_kart(&g.sim, (X), (Y))) > 0
            for (int x = X0; x <= X1; x++) DIG(x, Y0);
            for (int y = Y0 + 1; y <= Y1; y++) DIG(X1, y);
            for (int x = X1 - 1; x >= X0; x--) DIG(x, Y1);
            for (int y = Y1 - 1; y > Y0; y--) DIG(X0, y);
            int def = game_find_def(&g, ITEM_RIDE, model), st = 0, tries = 0;
            g.tool = TOOL_ITEM; g.tool_def = def;
            for (int o = 0; o < 4 && st <= 0; o++, g.w.track_orient = (int16_t)((g.w.track_orient + 1) & 3))
                for (int y = Y0 - 2; y <= Y1 + 2 && st <= 0; y++) for (int x = X0 - 2; x <= X1 + 2 && st <= 0; x++) { tries++; st = game_place(&g, def, x, y); }
            printf("%-16s : %d cases creusées, station %d (%d essais)%s%s\n", lang_get(&g.lang, g.rules.ride[model].lang), n, st, tries, st > 0 ? "" : " — ", st > 0 ? "" : g.toast);
        }
    }
    if (getenv("OTP_TRACKUI")) {                          /* parcours joueur : station, annulation, bouton Circuit, voie */
        g.w.park.money = 2000000; g.screen = SCREEN_GAME;
        int coaster = 9, before = 0, after = 0, st = 0;
        for (int i = 1; i < MAX_OBJ; i++) before += g.w.o[i].cls == CL_TRACK;
        for (int y = 30; y < 44 && !st; y++) for (int x = 40; x < 52 && !st; x++) st = game_place(&g, game_find_def(&g, ITEM_RIDE, coaster), x, y);
        int pieces = 0; for (int i = 1; i < MAX_OBJ; i++) pieces += g.w.o[i].cls == CL_TRACK;
        printf("voie : station %d, pièces %d → %d, outil %d\n", st, before, pieces, g.tool);
        g.tool = TOOL_NONE;                                /* clic droit : on lâche l'outil */
        g.tool = TOOL_TRACK; g.track_model = coaster; g.track_ride = 0;   /* bouton « Circuit » */
        int ends[64][2], ne = 0;                           /* cases voisines d'une pièce, libres */
        for (int i = 1; i < MAX_OBJ && ne < 64; i++) if (g.w.o[i].cls == CL_TRACK && g.w.o[i].link == st) for (int d = 0; d < 4 && ne < 64; d++) {
            int x = (g.w.o[i].x >> 8) + DX[d], y = (g.w.o[i].y >> 8) + DY[d];
            if (!track_at(&g.sim, x, y) && !g.rules.props[g.w.map[y][x].type]) { ends[ne][0] = x; ends[ne][1] = y; ne++; }
        }
        for (int i = 1; i < MAX_OBJ; i++) if (g.w.o[i].cls == CL_TRACK && g.w.o[i].link == st)
            printf("  pièce (%d,%d) forme %d ouverte %d type %d lien %d\n", g.w.o[i].x >> 8, g.w.o[i].y >> 8, g.w.o[i].state, g.w.o[i].state < 24 ? g.rules.tr_open[g.w.o[i].state] : -1, g.w.o[i].type, g.w.o[i].link);
        int added = 0; for (int k = 0; k < ne; k++) added += place_track_model(&g.sim, coaster, ends[k][0], ends[k][1]) > 0;
        int lone = place_track_model(&g.sim, coaster, 5, 5);
        for (int i = 1; i < MAX_OBJ; i++) after += g.w.o[i].cls == CL_TRACK;
        printf("voie : bouton Circuit → %d pièces ajoutées (total %d), pièce isolée refusée %d\n", added, after, lone == 0);
        /* rivière : creuser avec l'outil 4 puis poser la station par la carte, en tournant au clic droit */
        int X0 = 10, Y0 = 20, X1 = 15, Y1 = 24;
        g.tool = TOOL_TRACK; g.track_model = 7;
        for (int x = X0; x <= X1; x++) place_water(&g.sim, x, Y0);
        for (int y = Y0 + 1; y <= Y1; y++) place_water(&g.sim, X1, y);
        for (int x = X1 - 1; x >= X0; x--) place_water(&g.sim, x, Y1);
        for (int y = Y1 - 1; y > Y0; y--) place_water(&g.sim, X0, y);
        int def = game_find_def(&g, ITEM_RIDE, 7), placed = 0;
        g.tool = TOOL_ITEM; g.tool_def = def;
        for (int o = 0; o < 4 && !placed; o++, g.w.track_orient = (int16_t)((g.w.track_orient + 1) & 3))
            for (int y = Y0 - 2; y <= Y1 + 2 && !placed; y++) for (int x = X0 - 2; x <= X1 + 2 && !placed; x++)
                if (game_place(&g, def, x, y)) { placed = 1; printf("rivière : station posée par la carte en survolant (%d,%d), orientation %d\n", x, y, g.w.track_orient); }
        if (!placed) printf("rivière : station impossible (%s)\n", g.toast);
        g.cat = CAT_RIDES; g.tool = TOOL_TRACK; g.track_model = 7; g.scroll = 0; frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_circuit");
    }
    if (getenv("OTP_RIVER")) {                            /* boucle de rivière creusée, puis station contre elle */
        g.w.park.money = 1000000;
        int X0 = 14, Y0 = 36, X1 = 20, Y1 = 40, n = 0;
        for (int x = X0; x <= X1; x++) n += place_water(&g.sim, x, Y0) > 0;
        for (int y = Y0 + 1; y <= Y1; y++) n += place_water(&g.sim, X1, y) > 0;
        for (int x = X1 - 1; x >= X0; x--) n += place_water(&g.sim, x, Y1) > 0;
        for (int y = Y1 - 1; y > Y0; y--) n += place_water(&g.sim, X0, y) > 0;
        printf("rivière : %d cases creusées\n", n);
        for (int y = Y0 - 1; y <= Y1 + 1; y++) { for (int x = X0 - 1; x <= X1 + 1; x++) { int t = g.w.map[y][x].type; printf("%3d", t); } printf("\n"); }
        int ok = 0;
        for (int o = 0; o < 4 && !ok; o++) {
            g.w.track_orient = (int16_t)o;
            for (int y = Y0 - 1; y <= Y1 + 1 && !ok; y++) for (int x = X0 - 1; x <= X1 + 1 && !ok; x++) {
                int r = place_ride(&g.sim, 7, x, y);
                if (r > 0) { ok = 1; printf("rivière : station posée en (%d,%d), orientation %d\n", x, y, o); }
            }
            printf("rivière : orientation %d → %s\n", o, ok ? "OK" : "aucune case");
        }
    }
    if (getenv("OTP_TUT")) {                              /* visite guidée jouée de bout en bout */
        g.new_played = 1; g.sel_country = 0; for (int k = 0; k < g.rules.ncountry; k++) if (g.rules.country[k].land == 0) { g.sel_country = k; break; } g.carry = -1; game_new(&g); g.paused = 0;
        int last = -2, guard = 0;
        #define STEP(n) for (guard = 0; g.tut == (n) && guard < 400; guard++) frame(&g, 0, 0, 0)
        for (int f = 0; f < 3; f++) frame(&g, 0, 0, 0);
        printf("visite : étape %d, argent %d\n", g.tut, g.w.park.money);
        STEP(1);
        g.cat = CAT_PATHS; g.tool = TOOL_ITEM; g.tool_def = game_find_def(&g, ITEM_PATH, 0); frame(&g, 0, 0, 0); while ((g.w.clock & 15) <= 7) frame(&g, 0, 0, 0);
        shot(&g, argv[2], "ui_tut3");
        for (int x = 28; x <= 38; x++) place_path(&g.sim, x, 53);
        frame(&g, 0, 0, 0);
        g.cat = CAT_RIDES; frame(&g, 0, 0, 0);
        g.tool = TOOL_ITEM; g.tool_def = game_find_def(&g, ITEM_RIDE, 14); frame(&g, 0, 0, 0);
        shot(&g, argv[2], "ui_tut6");
        for (int hy = 46; hy <= 52 && g.tut == 6; hy++) for (int hx = 30; hx <= 37 && g.tut == 6; hx++) {
            g.tool = TOOL_ITEM; g.tool_def = game_find_def(&g, ITEM_RIDE, 14); game_place(&g, g.tool_def, hx, hy); frame(&g, 0, 0, 0);
        }
        printf("visite : château posé, étape %d (attraction %ld)\n", g.tut, g.tut_t);
        frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_tut7");
        int r = (int)g.tut_t;
        if (g.tut == 7) { g.w.placing = (int16_t)r; g.w.place_step = 1; place_door(&g.sim, r, 36, 50); frame(&g, 0, 0, 0); }
        if (g.tut == 8) { place_door(&g.sim, r, 32, 50); frame(&g, 0, 0, 0); }
        printf("visite : entrée/sortie, étape %d\n", g.tut);
        g.tool = TOOL_ITEM; g.tool_def = game_find_def(&g, ITEM_QUEUE, 0); frame(&g, 0, 0, 0);
        place_queue(&g.sim, 36, 51); place_queue(&g.sim, 36, 52); frame(&g, 0, 0, 0);
        g.tool_def = game_find_def(&g, ITEM_PATH, 0); frame(&g, 0, 0, 0);
        place_path(&g.sim, 32, 51); place_path(&g.sim, 32, 52); frame(&g, 0, 0, 0);
        printf("visite : files et chemins, étape %d\n", g.tut);
        g.cat = CAT_SHOPS; frame(&g, 0, 0, 0); g.tool = TOOL_ITEM; g.tool_def = game_find_def(&g, ITEM_SHOP, 0); frame(&g, 0, 0, 0);
        game_place(&g, g.tool_def, 29, 52); frame(&g, 0, 0, 0);
        printf("visite : boutique, étape %d\n", g.tut);
        shot(&g, argv[2], "ui_tut16");
        g.w.park.open = 1; frame(&g, 0, 0, 0);
        static const int ST[3] = { 0, 2, 1 }, SX[3] = { 32, 30, 34 }, SY[3] = { 54, 53, 52 };
        for (int k = 0; k < 3; k++) {
            g.cat = CAT_STAFF; frame(&g, 0, 0, 0); g.tool = TOOL_ITEM; g.tool_def = game_find_def(&g, ITEM_STAFF, ST[k]); frame(&g, 0, 0, 0);
            game_place(&g, g.tool_def, SX[k], SY[k]); frame(&g, 0, 0, 0);
            printf("visite : employé %d, étape %d\n", ST[k], g.tut);
        }
        frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_tut27");
        for (guard = 0; g.tut >= 0 && guard < 3000; guard++) frame(&g, 0, 0, 0);
        printf("visite : fin %d, château mou dispo %d, autre attraction dispo %d\n", g.tut, g.w.r_avail[14], g.w.r_avail[0]);
        (void)last;
    }
    if (getenv("OTP_ADV2")) {                             /* règle 2 : un concurrent achète des actions du joueur */
        g.w.riv.buyer = 3; g.w.riv.buyer_pct = 12; g.w.riv.last_buy = (int32_t)g.w.clock; g.w.park.open = 1;
        int seen = 0;
        for (int t = 0; t < 900 && !seen; t++) { advisor_tick(&g.sim); seen = g.w.adv_id == 2; g.w.clock++; }
        char out[400]; game_adv_text(&g, out, sizeof out);
        printf("conseiller : règle 2 %s — %s\n", seen ? "dite" : "muette", seen ? out : "");
    }
    if (getenv("OTP_FW")) {                               /* feux d'artifice : touche F, coût, bonheur, dessin */
        long m0 = g.w.park.money; int pi = 0;
        for (int k = 1; k < MAX_OBJ; k++) if (g.w.o[k].cls == CL_PEEP && g.w.o[k].in_park) { pi = k; break; }
        int h0 = pi ? g.w.o[pi].happy : 0;
        game_key(&g, K_F, 1); game_key(&g, K_F, 0);
        printf("feux : allumés %d, départ %d\n", g.w.park.fw, g.w.park.fw_start);
        int maxn = 0; g.paused = 0;
        int shots = 0;
        for (int f = 0; f < 600; f++) {
            frame(&g, 0, 0, 0); if (g.fw.n > maxn) maxn = g.fw.n;
            if (g.fw.active > 150 && shots < 3 && f % 20 == 0) { char nm[32]; snprintf(nm, sizeof nm, "ui_fw%d", shots++); shot(&g, argv[2], nm); }
        }
        shot(&g, argv[2], "ui_fireworks");
        long m1 = g.w.park.money; int h1 = pi ? g.w.o[pi].happy : 0;
        g.paused = 0; long c0 = g.w.park.money; for (int t = 0; t < 160; t++) game_tick(&g);
        printf("feux : particules max %d, actives %d ; 160 tops coûtent %ld ; bonheur %d → %d → %d\n", maxn, g.fw.active, c0 - g.w.park.money, h0, h1, pi ? g.w.o[pi].happy : 0);
        (void)m0; (void)m1;
        { long a0 = g.w.park.money; g.w.park.fw = 0; for (int t = 0; t < 160; t++) game_tick(&g); long a1 = g.w.park.money;
          g.w.park.fw = 1; for (int t = 0; t < 160; t++) game_tick(&g);
          printf("feux : 160 tops éteints %ld, allumés %ld\n", a0 - a1, a1 - g.w.park.money); }
        game_key(&g, K_F, 1); game_key(&g, K_F, 0); printf("feux : éteints %d\n", !g.w.park.fw);
    }
    if (getenv("OTP_SIGN")) {                             /* panneau défilant du portail, ouvert puis fermé */
        int gi = 0; for (int k = 1; k < MAX_OBJ; k++) if (g.w.o[k].cls == CL_GATE && g.w.o[k].frame == 319) { gi = k; break; }
        printf("panneau : police %d, portail %d, nom « %s »\n", g.font_ok, gi, g.w.park.park_name);
        if (gi) { int tx = g.w.o[gi].x >> 8, ty = g.w.o[gi].y >> 8; g.w.camx = (int16_t)(tx * 24 + ty * 8 - WORLD_W / 2); g.w.camy = (int16_t)(ty * 16 - WORLD_H / 2); }
        g.paused = 1; int op = g.w.park.open;
        g.w.park.open = 1; frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_sign_open");
        g.w.clock += 16 * 3; frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_sign_open2");
        g.w.park.open = 0; frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_sign_closed");
        g.w.park.open = op; g.paused = 0;
    }
    if (getenv("OTP_MOW")) {                              /* un nettoyeur embauché sur l'herbe tond en serpentin */
        int ct = -1; for (int k = 0; k < g.rules.nstaff; k++) if (g.rules.staff[k].cat == SC_CLEANER) { ct = k; break; }
        int gx = 12, gy = 30; while (gy < 50 && g.rules.props[g.w.map[gy][gx].type]) gy++;
        int id = ct >= 0 ? hire_staff(&g.sim, ct, gx, gy) : -1;
        int before = 0; for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) before += g.w.map[y][x].type == 3;
        for (int t = 0; t < 3000; t++) game_tick(&g);
        int after = 0; for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) after += g.w.map[y][x].type == 3;
        printf("tonte : nettoyeur %d en (%d,%d), état %d, cases rases %d → %d, compteur %d\n", id, gx, gy,
               id > 0 ? g.w.o[id].state : -1, before, after, id > 0 ? g.w.o[id].count_c : 0);
        for (int y = gy - 4; y < gy + 10; y++) { for (int x = gx - 4; x < gx + 12; x++) putchar(g.w.map[y][x].type < 4 ? '0' + g.w.map[y][x].type : '#'); putchar('\n'); }
        if (id > 0) { g.w.camx = (int16_t)(gx * 24 + gy * 8 - WORLD_W / 2); g.w.camy = (int16_t)(gy * 16 - WORLD_H / 2); }
        g.paused = 1; frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_mow"); g.paused = 0;
    }
    if (getenv("OTP_WEATHER")) {                          /* les trois temps à l'écran, et l'effet sur un visiteur */
        static const int T[3] = { 1, 2, 4 }; static const char *N[3] = { "ui_rain", "ui_snow", "ui_storm" };
        for (int k = 0; k < 3; k++) {
            g.w.weather = (int16_t)T[k]; g.w.wind = 2; g.paused = 1;
            for (int f = 0; f < 50; f++) frame(&g, 0, 0, 0);
            shot(&g, argv[2], N[k]);
        }
        g.paused = 0; g.w.weather = 4;
        int pi = 0; for (int k = 1; k < MAX_OBJ; k++) if (g.w.o[k].cls == CL_PEEP && g.w.o[k].in_park) { pi = k; break; }
        int h0 = pi ? g.w.o[pi].happy : 0;
        for (int t = 0; t < 160; t++) game_tick(&g);
        printf("orage : bonheur du visiteur %d → %d (attendu −3 tous les 16 tops)\n", h0, pi ? g.w.o[pi].happy : 0);
        g.w.weather = 0;
    }
    if (getenv("OTP_BUST")) {                             /* faillite forcée : alerte, puis animation et menu */
        g.w.park.money = -5000000; econ_year(&g.sim); g.aw_seen = g.w.park.aw_year;
        printf("faillite 1 : drapeau %d, alerte %d\n", g.w.park.bankrupt_years, g.bk_shown != (int)(g.w.clock / YEAR));
        frame(&g, 0, 0, 0); frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_bust_warn");
        g.bk_shown = (int)(g.w.clock / YEAR); g.w.park.money = -5000000; econ_year(&g.sim); g.aw_seen = g.w.park.aw_year;
        frame(&g, 0, 0, 0);
        printf("faillite 2 : drapeau %d, animation %d (%d images)\n", g.w.park.bankrupt_years, g.cut_kind, g.cut.nframes);
        for (int k = 0; k < 60; k++) frame(&g, 0, 0, 0);
        shot(&g, argv[2], "ui_bust_anim");
        int n = 0; while (g.cut_kind && n < 2000) { frame(&g, 0, 0, 0); n++; }
        printf("fin de l'animation après %d images, écran %s\n", n + 61, g.screen == SCREEN_MENU ? "menu" : "autre");
        g.screen = SCREEN_GAME; g.w.riv.won = 1; frame(&g, 0, 0, 0);
        for (int k = 0; k < 40; k++) frame(&g, 0, 0, 0);
        shot(&g, argv[2], "ui_takeover"); printf("rachat : animation %d\n", g.cut_kind);
        frame(&g, 100, 100, 1); frame(&g, 0, 0, 0); printf("clic : animation %d, écran %s\n", g.cut_kind, g.screen == SCREEN_GAME ? "jeu" : "autre");
    }
    if (getenv("OTP_RIV")) { g.window = WIN_STOCK; g.paused = 1; frame(&g, 0, 0, 0); shot(&g, argv[2], "ui_stock"); g.window = WIN_NONE; g.paused = 0; }
    printf("sauvegarde : %d\n", game_save(&g));
    long m = g.w.park.money; g.w.park.money = 0;
    int lr = game_load(&g);
    printf("chargement : %d, argent restauré %s\n", lr, g.w.park.money == m ? "oui" : "NON");
    game_free(&g);
    return 0;
}
