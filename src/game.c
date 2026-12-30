#include <stddef.h>
/* OpenTP - interface, outils de construction, rendu, sauvegarde.
   La simulation est dans world.c, peep.c, ride.c, build.c, staff.c, economy.c (règles de MAIN.EXE,
   voir re/NOTES.md et re/findings/). */
#include "game.h"
#include "logo.h"
#include <math.h>
#include "worldmap.h"
#include "music.h"
#include "i18n.h"
#include "movie.h"
#include "dosimport.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <ctype.h>

#define SAVE_MAGIC   0x4F54504Bu   /* "OTPK" */
#define SAVE_VERSION 43u   /* 43 : World.start_bal ; 39 : noms des modèles (World.mname) ; 40 : World.d_count ; 41 : World.ye_* ; 42 : inflation (World.s_cost…) ; les 38 à 41 se chargent encore */

int world_w = UI_REF_W / 2, world_h = UI_REF_H / 2;
int world_zoom = 2;                     /* thème OpenTP : agrandissement de la vue (molette, 1 à 4) ; Legacy : toujours 2 */
#define ANY_ADDR     0xB16F8u      /* une adresse de l'objet de données de MAIN.EXE */

static const char *MONTHS[12] = { "janvier", "février", "mars", "avril", "mai", "juin", "juillet",
                                  "août", "septembre", "octobre", "novembre", "décembre" };

/* --------------------------------------------------------------- outils */

static int movie_start(Game *g, int kind, int idx, int ride);
static int movie_exists(Game *g, int idx);
static int intro_script(Game *g);
/* retour d'une action : en partie, le conseiller le dit (plus de bulle jaune) ; ailleurs (menu, carte du monde, écrans
   de démarrage : pas de conseiller) une bulle en bas de l'écran */
static void adv_push(Game *g, const char *text);
static void toast(Game *g, const char *msg)
{
    if (!msg[0]) return;
    if (g->screen == SCREEN_GAME) { adv_push(g, T(msg)); return; }
    snprintf(g->toast, sizeof g->toast, "%s", T(msg)); g->toast_timer = 150;
}

/* 0x1403B (touche O, code 0x18) : ouvre / ferme le parc (K+0x18) ; à l'ouverture, la musique en cours s'arrête (0x80990)
   et le morceau 0x13 (la fanfare d'ouverture) est joué (0x80A20), puis la foule (0x80568, voir ride_music). Le clic sur
   l'entrée (0x20FF5) n'ouvre que la foule, sans fanfare. Les boutons « Ouvrir le parc » du remake suivent la touche O. */
static void park_toggle_key(Game *g)
{
    g->w.park.open = !g->w.park.open;
    if (g->w.park.open && g->music) { music_stop(g->music); music_play(g->music, 0x13); g->music_state = 0; }
}

static void fmt_money(char *buf, size_t n, long v)
{
    char tmp[32]; int neg = v < 0; unsigned long u = neg ? (unsigned long)-v : (unsigned long)v;
    int len = snprintf(tmp, sizeof tmp, "%lu", u), o = 0;
    char out[48];
    if (neg) out[o++] = '-';
    for (int i = 0; i < len; i++) {
        if (i && (len - i) % 3 == 0) { out[o++] = (char)0xC2; out[o++] = (char)0xA0; }
        out[o++] = tmp[i];
    }
    out[o] = 0;
    snprintf(buf, n, "%s", out);
}

static void nice_name(char *dst, size_t n, const char *src)
{
    snprintf(dst, n, "%s", src && src[0] ? src : "?");
    for (char *p = dst + 1; *p; p++) if (*p >= 'A' && *p <= 'Z' && p[-1] != ' ' && p[-1] != '-' && p[-1] != '\'') *p += 32;
}

static const char *lang(Game *g, int i) { return lang_get(&g->lang, i); }
static void ui_slots_window(Game *g);
static void slot_path(const Game *g, int k, char *p, size_t n);
static int save_write(Game *g, const char *path);
static int load_from(Game *g, const char *path);
/* nom d'un modèle : celui que le joueur lui a donné (0x793B1) ou le texte LANG d'origine ; kind 0 attraction,
   1 boutique ou stand, 2 personnel, 3 décor */
static const char *mdl_name(Game *g, int kind, int m)
{
    if (kind < 0 || kind > 3 || m < 0) return "";
    if (m < 32 && g->w.mname[kind][m][0]) return g->w.mname[kind][m];
    const Rules *r = &g->rules;
    int l = kind == 0 ? (m < r->nride ? r->ride[m].lang : 0) : kind == 1 ? (m < r->nshop ? r->shop[m].lang : 0)
          : kind == 2 ? (m < r->nstaff ? r->staff[m].lang : 0) : (m < r->ndecor ? r->decor[m].lang : 0);
    return lang(g, l);
}
static const char *lang_nice(Game *g, int group, int k);

/* Texte des messages d'origine (majuscules du DOS) mis en phrases : minuscules, majuscule en début de phrase */
static void sentence_case(char *t)
{
    int start = 1, keep = 0;
    for (char *p = t; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == 1) { keep = !keep; continue; }        /* \x01…\x01 : nom propre, casse conservée */
        if (keep) { start = 0; continue; }
        if (c >= 'A' && c <= 'Z') { if (!start) *p = (char)(c + 32); start = 0; }
        else if (c >= 'a' && c <= 'z') start = 0;
        else if (c == '.' || c == '!' || c == '?') start = 1;
        else if (c >= '0' && c <= '9') start = 0;
    }
}

/* Historique du conseiller (et des annonces du jeu) */
static void adv_push(Game *g, const char *text)
{
    if (g->adv_hn > 0 && !strcmp(g->adv_hist[0], text)) { g->adv_bubble = 900; g->ticker = 0; return; }   /* même texte : on le redit */
    memmove(g->adv_hist[1], g->adv_hist[0], sizeof g->adv_hist[0] * 11);
    memmove(g->adv_hday + 1, g->adv_hday, sizeof g->adv_hday[0] * 11);
    memmove(g->adv_hmon + 1, g->adv_hmon, sizeof g->adv_hmon[0] * 11);
    snprintf(g->adv_hist[0], sizeof g->adv_hist[0], "%s", text);
    int d, m; day_month_year(&g->sim, &d, &m, NULL); g->adv_hday[0] = d; g->adv_hmon[0] = m;
    if (g->adv_hn < 12) g->adv_hn++;
    g->adv_unread = 1; g->ticker = 0; g->adv_bubble = 900;
}

static const char *rival_name(Game *g, int k, char *buf, size_t n);

/* Message du conseiller : texte du groupe LANG 7, %s / %S = nom, %d / %D = arguments dans l'ordre ;
   adv_name < 0 : nom du concurrent −adv_name − 1 (règle 2) */
static void adv_format(Game *g, char *out, size_t n)
{
    const char *f = g->w.adv_id == 12 ? lang_group(&g->lang, 4, g->w.adv_a[1]) : lang_group(&g->lang, 7, g->w.adv_id);   /* règle 12 : aide (groupe 4) */
    char name[96] = "";
    if (g->w.adv_name < 0) rival_name(g, -g->w.adv_name - 1, name, sizeof name);
    else if (g->w.adv_name) nice_name(name, sizeof name, lang(g, g->w.adv_name));
    size_t o = 0; int ai = 0;
    for (const char *p = f ? f : ""; *p && o + 1 < n; p++) {
        if (p[0] == '%' && (p[1] == 's' || p[1] == 'S')) { o += (size_t)snprintf(out + o, n - o, "\x01%s\x01", name); p++; }
        else if (p[0] == '%' && (p[1] == 'd' || p[1] == 'D')) { o += (size_t)snprintf(out + o, n - o, "%ld", (long)g->w.adv_a[ai < 2 ? ai : 1]); ai++; p++; }
        else out[o++] = *p;
        if (o >= n) o = n - 1;
    }
    out[o] = 0;
    sentence_case(out);
    /* les noms gardent leur casse : on les a protégés par \x01 */
    char *w = out;
    for (char *r = out; *r; r++) if (*r != '\x01') *w++ = *r;
    *w = 0;
}

/* Texte sur plusieurs lignes (coupé aux espaces) ; renvoie la hauteur utilisée */
static int text_wrap(Ui *u, int x, int y, int w, int size, int font, uint32_t col, const char *t)
{
    char line[256]; int lh = size + 5, yy = y;
    const char *p = T(t);
    while (*p) {
        int n = 0, last_sp = -1;
        while (p[n] && n < 250) {
            if (p[n] == ' ') { char tmp[256]; memcpy(tmp, p, (size_t)n); tmp[n] = 0; if (ui_text_width(u, tmp, size, font) > w) break; last_sp = n; }
            n++;
        }
        if (p[n]) { char tmp[256]; memcpy(tmp, p, (size_t)n); tmp[n] = 0; if (ui_text_width(u, tmp, size, font) > w && last_sp > 0) n = last_sp; }
        memcpy(line, p, (size_t)n); line[n] = 0;
        if (col) ui_text(u, x, yy, size, font, col, ALIGN_LEFT, "%s", line);   /* col = 0 : on mesure seulement */
        yy += lh; p += n; while (*p == ' ') p++;
    }
    return yy - y;
}


/* ----------------------------------------------------------- menu de construction */

static int add_def(Game *g, int kind, int model, int cat, int cost, int anim, int name_lang, const char *name)
{
    if (g->ndefs >= MAX_DEFS) return -1;
    ItemDef *d = &g->defs[g->ndefs];
    memset(d, 0, sizeof *d);
    d->kind = kind; d->model = model; d->cat = cat; d->cost = cost; d->anim = anim;
    d->name_lang = name ? -1 : name_lang;
    if (name) snprintf(d->name, sizeof d->name, "%s", name); else nice_name(d->name, sizeof d->name, lang(g, name_lang));
    d->image = -1;
    if (anim > 0 && anim < g->anim.nstart) {
        ImageRGBA img;
        if (anim_to_rgba(&img, &g->spr, &g->anim, &g->pal, anim_first(&g->anim, anim)) == 0) d->image = ui_add_image(&g->ui, img);
    }
    return g->ndefs++;
}

static void build_defs(Game *g)
{
    const Rules *r = &g->rules;
    g->ndefs = 0;
    for (int i = 0; i < r->nride; i++) {
        const RideModel *m = &r->ride[i];
        if (m->mode == 6 && !m->ntiles && m->an_idle) {   /* looping, tire-bouchon, plongeon : posés sur une voie (0x29E03) */
            add_def(g, ITEM_LOOP, i, CAT_RIDES, m->cost, m->icon, m->lang, NULL);
            continue;
        }
        if ((m->mode != 2 && m->mode != 30 && m->mode != 4 && m->mode != 28 && m->mode != 6) || !m->ntiles) continue;
        add_def(g, ITEM_RIDE, i, CAT_RIDES, m->cost, m->icon, m->lang, NULL);
    }
    for (int i = 0; i < r->nshop; i++) add_def(g, ITEM_SHOP, i, CAT_SHOPS, r->shop[i].cost, r->shop[i].icon, r->shop[i].lang, NULL);
    int d = add_def(g, ITEM_PATH, 0, CAT_PATHS, 50, 0, 0, T("Allée"));
    if (d >= 0) { ImageRGBA img; if (spr_to_rgba(&img, &g->blk, &g->pal, 218) == 0) g->defs[d].image = ui_add_image(&g->ui, img); }
    d = add_def(g, ITEM_QUEUE, 0, CAT_PATHS, 50, 0, 0, T("File d'attente"));
    if (d >= 0) { ImageRGBA img; if (spr_to_rgba(&img, &g->blk, &g->pal, T_QUEUE + 7) == 0) g->defs[d].image = ui_add_image(&g->ui, img); }
    add_def(g, ITEM_ONEWAY, 0, CAT_PATHS, 0, 0x4AE / 2 + 1, 0, T("Sens unique"));   /* vignette : la flèche vers l'est */
    for (int i = 0; i < r->ndecor; i++) {
        const DecorModel *m = &r->decor[i];
        if (m->tool == 7) add_def(g, ITEM_TREE, i, CAT_PATHS, m->cost, m->anim, m->lang, NULL);
        else if (m->tool == 15 && (m->kind == 2 || m->kind == 4)) add_def(g, ITEM_TOILET, i, CAT_PATHS, m->cost, m->anim, m->lang, NULL);
        else if (m->tool == 1) add_def(g, ITEM_FENCE, i, CAT_PATHS, m->cost, m->anim, m->lang, NULL);
        else if (m->tool == 12) add_def(g, ITEM_LAKE, i, CAT_PATHS, m->cost, m->anim, m->lang, NULL);
    }
    for (int k = 0; k < 2; k++)
        for (int n = 0; n < r->nthought[k]; n++) {
            ImageRGBA img; int a = r->thought[k][n].anim;
            g->thought_img[k][n] = (a > 0 && a < g->anim.nstart && anim_to_rgba(&img, &g->spr, &g->anim, &g->pal, anim_first(&g->anim, a)) == 0) ? ui_add_image(&g->ui, img) : -1;
        }
    for (int i = 0; i < r->nstaff; i++) add_def(g, ITEM_STAFF, i, CAT_STAFF, r->staff[i].salary, r->staff[i].act, r->staff[i].lang, NULL);
}

/* langue : le fichier LANGn-0.DAT du jeu, et la table des textes du remake (i18n.c) */
void game_set_lang(Game *g, int id)
{
    if (id < 0 || id >= TR__COUNT) id = TR_EN;
    char path[1024]; Lang nl;
    snprintf(path, sizeof path, "%s/LANG%d-0.DAT", g->datadir, id);
    if (lang_load(&nl, path)) return;                  /* fichier absent : on garde la langue en cours */
    lang_free(&g->lang); g->lang = nl;
    g->lang_id = id; tr_lang = id;
    for (int i = 0; i < g->ndefs; i++)
        if (g->defs[i].name_lang >= 0) nice_name(g->defs[i].name, sizeof g->defs[i].name, lang(g, g->defs[i].name_lang));
}

static int def_available(Game *g, const ItemDef *d)
{
    switch (d->kind) {
    case ITEM_RIDE: case ITEM_LOOP: return g->w.r_avail[d->model];
    case ITEM_SHOP: return g->w.s_avail[d->model];
    case ITEM_TREE: case ITEM_TOILET: case ITEM_FENCE: case ITEM_LAKE: return g->w.d_avail[d->model];
    default: return 1;
    }
}

static int def_cost(Game *g, const ItemDef *d)
{
    if (d->kind == ITEM_RIDE || d->kind == ITEM_LOOP) return g->w.r_cost[d->model];
    if (d->kind == ITEM_SHOP) { econ_world_init(&g->sim); return g->w.s_cost[d->model]; }   /* 0x51111 : prix gonflés */
    if (d->kind == ITEM_STAFF) return g->w.park.wage[d->model];       /* salaires modifiés par les négociations */
    return d->cost;
}

int game_find_def(Game *g, int kind, int model)
{
    for (int i = 0; i < g->ndefs; i++) if (g->defs[i].kind == kind && g->defs[i].model == model) return i;
    return -1;
}

/* Ancre d'une attraction : la case sous la souris, comme l'original (ordre 0x0A = 0xD6676, 0x2EBB7 pose les cases
   ancrage + décalages +0x34, qui vont de −3 à 0) : l'empreinte s'étend vers le haut et la gauche du curseur.
   Le remake centrait l'empreinte sous le curseur (une case plus bas et plus à droite) : retiré. */
static void ride_anchor(Game *g, int model, int tx, int ty, int *ax, int *ay)
{
    (void)g; (void)model;
    *ax = tx; *ay = ty;
}

int game_place(Game *g, int def, int tx, int ty)
{
    Sim *s = &g->sim;
    if (def < 0 || def >= g->ndefs || !in_map(tx, ty)) return 0;
    const ItemDef *d = &g->defs[def];
    int ok = 0;
    switch (d->kind) {
    case ITEM_PATH: ok = place_path(s, tx, ty); break;
    case ITEM_QUEUE: ok = place_queue(s, tx, ty); break;
    case ITEM_ONEWAY: ok = place_oneway(s, tx, ty, 0); if (!ok) toast(g, T("Une flèche se pose sur une allée")); break;
    case ITEM_TREE: ok = place_tree(s, tx, ty, d->model); break;
    case ITEM_TOILET: ok = place_toilet(s, d->model, tx, ty); break;
    case ITEM_STAFF: ok = hire_staff(s, d->model, tx, ty); if (!ok) toast(g, T("Posez l'employé sur l'herbe ou une allée")); break;
    case ITEM_RIDE: {
        int ax, ay; ride_anchor(g, d->model, tx, ty, &ax, &ay);
        int md = g->rules.ride[d->model].mode;
        int r = place_ride(s, d->model, ax, ay);
        if (r == -2) toast(g, T("Pas assez d'argent"));
        else if (r == -4) {                              /* 0x2EBB7 : LANG 213 (0x354 / 4) ; l'outil reste celui de la station */
            char m2[200]; snprintf(m2, sizeof m2, T("%s (bouton « Circuit » de la carte)"), lang_nice(g, 0, 213)); toast(g, m2);
        }
        else if (r < 0) toast(g, T("Emplacement impossible"));
        else {
            ok = r;
            if (md == 6) { g->tool = TOOL_TRACK; g->track_ride = r; g->track_model = d->model; toast(g, T("Entrée et sortie sont dans la station : file sur la case verte. Fermez la boucle puis ouvrez")); }
            else if (md == 4 || md == 28) toast(g, T("Entrée et sortie sont dans la station : reliez la case verte à une allée par une file"));
            else if (g->w.placing == r) { g->tool = TOOL_DOOR; toast(g, T("Posez l'entrée de l'attraction")); }
        }
        break;
    }
    case ITEM_FENCE: ok = place_fence(s, d->model, tx, ty); break;
    case ITEM_LAKE:
        ok = place_lake(s, d->model, tx, ty, 0);
        if (!ok) toast(g, T("Il faut 3 × 3 cases d'herbe libre"));
        break;
    case ITEM_LOOP: {
        int r = place_loop(s, d->model, tx, ty);
        const RideModel *m = &g->rules.ride[d->model];
        if (r == -2) toast(g, T("Pas assez d'argent"));
        else if (r <= 0) toast(g, (m->lang == 0xAF || m->lang == 0x108)
            ? T("Cliquez sur la 1re de 3 pièces droites est-ouest, à la même hauteur")
            : T("Cliquez sur la 1re de 4 pièces droites nord-sud (vers le nord), à la même hauteur"));
        else ok = r;
        if (g->music) music_sfx(g->music, SFX_TRACK, 1);   /* 0x2DAB3 : après 0x29E03, ROLBLD que la pose réussisse ou non */
        break;
    }
    case ITEM_SHOP: {
        int r = place_shop(s, d->model, tx, ty);
        if (r == -2) toast(g, T("Pas assez d'argent"));
        else if (r < 0) toast(g, T("Emplacement impossible"));
        else ok = r;
        break;
    }
    }
    /* exécuteur 0x2CCF8 (ordres du joueur) : haie 0x287D8, allée 0x28943, file 0x28E5A, lac 0x412E0 réussis → DIG */
    if (ok > 0 && g->music && (d->kind == ITEM_FENCE || d->kind == ITEM_PATH || d->kind == ITEM_QUEUE || d->kind == ITEM_LAKE))
        music_sfx(g->music, SFX_DIG, 1);
    return ok;
}

/* ------------------------------------------------------------- simulation */
static void mouse_world(Game *g, int *wx, int *wy);
static void orig_keys(Game *g, int key);
static int lg_view(const Game *g);
static int lg_vs(const Game *g);

void game_tick(Game *g)
{
    { int wx, wy; mouse_world(g, &wx, &wy); g->w.mouse_x = (int16_t)wx; }
    g->w.sel_obj = (int16_t)(g->legacy ? g->lg_selobj : g->selected);   /* 0xD6678 */
    world_tick(&g->sim);
    if (g->w.msg_new) { g->w.msg_new = 0; adv_push(g, g->w.msg); }
    if (g->w.adv_new) { g->w.adv_new = 0; char t[240]; adv_format(g, t, sizeof t); adv_push(g, t); }
}

/* -------------------------------------------------------------- rendu */

static void tile_origin(const Game *g, int tx, int ty, int *sx, int *sy)
{
    *sx = tx * 24 + ty * 8 - g->w.camx;
    *sy = ty * 16 - g->w.camy;
}

static void outline(Game *g, int tx, int ty, uint8_t c)
{
    int sx, sy; tile_origin(g, tx, ty, &sx, &sy);
    for (int i = 0; i < 24; i++) { surf_pset(&g->fb, sx + i, sy, c); surf_pset(&g->fb, sx + i + 8, sy + 15, c); }
    for (int j = 0; j < 16; j++) { surf_pset(&g->fb, sx + j / 2, sy + j, c); surf_pset(&g->fb, sx + 23 + j / 2, sy + j, c); }
}

/* 0x1C90B / 0x1D87A : origine de la case + (largeur × sous-x / 256 + sous-y / 32, sous-y / 16) */
static void obj_screen(const Game *g, const Obj *o, int *px, int *py)
{
    int tx = o->x >> 8, ty = o->y >> 8, sx = o->x & 255, sy = o->y & 255;
    /* 0x1B837 : sol et listes d'objets partagent l'origine (x, 16 × rangée) ; mode 320×200 (0xDE5F6 = 8) */
    *px = tx * 24 + ty * 8 + 24 * sx / 256 + sy / 32 - g->w.camx;
    *py = ty * 16 + sy / 16 - g->w.camy;
}

/* Le sprite MBLK d'une case vaut son type + 1 (l'entrée 0 de MBLK est vide) : vérifié en
   redessinant la carte de SAVE/DEMO.GY */
static int ground_sprite(Game *g, int type)
{
    int id = type + 1;
    if (id >= g->blk.count || !g->blk.e[id].w) return 2;
    return id;
}

/* ----------------------------------------------------------- pince (outil 0x13) et outil 0x15, communs aux deux thèmes */
static int cur_sel(Game *g) { return g->legacy ? g->lg_selobj : g->selected; }
static int PINCE_WX = -1000, PINCE_WY = -1000;                   /* souris en points du monde (thème Legacy, posé par lg_main_view) */   /* 0xD6678 : objet choisi */
static int pince_ok(Game *g, int x, int y) { return in_map(x, y) && !(props_at(&g->sim, x, y) & MASK_ARTIST); }   /* 0x15FBD : & 0x39C5 */
static int pince_take(Game *g, int i)                             /* 0x15FBD cas 0x10 : pas pendant une réparation (10..16) */
{
    Obj *o = &g->w.o[i];
    if (i <= 0 || o->cls != CL_STAFF || (o->state >= 10 && o->state <= 16) || o->state == S_HELD) return 0;
    if (g->w.route_edit) g->w.route_edit = 0;
    g->tool = TOOL_NONE; g->w.placing = 0;                       /* 0xD6670 = 0x13 remplace l'outil courant */
    g->pince = i; g->pince_state = o->state; g->pince_clk = -1; o->state = S_HELD;
    return 1;
}
static void pince_release(Game *g, int put_back)                   /* annulation : il reprend ce qu'il faisait (ajout) */
{
    if (g->pince > 0) { Obj *o = &g->w.o[g->pince]; if (put_back && o->cls == CL_STAFF && o->state == S_HELD) o->state = (uint8_t)g->pince_state; }
    g->pince = 0; if (g->lg_tool == 0x13) g->lg_tool = 0;
}
static int pince_drop(Game *g, int x, int y)                      /* ordre 0x22 → 0x348ED */
{
    if (g->pince <= 0 || !pince_ok(g, x, y)) return 0;
    staff_drop(&g->sim, g->pince, x, y);
    g->pince = 0; if (g->lg_tool == 0x13) g->lg_tool = 0;
    return 1;
}
static void pince_check(Game *g)                                  /* l'outil a changé, l'employé est parti… */
{
    if (g->pince > 0) {
        const Obj *o = &g->w.o[g->pince];
        if (o->cls != CL_STAFF || o->state != S_HELD) { g->pince = 0; if (g->lg_tool == 0x13) g->lg_tool = 0; }
        else if (g->tool != TOOL_NONE || (g->legacy && g->lg_tool != 0x13)) pince_release(g, 1);
        else if (g->w.clock != g->pince_clk) {                   /* 0x149A4 : image suivante tous les 4 tops */
            g->pince_clk = g->w.clock;
            Obj *m = &g->w.o[g->pince];
            if (!(g->w.clock & 3) && m->frame > 0 && m->frame < g->anim.nfra) m->frame = (int16_t)g->anim.fra[m->frame].next;
        }
    } else if (g->lg_tool == 0x13) g->lg_tool = 0;
    if (g->lg_tool == 0x15) { int sl = g->send_staff; if (sl <= 0 || g->w.o[sl].cls != CL_STAFF || (g->legacy && sl != g->lg_selobj)) g->lg_tool = 0; }
}

static void draw_anim_tile(Game *g, int frame, int tx, int ty)
{
    int sx, sy; tile_origin(g, tx, ty, &sx, &sy);
    anim_draw(&g->fb, &g->spr, &g->anim, frame, sx + 16, sy + 8);
}

/* 0x69840 : les éléments MELE au drapeau 0x80 sont des places de passager. Sans passager, on ne
   les dessine pas ; sinon chaque place reçoit un passager de la liste (rotation selon les boucles
   d'animation pour les catégories 0 et 1), et le sprite est remplacé selon le type du visiteur
   (table 0xB9A78), recalé par le milieu en x et par le bas en y. */
/* 0x1DD27 (voiture sur la voie) : éléments ordinaires dessinés (sauf le sprite 0xBA) ; chaque élément « passager »
   (drapeau 0x80) prend le passager suivant de la voiture (+0x47, puis +0x47 de chacun), avec son sprite selon le
   type de visiteur (0xB9A78, recalé par le milieu et le bas) ; voiture vide : rien. Monorail (voie de type 3) hors
   état 0x22 : la place est sautée sans être dessinée. */
static void draw_car_frame(Game *g, int frame, int x, int y, int head, int skip_riders)
{
    if (frame <= 0 || frame >= g->anim.nfra) return;
    if (anim_tiny_dx) { anim_draw(&g->fb, &g->spr, &g->anim, frame, x, y); return; }   /* tout petit : 0x67182, sans passagers */
    int e = g->anim.fra[frame].elem, guard = 0, p = head;
    while (e > 0 && e < g->anim.nele && guard++ < 256) {
        const AnimElem *el = &g->anim.ele[e];
        e = el->next;
        if (!(el->flags & 0x80)) { if (el->tab_off != 0xBA) spr_draw_ex(&g->fb, &g->spr, el->tab_off / 6, x + el->x, y + el->y, el->flags & 1); continue; }
        if (p <= 0 || p >= MAX_OBJ) continue;
        const Obj *r = &g->w.o[p];
        p = r->next;
        if (skip_riders) continue;
        int spr = el->tab_off / 6, dx = 0, dy = 0;
        for (int j = 0; j < 47; j++)
            if (g->rules.rider_spr[0][j] == el->tab_off) {
                int ns = g->rules.rider_spr[r->type & 7][j] / 6;
                if (ns > 0 && ns < g->spr.count && spr < g->spr.count) {
                    dx = g->spr.e[spr].w / 2 - g->spr.e[ns].w / 2;
                    dy = g->spr.e[spr].h - g->spr.e[ns].h;
                    spr = ns;
                }
                break;
            }
        spr_draw_ex(&g->fb, &g->spr, spr, x + el->x + dx, y + el->y + dy, el->flags & 1);
    }
}

static void draw_ride_frame(Game *g, const Obj *o, int frame, int x, int y)
{
    if (frame <= 0 || frame >= g->anim.nfra) return;
    if (anim_tiny_dx) { anim_draw(&g->fb, &g->spr, &g->anim, frame, x, y); return; }   /* 0x69840 : 0xD667C & 8 → 0x67182 seul */
    const RideModel *m = &g->rules.ride[o->model];
    int riders[40], n = 0;
    for (int p = o->next; p && n < 36; p = g->w.o[p].next) riders[n++] = p;   /* 0x69840 : 36 au plus */
    int seats = g->w.r_seats[o->model] > 0 ? g->w.r_seats[o->model] : 1;
    if (seats > 40) seats = 40;
    int cat = m->naus, mode = (cat < 2 || cat == 5 || cat == 7 || (cat == 9 && o->phase) || cat == 8) ? 0 : 2;
    if (!n) mode = 2;
    /* 0x69840 (catégories ≠ 8) : tableau de 40 places = la liste des passagers ; s'il y en a plus que de places,
       les premiers de la liste sont retirés (0) ; s'il en manque, places vides (−1). Chaque élément « passager »
       prend, en reculant depuis l'indice de départ (nombre de passagers ; catégories 0 et 1 : décalé de +0x20 %
       places pour la rotation), la première case non nulle, puis la vide. Comme les nouveaux arrivent en tête de
       liste, chacun garde sa place quand l'attraction se remplit. */
    int arr[40] = { 0 }, start = n;
    for (int k = 0; k < n; k++) arr[k] = riders[k];
    if (cat < 2) { int rot = o->loops % seats; start = n < seats ? (n + rot) % seats : rot + (n - seats); }
    if (seats < n) for (int k = n - seats - 1; k >= 0; k--) arr[k] = 0;
    else for (int k = n; k < seats; k++) arr[k] = -1;
    if (cat == 8 && n) {   /* 0x69840 (catégorie 8, le labyrinthe) : le décor seul (1er élément), puis UN visiteur montré */
        int ri = (int)(o - g->w.o);
        static int16_t cur[MAX_OBJ], prev[MAX_OBJ], fr[MAX_OBJ], dx[MAX_OBJ], dy[MAX_OBJ]; static int32_t lastclk[MAX_OBJ];
        int e0 = g->anim.fra[frame].elem;
        if (e0 > 0 && e0 < g->anim.nele) { const AnimElem *el = &g->anim.ele[e0]; spr_draw_ex(&g->fb, &g->spr, el->tab_off / 6, x + el->x, y + el->y, el->flags & 1); }
        if (ri <= 0 || ri >= MAX_OBJ) return;
        int pid = cur[ri] < 0 ? -cur[ri] : cur[ri], inside = 0;
        for (int k = 0; k < n; k++) inside |= riders[k] == pid;
        if (cur[ri] && !inside) cur[ri] = 0;                /* (remake) le visiteur montré est sorti */
        if (!cur[ri]) {
            /* tirage parmi la liste (+0x47) et 3 fois −(dernier de la liste), différent du précédent (+0x85) ;
               remake : tirage hors du générateur de la simulation (le dessin ne doit pas la changer) */
            int arr[40], N = 0;
            for (int k = 0; k < n && N < 36; k++) arr[N++] = riders[k];
            for (int k = 0; k < 3; k++) arr[N++] = -riders[n - 1];
            int v = arr[0];
            for (int t = 0; t < N; t++) { v = arr[rand() % N]; if (v != prev[ri]) break; }
            cur[ri] = prev[ri] = (int16_t)v;
            const Obj *p = &g->w.o[v < 0 ? -v : v];
            /* 0xB4E5A : décalages de l'écran 640 (SVGA agrandi : les tables de sprites sont doublées au chargement, pas
               celle-ci) ; ici, à l'échelle des sprites d'origine, ÷ 2 — sans quoi l'animation sort du labyrinthe */
            if (v < 1) { int k = rand() % 9; fr[ri] = (int16_t)anim_first(&g->anim, g->rules.maze_fx[k][0]); dx[ri] = g->rules.maze_fx[k][1] / 2; dy[ri] = g->rules.maze_fx[k][2] / 2; }
            else { fr[ri] = (int16_t)anim_first(&g->anim, g->rules.maze_walk[p->type & 7]); dx[ri] = dy[ri] = 0; }
        }
        for (int st = (int)(g->w.clock / 4 - lastclk[ri] / 4); st > 0 && st < 64; st--) {   /* image suivante tous les 4 tops */
            fr[ri] = (int16_t)anim_next(&g->anim, fr[ri]);
            if (fr[ri] <= 0 || fr[ri] >= g->anim.nfra || (g->anim.fra[fr[ri]].flags & 0x100)) { cur[ri] = 0; lastclk[ri] = g->w.clock; return; }
        }
        lastclk[ri] = g->w.clock;
        if (fr[ri] > 0 && fr[ri] < g->anim.nfra) anim_draw(&g->fb, &g->spr, &g->anim, fr[ri], x + dx[ri], y + dy[ri]);
        return;
    }
    int e = g->anim.fra[frame].elem, guard = 0;
    while (e > 0 && e < g->anim.nele && guard++ < 256) {
        const AnimElem *el = &g->anim.ele[e];
        e = el->next;
        if (!(el->flags & 0x80)) { spr_draw_ex(&g->fb, &g->spr, el->tab_off / 6, x + el->x, y + el->y, el->flags & 1); continue; }
        if (mode != 0) continue;
        const Obj *p;
        {
            int v = 0, guard2 = 0;
            do { if (start <= 0) start = 40; start--; v = arr[start]; } while (v == 0 && ++guard2 < 41);
            if (v == 0) continue;
            arr[start] = 0;
            if (v < 0) continue;                           /* place vide */
            p = &g->w.o[v];
        }
        int spr = el->tab_off / 6, dx = 0, dy = 0;
        if (p->type) {
            for (int j = 0; j < 47; j++)
                if (g->rules.rider_spr[0][j] == el->tab_off && g->rules.rider_spr[p->type & 7][j]) {
                    int ns = g->rules.rider_spr[p->type & 7][j] / 6;
                    if (ns > 0 && ns < g->spr.count && spr < g->spr.count) {
                        dx = g->spr.e[spr].w / 2 - g->spr.e[ns].w / 2;
                        dy = g->spr.e[spr].h - g->spr.e[ns].h;
                        spr = ns;
                    }
                    break;
                }
        }
        spr_draw_ex(&g->fb, &g->spr, spr, x + el->x + dx, y + el->y + dy, el->flags & 1);
    }
}

/* Bus (0x1DD27, états 0x14 / 0x16 / 0x18) : avant, milieu répété +0x26 fois, arrière (table 0xB7870), chaque
   morceau décalé de la largeur de sa frame ; origine de la case + sous-position, comme les autres objets (relu). */
/* 0x1F205 : pièce de voie au centre de la case (+12, +8) ; pied (fiche +0) sur l'herbe, sinon poteau
   (fiche +2) 12 px plus bas ; un poteau par niveau (un de moins sur les formes 12 et 15) ; voie à
   −(hauteur + 1) × 12. Monorail : animations 0x562/2 et 0x3AA/2. */
static void draw_track(Game *g, const Obj *o)
{
    Surface8 *fb = &g->fb;
    int ox, oy; tile_origin(g, o->x >> 8, o->y >> 8, &ox, &oy);
    int cx = ox + 12, cy = oy + 8;
    int tt = g->w.map[o->y >> 8][o->x >> 8].type, pr = g->rules.props[tt];
    if (o->type == 3) {
        if (o->shape2 == 0) { anim_draw(fb, &g->spr, &g->anim, anim_first(&g->anim, 0x562 / 2), cx, cy); return; }
        if (pr == 0 || (pr & 0x400)) anim_draw(fb, &g->spr, &g->anim, anim_first(&g->anim, 0x3AA / 2), cx, cy);
        anim_draw(fb, &g->spr, &g->anim, o->frame, cx, cy - 24);
        return;
    }
    if (o->shape2 == 0) { anim_draw(fb, &g->spr, &g->anim, o->frame, cx, cy); return; }
    const uint8_t *rec = g->rules.trk_rec[o->type & 3][o->shape2 >= 0 && o->shape2 < 24 ? o->shape2 : 0];
    int foot = rec[0] | rec[1] << 8, pole = rec[2] | rec[3] << 8;
    if (pr == 0 || (pr & 0x400)) anim_draw(fb, &g->spr, &g->anim, anim_first(&g->anim, foot), cx, cy);
    else anim_draw(fb, &g->spr, &g->anim, anim_first(&g->anim, pole), cx, cy + 12);
    int n = (o->shape2 == 12 || o->shape2 == 15) ? o->height - 1 : o->height;   /* un poteau de moins pour 12 et 15… */
    for (int k = 0; k < n; k++) anim_draw(fb, &g->spr, &g->anim, anim_first(&g->anim, pole), cx, cy - 12 * k);
    int ty = cy - (o->height + 1) * 12;                    /* …mais la voie reste à −(h + 1) × 12 (0x1F205) */
    if (o->state == 0x13 || o->state == 0x15) {           /* 0x1FEB5 : le looping, puis chaque voiture = image n° +0x7C */
        int ly = cy - (n + 1) * 12;                       /* 0x1F205 : ici −(poteaux dessinés + 1) × 12 (12 et 15 : un de moins) */
        /* 0x1FEB5 : de l'image de la pièce, seul le 1er élément (la boucle) ; puis pour chaque voiture (+0x7A), l'image
           n° +0x7C de l'animation (+0x90 si la 1re voiture va dans l'autre sens), SANS son 1er élément, et ses éléments
           « passager » (0x80) avec le visiteur de la voiture (+0x47), sprite selon son type (0xB9A78) */
        if (o->frame > 0 && o->frame < g->anim.nfra) {
            int e0 = g->anim.fra[o->frame].elem;
            if (e0 > 0 && e0 < g->anim.nele) { const AnimElem *el = &g->anim.ele[e0]; spr_draw_ex(fb, &g->spr, el->tab_off / 6, cx + el->x, ly + el->y, el->flags & 1); }
        }
        int base = o->anim;
        if (o->lp_list && g->w.o[o->lp_list].dir > 1) base = o->lp_anim;
        for (int k = o->lp_list; k; k = g->w.o[k].lp_next) {
            int f = anim_first(&g->anim, base);
            for (int j = g->w.o[k].lp_frame; j > 0 && f > 0; j--) { int nf = anim_next(&g->anim, f); if (nf == f || nf <= 0) break; f = nf; }
            if (f <= 0 || f >= g->anim.nfra) continue;
            int e = g->anim.fra[f].elem;
            if (e > 0 && e < g->anim.nele) e = g->anim.ele[e].next;   /* sans le 1er élément */
            int rider = g->w.o[k].head;
            for (int guard = 0; e > 0 && e < g->anim.nele && guard < 256; guard++) {
                const AnimElem *el = &g->anim.ele[e];
                e = el->next;
                if (!(el->flags & 0x80)) { spr_draw_ex(fb, &g->spr, el->tab_off / 6, cx + el->x, ly + el->y, el->flags & 1); continue; }
                if (rider <= 0 || rider >= MAX_OBJ || g->w.o[rider].cls != CL_PEEP) continue;
                int spr = el->tab_off / 6, dx = 0, dy = 0, t = g->w.o[rider].type & 7;
                if (t) for (int j = 0; j < 47; j++)
                    if (g->rules.rider_spr[0][j] == el->tab_off) {
                        int ns = g->rules.rider_spr[t][j] / 6;
                        if (ns > 0 && ns < g->spr.count && spr < g->spr.count) { dx = g->spr.e[spr].w / 2 - g->spr.e[ns].w / 2; dy = g->spr.e[spr].h - g->spr.e[ns].h; spr = ns; }
                        break;
                    }
                spr_draw_ex(fb, &g->spr, spr, cx + el->x + dx, ly + el->y + dy, el->flags & 1);
            }
        }
        if (o->type == 1) anim_draw(fb, &g->spr, &g->anim, anim_first(&g->anim, 0x2DC / 2), cx, ly);
    } else if (o->frame > 0) anim_draw(fb, &g->spr, &g->anim, o->frame, cx, ty);
}

static void draw_bus(Game *g, const Obj *b)
{
    int px, py; obj_screen(g, b, &px, &py);
    /* 0x1DD27 : les bruits du bus partent du DESSIN, donc seulement quand il est à l'écran */
    /* Chaque son une seule fois par passage du bus (drapeaux 2 et 4, remis à 0 à sa création) : BUSCOME quand il
       apparaît à l'écran en arrivant (l'original le joue en x = 36, sous-x 0x80, s'il est visible), BUSAWAY quand il
       repart de l'arrêt (fin de l'attente, +0x14 = 1) */
    Obj *bm = &g->w.o[g->w.bus];
    int on = px > -200 && px < WORLD_W - 8 && py > -40 && py < WORLD_H + 40;   /* vraiment visible */
    if (g->music && on) {
        if (!(bm->flags & 2) && !(b->flags & 1) && (b->state == BUS_DRIVE || b->state == BUS_UNLOAD)) {   /* il entre dans l'écran en arrivant */
            music_sfx(g->music, SFX_BUSCOME, 1); bm->flags |= 2;
        }
        if (!(bm->flags & 4) && ((b->state == BUS_WAIT && b->timer <= 1) || (b->state == BUS_DRIVE && (b->flags & 1)))) { music_sfx(g->music, SFX_BUSAWAY, 1); bm->flags |= 4; }
    }
    int set = g->w.park.bus_level >= 9 ? 1 : 0, mid = g->w.park.bus_level - (set ? 9 : 0);
    const int16_t *A = g->rules.bus_anim[set];
    int x = px, y = py;
    int f = anim_first(&g->anim, A[0]);
    anim_draw(&g->fb, &g->spr, &g->anim, f, x, y);
    for (int k = 0; k < mid; k++) {
        f = anim_first(&g->anim, A[1]);
        anim_draw(&g->fb, &g->spr, &g->anim, f, x, y);
        if (f > 0 && f < g->anim.nfra) x += g->anim.fra[f].w;
    }
    f = anim_first(&g->anim, A[2]);
    anim_draw(&g->fb, &g->spr, &g->anim, f, x, y);
}

/* Son positionnel (amélioration) : un bruitage placé à l'abscisse ux de l'écran (points de l'interface) est réparti
   entre gauche et droite ; hors de l'écran (case connue), il baisse avec la distance. Sinon : comme l'original. */
static void snd_ui(Game *g, int id, int once, int ux, int uy)
{
    if (!g->music) return;
    if (!game_enh(g, E_PANSND)) { music_sfx(g->music, id, once); return; }
    int half = UI_W / 2, pan = (ux - half) * 127 / (half ? half : 1);
    int out = ux < 0 ? -ux : ux > UI_W ? ux - UI_W : 0, outy = uy < 0 ? -uy : uy > UI_H ? uy - UI_H : 0;
    int att = 256 - (out + outy) * 256 / UI_W; att = att < 48 ? 48 : att;
    music_sfx_at(g->music, id, once, pan, att);
}
static void snd_fb(Game *g, int id, int once, int px, int py) { snd_ui(g, id, once, px * game_world_scale(g), py * game_world_scale(g)); }
static void snd_at_tile(Game *g, int id, int once, int tx, int ty)
{
    if (tx < 0 || !game_enh(g, E_PANSND)) { if (g->music) music_sfx(g->music, id, once); return; }
    int sx, sy; tile_origin(g, tx, ty, &sx, &sy);
    snd_fb(g, id, once, sx + 16, sy + 8);
}

/* Après le dessin (0x1B837) : rien trouvé -> arrêt ; sinon le morceau de l'attraction (+0xB7),
   tempo 0x70 − 2 × (+0x13), et vibrato de hauteur si l'usure dépasse la fiabilité (+0xA8) */
static void ride_music(Game *g)
{
    if (!g->music) return;
    /* bruitages demandés par la simulation et clics de boutons (0x80C80(0, 1)) */
    for (int k = 0; k < g->sim.sfx_n; k++) snd_at_tile(g, g->sim.sfx_q[k], g->sim.sfx_q[k] != SFX_SICK, g->sim.sfx_tx[k], g->sim.sfx_ty[k]);
    g->sim.sfx_n = 0;
    {   /* 0x7401C / 0x7B65C → 0x40D3E : musique et bruitages coupés pendant la fin d'année et l'enchère ; ensuite la foule
           reprend si le parc est ouvert (0x80568) */
        int ye = g->screen == SCREEN_GAME && (g->auc_on || (g->w.park.aw_year > 0 && g->aw_seen != g->w.park.aw_year));
        if (ye && !g->ye_mute) { g->ye_mute = 1; music_sfx_stop_all(g->music); music_stop(g->music); g->music_state = 0; g->atmos_vol = 0; }
        if (ye) {
            g->sim.sfx_n = 0;
            if (g->ui.clicks) { music_sfx_cat(g->music, g->click_snd > 0 ? g->click_snd : SFX_BUTTON, 0, MUSIC_CAT_UI); g->ui.clicks = 0; }
            g->click_snd = SFX_BUTTON;
            music_update(g->music, 1000 / 30);
            return;
        }
        if (g->ye_mute) { g->ye_mute = 0; if (g->w.park.open && g->screen == SCREEN_GAME) music_sfx_loop_open(g->music, SFX_ATMOS, 0); }
    }
    if (g->ui.clicks) { music_sfx_cat(g->music, g->click_snd > 0 ? g->click_snd : SFX_BUTTON, 0, MUSIC_CAT_UI); g->ui.clicks = 0; }
    g->click_snd = SFX_BUTTON;
    {   /* 0x20FF5 : ouverture du parc (K+0x18 = 1) → 0x80568(0, ATMOS2, 3, volume de foule 0xB14B4) : la foule à mi-volume */
        static int was_open = -1, was_game = 0;
        int in_game = g->screen == SCREEN_GAME;
        if (in_game && was_game && was_open == 0 && g->w.park.open) music_sfx_loop_open(g->music, SFX_ATMOS, g->atmos_vol);
        if (!in_game && was_game) { g->atmos_vol = 0; music_sfx_loop(g->music, SFX_ATMOS, 0); }   /* on quitte le parc : la foule se tait */
        was_open = g->w.park.open; was_game = in_game;
    }
    /* 0x12B1F : ambiance de foule toutes les 32 horloges, volume = visiteurs / 4 + 20 (max 70), 0 = arrêt */
    if (g->screen == SCREEN_GAME && (g->w.clock & 0x1F) == 0 && g->lg_scr != 0x144 && g->lg_scr != 0x14E && !g->w.neg.kind) {   /* pas de foule dans la bourse (0x81984) */
        int n = g->w.park.present, vol = n <= 0 ? 0 : n / 4 + 20;
        if (vol > 0x46) vol = 0x46;
        if (vol != g->atmos_vol) { g->atmos_vol = vol; music_sfx_loop(g->music, SFX_ATMOS, vol); }
    } else if (g->screen != SCREEN_GAME && g->atmos_vol) { g->atmos_vol = 0; music_sfx_loop(g->music, SFX_ATMOS, 0); }
    music_update(g->music, 1000 / 30);                     /* le jeu tourne à 30 images/s */
    if (g->screen == SCREEN_GAME) g->lgf_quiet = 0;
    else if (g->lgf_quiet) {                               /* formulaire Legacy : pas de musique d'attraction du parc de fond */
        if (g->music_state) { music_stop(g->music); g->music_state = 0; }
        return;
    }
    if (g->music_state == -1) { music_stop(g->music); g->music_state = 0; return; }
    if (g->music_state != 1) return;
    const Obj *r = &g->w.o[g->music_ride];
    if (r->cls != CL_RIDE) { music_stop(g->music); g->music_state = 0; return; }
    music_play_cat(g->music, g->rules.ride[r->model].music, MUSIC_CAT_RIDE);
    music_tempo(g->music, 0x70 - 2 * r->delay);
    music_worn(g->music, r->wear > g->w.r_rel[r->model]);
}

/* ============================================================== météo (dessin) */
static int wr(Game *g, int n) { g->wrng = g->wrng * 1103515245u + 12345u; return n > 0 ? (int)((g->wrng >> 16) % (unsigned)n) : 0; }
static void wplot(Surface8 *fb, int x, int y, int c) { if (x >= 0 && x < fb->w && y >= 0 && y < fb->h) fb->px[y * fb->w + x] = (uint8_t)c; }

static void wline(Surface8 *fb, int x0, int y0, int x1, int y1, int c)
{
    int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy;
    for (int n = 0; n < 4000; n++) {
        wplot(fb, x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}

/* 0x47E39 : un éclair blanc (0xF2) depuis le haut, n segments de 0..19 px vers le bas, écart ± 0..14,
   embranchements (4 chances sur 10, n / 2 segments) */
static void bolt(Game *g, int n)
{
    Surface8 *fb = &g->fb;
    int x = wr(g, fb->w), y = wr(g, 0x32), br = 3;          /* 3e argument : l'appel ne le pousse pas (valeur au hasard de la pile) ; 3 ici */
    wline(fb, x, 0, x, y, 0xF2);
    for (int k = 0; k < n; k++) {
        int ny = y + wr(g, 0x14), d = wr(g, 0xF); if (wr(g, 0x14) < 9) d = -d;
        int nx = x + d, left = nx < x;
        wline(fb, x, y, nx, ny, 0xF2);
        x = nx; y = ny;
        if (wr(g, 10) < 4 && br > 1) {
            br--;
            int bx = x, by = y;
            for (int j = 0; j < n / 2; j++) {
                int cy = by + wr(g, 0x14), cx = left ? bx - wr(g, 0x14) : bx + wr(g, 0x14);
                wline(fb, bx, by, cx, cy, 0xF2); bx = cx; by = cy;
            }
        }
    }
}

/* 0x11F44 : pluie 0x47606(180, 6, vent), orage 0x47606(180, 6, vent, 50, 1, 2, 150), neige 0x47A27(360, vent).
   Remake : densités rapportées de l'écran 640 × 480 de l'original à la taille de la vue (qui change avec la fenêtre). */
static void render_weather(Game *g)
{
    Surface8 *fb = &g->fb;
    int wt = g->w.weather, wind = g->w.wind;
    memcpy(&g->vpal, &g->pal, sizeof g->vpal);
    if (wt != g->last_weather) { g->last_weather = wt; g->fl_count = g->fl_target = g->fl_phase = 0; }
    if (!(wt & 7) || g->screen != SCREEN_GAME) return;
    double area = (double)fb->w * fb->h / (640.0 * 480.0);
    if (wt & 2) {                                           /* 0x4790C puis 0x47A27 */
        int n = (int)(360 * area); if (n > 1600) n = 1600;
        if (g->nsnow != n) {
            g->nsnow = n;
            for (int i = 0; i < n; i++) {
                int16_t *f = g->snow[i]; int sp = (uint8_t)wr(g, 300);
                f[0] = (int16_t)wr(g, fb->w); f[1] = (int16_t)wr(g, fb->h); f[2] = (int16_t)(sp < 100 ? 3 : sp < 200 ? 2 : 1); f[3] = 0;
            }
        }
        static const uint8_t col[4] = { 0, 0x9D, 0x9C, 0xF2 };   /* 0x47A23 */
        for (int i = 0; i < n; i++) {
            int16_t *f = g->snow[i];
            if (!g->paused && f[3] > 1) {                   /* délai +5 = 1 : un pas toutes les 3 images */
                if (f[1] < fb->h * 401 / 480) f[1] = (int16_t)(f[1] + f[2]);
                else { f[1] = (int16_t)wr(g, 5); f[0] = (int16_t)wr(g, fb->w); }
                f[3] = 0;
            } else if (!g->paused) f[3]++;
            int a = (f[1] & 15) - 8; if (a < 0) a = -a;
            int x = f[0] + a + wind;
            if (x > fb->w) { f[0] = (int16_t)wr(g, fb->w); f[1] = (int16_t)wr(g, 5); }
            wplot(fb, x, f[1], col[f[2] & 3]);
        }
        return;
    }
    int n = (int)(180 * area);                              /* pluie / orage : traits de 6 points, 2 px plus bas chacun */
    for (int i = 0; i < n; i++) {
        int x = wr(g, fb->w), y = wr(g, fb->h);
        wplot(fb, x, y, 0xC0);
        for (int k = 1; k < 6; k++) { x += wind * 2; wplot(fb, x, y + k * 2, 0xC0 + k); }
    }
    if (!(wt & 4)) return;
    if (g->fl_phase == 0) {                                 /* éclairs : 0xB9188 compteur, 0xB918A cible, 0xB918C phase */
        if (g->fl_target < g->fl_count) {
            for (int k = 0; k < 2; k++) bolt(g, wr(g, 0x1B));
            g->fl_count = 0; g->fl_target = wr(g, 0x10000) % 50; g->fl_phase = 1;
        } else if (!g->paused) g->fl_count++;
    } else {
        if (g->music && !g->paused) music_sfx(g->music, SFX_THUNDER, 1);   /* 0x80FE0(0, 0xF) */
        for (int k = 0; k < 2; k++) bolt(g, wr(g, 0x1B));
        if (++g->fl_phase > 2) g->fl_phase = 0;
    }
    for (int i = 0; i < 768; i++) g->vpal.rgb[i] = (uint8_t)(g->pal.rgb[i] * (0x100 - 150) >> 8);   /* 0x47D38 */
}

/* 0x1F8F8 / 0x3F49E : sur l'arche gauche, 12 caractères du nom du parc (orange, couleur la plus proche de
   (63, 48, 23)), ou « PARC FERME » (LANG 103, rouge (63, 23, 23)) parc fermé ; le texte avance d'un caractère
   tous les 16 tops (0xD6656) et reboucle sans espace. Police MFONT-0 (table 0xB51C1), espace = 4,
   avance = largeur + 1 ; ',' '.' calés en bas (hauteur de 0x25), '-' à mi-hauteur, '+' ':' à +2. */
static void gate_marquee(Game *g, int x, int y)
{
    if (!g->font_ok) return;
    static const char MAP[] = "%'-0123456789:ABCDEFGHIJKLMNOPQRSTUVWXYZ.,()/";   /* glyphes 1.. de 0xB51C1 */
    char src[64]; int n = 0;
    const char *t = g->w.park.open ? (g->w.park.park_name[0] ? g->w.park.park_name : T("PARC")) : lang(g, 103);
    for (const unsigned char *p = (const unsigned char *)t; *p && n < 60; p++) {   /* UTF-8 → majuscules sans accent */
        unsigned c = *p;
        if (c == 0xC3 && p[1]) { c = p[1]; p++;
            c = (c >= 0x80 && c <= 0x86) || (c >= 0xA0 && c <= 0xA6) ? 'A' : (c == 0x87 || c == 0xA7) ? 'C' :
                (c >= 0x88 && c <= 0x8B) || (c >= 0xA8 && c <= 0xAB) ? 'E' : (c >= 0x8C && c <= 0x8F) || (c >= 0xAC && c <= 0xAF) ? 'I' :
                (c >= 0x92 && c <= 0x96) || (c >= 0xB2 && c <= 0xB6) ? 'O' : (c >= 0x99 && c <= 0x9C) || (c >= 0xB9 && c <= 0xBC) ? 'U' : ' ';
        } else if (c >= 0x80) continue;
        src[n++] = (char)toupper((int)c);
    }
    if (!n) return;
    /* 0x1F8F8 : le texte tel qu'il est rangé (B+0x20, longueur 0x7E822), rebouclé sans séparateur. Parc ouvert : le nom
       est rangé suivi de 3 espaces (0x19xxx : sprintf(B+0x20, « %s   », nom saisi)) ; fermé : LANG 103, « PARC FERME »
       suivi de 4 espaces (que lang.c rogne : on les remet) */
    for (int k = 0, pad = g->w.park.open ? 3 : 4; k < pad && n < 63; k++) src[n++] = ' ';
    char s[13]; int k = (int)((g->w.clock >> 4) % (unsigned)n);
    for (int i = 0; i < 12; i++, k = (k + 1) % n) s[i] = src[k];
    uint8_t col = (uint8_t)pal_nearest(&g->pal, g->w.park.open ? 63 * 4 : 63 * 4, g->w.park.open ? 48 * 4 : 23 * 4, 23 * 4);
    int H = 0x25 < g->font.count ? g->font.e[0x25].h : 8;
    for (int i = 0; i < 12; i++) {
        char c = s[i];
        if (c == ' ') { x += 4; continue; }
        const char *m = strchr(MAP, c);
        int idx = m && c ? (int)(m - MAP) + 1 : 0;
        if (c == '`') idx = 2;
        int dy = 0;
        if (idx && idx < g->font.count) {
            if (c == ',' || c == '.') dy = H - g->font.e[idx].h; else if (c == '-') dy = H / 2; else if (c == '+' || c == ':') dy = 2;
            spr_draw_color(&g->fb, &g->font, idx, x, y + dy, col);
        }
        x += (idx < g->font.count ? g->font.e[idx].w : 0) + 1;
    }
}

/* petite police 0xBA2FC (0x80F34) dans la vue : 6 octets par caractère depuis 0x20, 3 points par rangée, avance 4 */
static void world_tiny(Game *g, int x, int y, const char *t, uint8_t c)
{
    Surface8 *fb = &g->fb;
    for (const unsigned char *p = (const unsigned char *)t; *p; p++, x += 4) {
        unsigned ch = *p; if (ch < 0x20 || ch > 0x7F) ch = '?';
        const uint8_t *gl = &g->rules.tab[0xBA2FC - 0xB0000 + (ch - 0x20) * 6];
        for (int r = 0; r < 6; r++) {
            int pat = (gl[r] / 2 + 1) & 7, yy = y + r;               /* table de sauts 0x80F86 */
            if (yy < 0 || yy >= fb->h) continue;
            for (int b = 0; b < 3; b++) if ((pat >> (2 - b)) & 1 && x + b >= 0 && x + b < fb->w) fb->px[yy * fb->w + x + b] = c;
        }
    }
}

/* 0x1C5E9 : sur le guichet d'une attraction, « NOM V.v  » (0xB00F0 : « %s %d.%d  ») défile par 6 caractères, un cran
   tous les 8 tops (compteur R+0xBB de l'attraction) ; place selon le côté du guichet (+0x12) : table 0xB16C8, ou 0xB16D0
   si le guichet du modèle (+0x2E) est 0x26A ; coordonnées de l'écran 640, divisées par 2 en VGA comme ici */
static void door_sign(Game *g, const Obj *door, int px, int py)
{
    const World *w = &g->w;
    if (door->link <= 0 || w->o[door->link].cls != CL_RIDE) return;
    const Obj *r = &w->o[door->link];
    char nm[64], src[80]; int n = 0;
    snprintf(nm, sizeof nm, "%s %d.%d  ", mdl_name(g, 0, r->model), w->r_version[r->model] / 10, w->r_version[r->model] % 10);
    for (const unsigned char *p = (const unsigned char *)nm; *p && n < 78; p++) {   /* UTF-8 → ASCII (la police s'arrête à 0x7F) */
        unsigned c = *p;
        if (c == 0xC3 && p[1]) { c = p[1]; p++;
            c = (c >= 0x80 && c <= 0x86) ? 'A' : (c >= 0xA0 && c <= 0xA6) ? 'a' : c == 0x87 ? 'C' : c == 0xA7 ? 'c' :
                (c >= 0x88 && c <= 0x8B) ? 'E' : (c >= 0xA8 && c <= 0xAB) ? 'e' : (c >= 0x8C && c <= 0x8F) ? 'I' : (c >= 0xAC && c <= 0xAF) ? 'i' :
                (c >= 0x92 && c <= 0x96) ? 'O' : (c >= 0xB2 && c <= 0xB6) ? 'o' : (c >= 0x99 && c <= 0x9C) ? 'U' : (c >= 0xB9 && c <= 0xBC) ? 'u' :
                c == 0x91 ? 'N' : c == 0xB1 ? 'n' : c == 0x9F ? 's' : '?';
        } else if (c >= 0x80) continue;
        src[n++] = (char)c;
    }
    if (!n) return;
    char s6[7]; int k = (int)((w->clock >> 3) % (unsigned)n);   /* R+0xBB : +1 quand l'horloge passe un multiple de 8 */
    for (int i = 0; i < 6; i++, k = (k + 1) % n) s6[i] = src[k];
    s6[6] = 0;
    int alt = g->rules.ride[r->model].door_kind == 0x26A, d = door->dir & 3;
    const uint8_t *tb = &g->rules.tab[(alt ? 0xB16D0 : 0xB16C8) - 0xB0000 + d * 2];
    world_tiny(g, px + (int8_t)tb[0] / 2, py + (int8_t)tb[1] / 2, s6, g->c_black);
}

/* ============================================================== feux d'artifice (0x6D4B7 .. 0x6E7B2)
   Particules en coordonnées 16.16 de l'écran 640 de l'original, centre de perspective (320, 200) ;
   types (fl & 7) : 1 étincelle, 2 comète (éclate en 120 étincelles), 3 bombe (éclate en 8 comètes) ;
   fl & 8 : 2 × 2 points ; & 0x10 : scintille en fin de vie ; (fl & 0x1E0) >> 5 : rampe de 16 couleurs. */
static unsigned fw_rnd(Game *g, unsigned n)          /* 0x6E7B2 : hasard 16 bits à part */
{
    g->fw.seed = (uint16_t)(g->fw.seed * 0x24A1 + 0x24DF);
    return n ? g->fw.seed % (uint16_t)n : 0;
}

static void fw_sfx(Game *g, int id, int once) { if (g->music && !g->paused) music_sfx(g->music, id, once); }

static void fw_compact(Game *g)                       /* 0x6E673 (la boucle va jusqu'à n inclus) */
{
    int k = 0;
    for (int i = 0; i <= g->fw.n && i < 1001; i++) {
        if (!g->fw.fl[i]) continue;
        g->fw.x[k] = g->fw.x[i]; g->fw.y[k] = g->fw.y[i]; g->fw.z[k] = g->fw.z[i];
        g->fw.vx[k] = g->fw.vx[i]; g->fw.vy[k] = g->fw.vy[i]; g->fw.vz[k] = g->fw.vz[i];
        uint16_t f = g->fw.fl[i]; g->fw.fl[i] = 0; g->fw.fl[k] = f;
        g->fw.life[k] = g->fw.life[i];
        k++;
    }
    g->fw.n = k;
}

static int fw_add(Game *g, int32_t x, int32_t y, int32_t z, int p, uint16_t fl)   /* 0x6E4BA */
{
    if (g->fw.n >= 999) return 0;
    int n = g->fw.n, a, b, c;
    g->fw.x[n] = x; g->fw.y[n] = y; g->fw.z[n] = z;
    do { a = (int)fw_rnd(g, (unsigned)(p * 2) & 0xFFFF) - p; b = (int)fw_rnd(g, (unsigned)(p * 2) & 0xFFFF) - p; c = (int)fw_rnd(g, (unsigned)(p * 2) & 0xFFFF); }
    while (p * p < a * a + b * b);
    g->fw.vx[n] = (int16_t)a; g->fw.vy[n] = b; g->fw.vz[n] = (int16_t)(c - p);
    g->fw.life[n] = (int32_t)fw_rnd(g, 7) + 0x19;
    g->fw.n++; g->fw.fl[n] = fl; g->fw.active++;
    return 1;
}

static void fw_explode(Game *g, int32_t x, int32_t y, int count, int p)   /* 0x6E5FD */
{
    int col = (int)fw_rnd(g, 0x40) * 8 + 1;
    fw_sfx(g, 0x1B + (int)fw_rnd(g, 3), 0);
    for (int k = 0; k < count; k++) fw_add(g, x, y, 0, p, (uint16_t)col);
}

static void fw_burst(Game *g, int32_t x, int32_t y, int p, int count)     /* 0x6D55D : 8 comètes */
{
    if (g->fw.n >= 0x3E3 - count) return;
    for (int k = 0; k < count; k++) {
        int n = g->fw.n;
        g->fw.x[n] = x; g->fw.y[n] = y; g->fw.z[n] = 0;
        g->fw.vx[n] = (int16_t)(((int)fw_rnd(g, (unsigned)(p * 2) & 0xFFFF) - p) * 4);
        g->fw.vy[n] = ((int)fw_rnd(g, (unsigned)(p * 2) & 0xFFFF) - p) * 4;
        g->fw.vz[n] = (int16_t)(((int)fw_rnd(g, (unsigned)(p * 2) & 0xFFFF) - p) * 4);
        g->fw.life[n] = (int32_t)fw_rnd(g, 10) + 0x1E;
        g->fw.n++; g->fw.fl[n] = 2; g->fw.active++;
    }
    fw_sfx(g, 0x1B, 0);
}

static void fw_launch(Game *g)                        /* 0x6D6A8 : bombe (1 fois sur 4) ou comète, du bas de l'écran */
{
    int r = (int)fw_rnd(g, 1000), n = g->fw.n;
    if (fw_rnd(g, 4) == 0 || n > 0x3E4) {
        if (n >= 800) return;
        int a = (int)fw_rnd(g, (unsigned)(r + 1000) * 4);
        int32_t vy = -((int32_t)fw_rnd(g, 10000) + 45000);
        int c = (int)fw_rnd(g, (unsigned)(r + 1000) * 2);
        g->fw.x[n] = ((int32_t)fw_rnd(g, 4) + 0x13E) << 16;
        g->fw.y[n] = ((int32_t)fw_rnd(g, 4) + 0x18E) << 16;
        g->fw.z[n] = 0; g->fw.vx[n] = (int16_t)((a - (r + 1000)) * 2); g->fw.vy[n] = vy; g->fw.vz[n] = (int16_t)(c - r);
        g->fw.life[n] = (int32_t)fw_rnd(g, 10) + 0xF;
        g->fw.n++; g->fw.fl[n] = 3;
    } else {
        g->fw.x[n] = 0x140 << 16;
        g->fw.y[n] = (400 - (int32_t)fw_rnd(g, 100)) << 16;
        g->fw.z[n] = 0;
        g->fw.vx[n] = (int16_t)(((int)fw_rnd(g, (unsigned)(r + 1000) * 4) - (r + 1000)) * 2);
        g->fw.vy[n] = -((int32_t)fw_rnd(g, 10000) + 45000);
        g->fw.vz[n] = (int16_t)((int)fw_rnd(g, (unsigned)(r + 1000) * 2) - r);
        g->fw.life[n] = (int32_t)fw_rnd(g, 10) + 0xF;
        g->fw.n++; g->fw.fl[n] = 2;
    }
    g->fw.active++;
    fw_sfx(g, 0x20, 1);
}

static int fw_move(Game *g)                           /* 0x6DEF3 : vitesse ×16, pesanteur 0x80 ; renvoie 1 si une comète a éclaté */
{
    int exploded = 0;
    for (int i = 0; i < g->fw.n; i++) {
        if (g->fw.fl[i]) {
            g->fw.x[i] += g->fw.vx[i] * 16; g->fw.y[i] += g->fw.vy[i] * 16;
            g->fw.vy[i] += 0x80; g->fw.z[i] += g->fw.vz[i] * 16;
        }
        int t = g->fw.fl[i] & 7;
        if (t == 1) { if (--g->fw.life[i] < 1) { g->fw.fl[i] = 0; g->fw.active--; } }
        else if (t == 2) {
            if (--g->fw.life[i] < 1) {
                g->fw.fl[i] = 0; g->fw.active--;
                int32_t ex = g->fw.x[i], ey = g->fw.y[i];
                fw_compact(g);                         /* tel quel : tassé en pleine boucle */
                fw_explode(g, ex, ey, 0x78, 0x2000);
                exploded = 1;
            } else {
                int32_t x = g->fw.x[i], y = g->fw.y[i], z = g->fw.z[i];
                if (fw_rnd(g, 2) == 0 && fw_add(g, x, y + ((int32_t)fw_rnd(g, 6) << 16), z, 1000, 0x21)) g->fw.life[g->fw.n - 1] = 10;
                if (fw_add(g, x, y + ((int32_t)fw_rnd(g, 6) << 16), z, 1000, 0x21)) g->fw.life[g->fw.n - 1] = 10;
            }
        } else if (t == 3) {
            if (--g->fw.life[i] < 1) { g->fw.fl[i] = 0; g->fw.active--; fw_burst(g, g->fw.x[i], g->fw.y[i], 2000, 8); }
            else {
                int32_t x = g->fw.x[i], y = g->fw.y[i], z = g->fw.z[i];
                for (int k = 0; k < 6; k++)
                    if (fw_add(g, x, y + ((int32_t)fw_rnd(g, 6) << 16), z, 1000, 0x31)) g->fw.life[g->fw.n - 1] = (int32_t)fw_rnd(g, 8) + 10;
            }
        }
    }
    return exploded;
}

/* 0x6D9D8 : perspective (0x400 − z >> 15) autour de (320, 200) dans l'écran 640 × 401 de l'original, puis rapporté à la vue
   du remake (dont la taille suit la fenêtre) */
static void fw_draw(Game *g)
{
    Surface8 *fb = &g->fb;
    for (int i = 0; i < g->fw.n; i++) {
        uint16_t f = g->fw.fl[i];
        if (!f) continue;
        int s = 0x400 - (g->fw.z[i] >> 15); if (s < 1) s = 1;
        int dx = (int16_t)((s * ((int16_t)(g->fw.x[i] >> 16) - 0x140)) >> 10), dy = (int16_t)((s * ((int16_t)(g->fw.y[i] >> 16) - 200)) >> 10);
        int sx = (dx + 0x140) * fb->w / 640, sy = (dy + 200) * fb->h / 401, life = g->fw.life[i];
        if (!(f & 0x10) || life > 6) {
            int lv = f == 2 ? 13 : ((0x20 - life) >> 1) + 3;
            if (lv > 15) lv = 15;
            if (lv < 0) lv = 0;
            int c = ((f & 0x1E0) >> 5) * 16 + lv + 1;
            if (!(f & 8)) wplot(fb, sx, sy, c);
            else {
                if ((life & 3) != 3) wplot(fb, sx, sy, c);
                if ((life & 3) != 2) wplot(fb, sx + 2, sy, c);
                if ((life & 3) != 1) wplot(fb, sx + 2, sy + 2, c);
                if ((life & 3) != 0) wplot(fb, sx, sy + 2, c);
            }
        } else if (life & 1) wplot(fb, sx, sy, 0xF1);
    }
}

/* 0x6D508 : à chaque image tant que P+0x77 = 1 */
static void render_fireworks(Game *g)
{
    if (g->w.park.fw != 1 || g->screen != SCREEN_GAME) return;
    if (!g->fw.on) {                                  /* 0x6D4B7 */
        if (!g->fw.seed) g->fw.seed = 0x30F5;
        g->fw.n = g->fw.active = 0; memset(g->fw.fl, 0, sizeof g->fw.fl);
        fw_launch(g); g->fw.on = 1;
    }
    if (!g->paused) {
        int launched = 0;                              /* 0x6D985 */
        if (fw_rnd(g, 1000) > 0x3CA) { fw_launch(g); launched = 1; }
        if (g->fw.n - g->fw.active > 400) fw_compact(g);
        if (launched) fw_sfx(g, 0x1B, 1);
        if (fw_move(g) && !launched) fw_sfx(g, 0x20, 1);
    }
    fw_draw(g);
}

/* touche F (0x14521) : bascule P+0x77 ; allumage → P+0x78 = horloge et 0x6D4B7, extinction → −1 */
static void toggle_fireworks(Game *g)
{
    Park *p = &g->w.park;
    p->fw = !p->fw;
    if (p->fw) { p->fw_start = (int32_t)g->w.clock; g->fw.on = 0; toast(g, T("Feux d'artifice ! (5 par top, les visiteurs adorent)")); }
    else { p->fw_start = -1; g->fw.on = 0; toast(g, T("Feux d'artifice arrêtés")); }
}

static void tut_draw_world(Game *g);
static int vues_x = -1, vues_w;                     /* titre « Vues » de la barre des menus (amélioration) */
static void enh_frame(Game *g);
/* Amélioration « Vues » : une statistique par case, de 0 (mauvais) à 100 (bon), −1 = rien à montrer.
   Dessinée dans l'image du jeu (palette d'origine, trame d'un point sur deux) : aucune commande de dessin en plus. */
enum { HV_NONE, HV_HAPPY, HV_FOOD, HV_DRINK, HV_CROWD, HV_DIRT, HV_QUEUE, HV_WEAR, HV__N };
static const char *const HV_NAME[HV__N] = { "Aucune", "Bonheur des visiteurs", "Faim", "Soif", "Affluence",
                                            "Saleté des allées", "Attente aux files", "Usure des attractions" };
static int8_t heat_val[MAP_H][MAP_W];
static uint8_t heat_pal[5];
static void heat_compute(Game *g)
{
    World *w = &g->w;
    static int16_t sum[MAP_H][MAP_W], cnt[MAP_H][MAP_W];
    memset(heat_val, -1, sizeof heat_val);
    static const uint8_t RGB[5][3] = { { 220, 30, 20 }, { 240, 130, 20 }, { 250, 220, 40 }, { 150, 210, 40 }, { 30, 180, 40 } };
    for (int k = 0; k < 5; k++) heat_pal[k] = (uint8_t)pal_nearest(&g->pal, RGB[k][0], RGB[k][1], RGB[k][2]);
    int m = g->heat_mode;
    if (m == HV_HAPPY || m == HV_FOOD || m == HV_DRINK || m == HV_CROWD) {
        memset(sum, 0, sizeof sum); memset(cnt, 0, sizeof cnt);
        int lo = w->park.happy_lo, hi = w->park.happy_hi > lo ? w->park.happy_hi : lo + 1;
        for (int i = 1; i < MAX_OBJ; i++) {
            const Obj *o = &w->o[i];
            if (o->cls != CL_PEEP || !o->in_park || o->tile < 0) continue;
            int x = obj_tx(o), y = obj_ty(o);
            if (!in_map(x, y) || cnt[y][x] > 200) continue;
            int v = m == HV_HAPPY ? (o->happy - lo) * 100 / (hi - lo)
                  : m == HV_FOOD ? (o->food + 1) * 10 : m == HV_DRINK ? (o->drink + 1) * 10 : 0;   /* < 1 : a faim ; 4..8 : rassasié */
            sum[y][x] += (int16_t)(v < 0 ? 0 : v > 100 ? 100 : v); cnt[y][x]++;
        }
        for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) if (cnt[y][x])
            heat_val[y][x] = (int8_t)(m == HV_CROWD ? (cnt[y][x] >= 6 ? 0 : 100 - cnt[y][x] * 18) : sum[y][x] / cnt[y][x]);
        return;
    }
    for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) {
        const Tile *t = &w->map[y][x];
        int pr = g->rules.props[t->type], v = -1;
        if (m == HV_DIRT) { if (pr & TP_PATH) { static const int8_t B[8] = { 0, 1, 1, 2, 1, 2, 2, 3 }; v = 100 - B[t->flags & 7] * 33; } }
        else if (m == HV_QUEUE) {
            if (pr & TP_QUEUE) { int n = count_on_tile(&g->sim, x, y, CL_PEEP, -1); v = n >= 3 ? 0 : 100 - n * 34; }
        } else if (m == HV_WEAR) {
            int b = t->bld;
            if (b > 0 && w->o[b].cls == CL_DOOR) b = w->o[b].link;
            if (b > 0 && w->o[b].cls == CL_RIDE && w->r_rel[w->o[b].model] > 0) {
                v = 100 - w->o[b].wear * 100 / w->r_rel[w->o[b].model]; v = v < 0 ? 0 : v;
            }
        }
        heat_val[y][x] = (int8_t)v;
    }
}
static void heat_tile_fb(Game *g, int tx, int ty, int sx, int sy)  /* parallélogramme de la case, un point sur deux */
{
    int v = heat_val[ty][tx];
    if (v < 0) return;
    uint8_t c = heat_pal[v >= 90 ? 4 : v >= 65 ? 3 : v >= 40 ? 2 : v >= 20 ? 1 : 0];
    for (int j = 0; j < 16; j++) for (int i = 0; i < 24; i++)      /* trame : 3 points sur 4, le sol reste lisible */
        if (((sx + j / 2 + i) & 1) == 0 || ((sy + j) & 1) == 0) surf_pset(&g->fb, sx + j / 2 + i, sy + j, c);
}

/* Amélioration « attente aux files » : petit panneau au-dessus du guichet, à la manière des panneaux du jeu
   (cadre noir, police de la vue 0xBA2FC), horloge et attente estimée = tours × (durée + chargement), en minutes:secondes à la vitesse normale */
static void queue_clock_fb(Game *g)
{
    World *w = &g->w; Surface8 *fb = &g->fb;
    uint8_t paper = (uint8_t)pal_nearest(&g->pal, 236, 220, 168), shade = (uint8_t)pal_nearest(&g->pal, 150, 120, 70);
    static const char *CLK[7] = { "..###..", ".#ooo#.", "#oo#oo#", "#oo##o#", "#ooooo#", ".#ooo#.", "..###.." };
    for (int i = 1; i < MAX_OBJ; i++) {
        const Obj *r = &w->o[i];
        if (r->cls != CL_RIDE || r->door <= 0 || r->open != 1 || r->waiting <= 0) continue;
        const Obj *d = &w->o[r->door];
        int seats = w->r_seats[r->model] > 0 ? w->r_seats[r->model] : 1;
        long ticks = (long)((r->waiting + seats - 1) / seats) * (w->r_dur[r->model] + 40), sec = ticks / 30;   /* 30 tops par seconde en vitesse normale */
        char lb[16];
        if (sec > 5999) sec = 5999;
        if (sec < 0) sec = 0;
        snprintf(lb, sizeof lb, "%ld:%02ld", sec / 60, sec % 60);
        int ox, oy; tile_origin(g, d->x >> 8, d->y >> 8, &ox, &oy);
        int bw = 7 + 3 + (int)strlen(lb) * 4 + 3, bh = 11, bx = ox + 19 - bw / 2, by = oy - 19;
        if (bx + bw < 0 || bx > fb->w || by + bh < 0 || by > fb->h) continue;
        for (int yy = 0; yy <= bh; yy++) for (int xx = 0; xx <= bw; xx++) {
            int edge = yy == 0 || xx == 0 || yy == bh - 1 || xx == bw - 1;
            if (yy == bh || xx == bw) { if (yy && xx) surf_pset(fb, bx + xx, by + yy, shade); continue; }   /* ombre */
            surf_pset(fb, bx + xx, by + yy, edge ? g->c_black : paper);
        }
        for (int yy = 0; yy < 7; yy++) for (int xx = 0; xx < 7; xx++) {
            char c = CLK[yy][xx];
            if (c != '.') surf_pset(fb, bx + 2 + xx, by + 2 + yy, c == '#' ? g->c_black : g->c_white);
        }
        world_tiny(g, bx + 11, by + 3, lb, g->c_black);
    }
}

/* menu déroulant « Vues » et légende (dessinés au-dessus des fenêtres) */
static void enh_views(Game *g)
{
    Ui *u = &g->ui;
    if (vues_x < 0 || g->legacy || g->screen != SCREEN_GAME) { g->heat_menu = 0; return; }
    if (g->heat_mode) {                                   /* légende : nom et rampe rouge → vert */
        static const uint32_t RC[5] = { 0xFFDC1E14u, 0xFFF08214u, 0xFFFADC28u, 0xFF96D228u, 0xFF1EB428u };
        char lb[80]; snprintf(lb, sizeof lb, "%s", T(HV_NAME[g->heat_mode]));
        int tw = ui_text_width(u, lb, 13, FONT_BOLD), W = tw + 5 * 16 + 120, X = UI_W / 2 - W / 2, Y = TOP_H + 8;
        ui_frame(u, X, Y, W, 26, 0, ui_tc(TC_FACE));
        ui_text(u, X + 10, Y + 6, 13, FONT_BOLD, COL_TEXT, ALIGN_LEFT, "%s", lb);
        int rx = X + tw + 20;
        ui_text(u, rx, Y + 7, 11, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s", T("mauvais")); rx += 46;
        for (int k = 0; k < 5; k++) ui_rect(u, rx + k * 16, Y + 7, 14, 12, 0, RC[k]);
        ui_text(u, rx + 5 * 16 + 4, Y + 7, 11, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s", T("bon"));
        ui_block(u, X, Y, W, 26);
    }
    if (!g->heat_menu) return;
    ui_layer(u);
    const int IH = 22, W = 250, X = vues_x, Y = 21, H = HV__N * IH + 8;
    ui_rect(u, X + 3, Y + 3, W, H, 0, 0x60000000u);
    ui_rect(u, X, Y, W, H, 0, PL_BLACK);
    ui_rect(u, X + 1, Y + 1, W - 2, H - 2, 0, ui_tc(TC_FACE));
    int picked = -1;
    for (int k = 0; k < HV__N; k++) {
        int iy = Y + 4 + k * IH, hov = ui_hover(u, X + 1, iy, W - 2, IH);
        if (hov) ui_rect(u, X + 1, iy, W - 2, IH, 0, ui_tc(TC_HILITE));
        uint32_t ink = hov ? 0xFFFFFFFFu : COL_TEXT;
        if (g->heat_mode == k) ui_rect(u, X + 9, iy + 8, 6, 6, 0, ink);          /* coche */
        ui_text(u, X + 24, iy + 3, 14, k == HV_NONE ? FONT_REGULAR : FONT_BOLD, ink, ALIGN_LEFT, "%s", T(HV_NAME[k]));
        if (hov && u->pressed) { picked = k; u->pressed = 0; }
    }
    ui_block(u, X, Y, W, H);
    if (picked >= 0) { g->heat_mode = picked; g->heat_menu = 0; u->clicks++; }
    else if (u->pressed && !ui_hover(u, X, Y, W, H) && !ui_hover(u, vues_x, 0, vues_w, 21)) g->heat_menu = 0;
}

static void render_world(Game *g)
{
    Surface8 *fb = &g->fb;
    World *w = &g->w;
    if (g->music_state != 0) g->music_state = -1;          /* 0x1B837 */
    int mood_done = 0;                                     /* 0xD6630, remis à 0 à chaque image (0x1B86C) */
    surf_fill(fb, g->c_black);
    int heat = game_enh(g, E_HEAT) && g->heat_mode && g->screen == SCREEN_GAME;
    if (heat) heat_compute(g);
    int ty0 = w->camy / 16 - 2, ty1 = (w->camy + WORLD_H) / 16 + 8;
    if (ty0 < 0) ty0 = 0;
    if (ty1 > MAP_H) ty1 = MAP_H;
    /* 0x1B837 : chaque rangée se dessine de droite à gauche (x décroissant), sol puis objets */
    for (int ty = ty0; ty < ty1; ty++)
        for (int tx = MAP_W - 1; tx >= 0; tx--) {
            int sx, sy; tile_origin(g, tx, ty, &sx, &sy);
            if (sx < -40 || sx > WORLD_W + 8) continue;
            const Tile *t = &w->map[ty][tx];
            int id = ground_sprite(g, t->type);
            spr_draw(fb, &g->blk, id, sx, sy + 16 - g->blk.e[id].h);
            if (heat) heat_tile_fb(g, tx, ty, sx, sy);
            if (t->flags & TF_ONEWAY)             /* 0x1BB7A : bit 5 → flèche, anim 0x4AE/2 + sens, à (+16, +8) */
                draw_anim_tile(g, anim_first(&g->anim, 0x4AE / 2 + (t->flags >> 6)), tx, ty);
            if (t->flags & TF_DIRT) {             /* 0x1BB8A : déchet n° k (bits 0-2) = anim 0x252/2 + k, posé à un endroit
                                                    propre à la case : x + (case + type + 16k) % 24, y + (case + 16k) % 16 */
                int idx = ty * MAP_W + tx;
                for (int k = 0; k < 3; k++)
                    if (t->flags & (1 << k))
                        anim_draw(fb, &g->spr, &g->anim, anim_first(&g->anim, 0x252 / 2 + k),
                                  sx + (idx + t->type + k * 16) % 24, sy + (idx + k * 16) % 16);
            }
        }

    /* aperçu de construction */
    if (g->hover_tx >= 0 && g->screen == SCREEN_GAME) {
        Sim *s = &g->sim;
        if (g->tool == TOOL_ITEM && g->tool_def >= 0) {
            const ItemDef *d = &g->defs[g->tool_def];
            if (d->kind == ITEM_RIDE) {
                int ax, ay; ride_anchor(g, d->model, g->hover_tx, g->hover_ty, &ax, &ay);
                const RideModel *m = &g->rules.ride[d->model];
                int ok = ride_fits(s, d->model, ax, ay) && w->park.money - w->park.committed >= def_cost(g, d);
                int trk = m->mode == 4 || m->mode == 6 || m->mode == 28;
                /* l'attraction elle-même est dessinée sous le curseur (fin du rendu) ; cases en rouge si la pose est impossible */
                (void)ok; (void)trk;                     /* butte et image : fin du rendu */
                if (m->mode == 4 || m->mode == 6 || m->mode == 28) {   /* station à circuit : entrée et sortie font partie de la station */
                    int o = (w->track_orient + 2) & 3, se = g->rules.st_exit[o];
                    outline(g, ax + DX[o], ay + DY[o], (g->frame_count & 8) ? g->c_green : g->c_white);
                    outline(g, ax + (se == -1 ? -1 : se == 1 ? 1 : 0), ay + (se == 64 ? 1 : se == -64 ? -1 : 0), g->c_yellow);
                }
            } else if (d->kind == ITEM_SHOP) {
                const ShopModel *m = &g->rules.shop[d->model];
                (void)m;                                 /* butte et image : fin du rendu */
            } else outline(g, g->hover_tx, g->hover_ty, g->c_white);
        } else if (g->tool == TOOL_DOOR && w->placing) {
            /* 0x193FD / 0x19A9E : l'entrée puis la sortie suivent le curseur, le clic les fige */
            int x, y, d;
            door_hover(s, w->placing, g->hover_tx, g->hover_ty);
            if (door_candidate(s, w->placing, g->hover_tx, g->hover_ty, &x, &y, &d)) outline(g, x, y, w->place_step == 1 ? g->c_green : g->c_yellow);
        } else if (g->tool == TOOL_BULLDOZE) outline(g, g->hover_tx, g->hover_ty, g->c_red);
        else if (g->tool == TOOL_TRACK) outline(g, g->hover_tx, g->hover_ty, g->c_yellow);
    }
    int track_mode(Game *g, int r);
    {   /* station à circuit choisie (ou en cours de voie) : case devant l'entrée (vert, à relier par une file) et sortie (jaune) */
        int r = g->selected;
        if (g->tool == TOOL_TRACK && g->track_ride > 0) r = g->track_ride;
        if (r > 0 && r < MAX_OBJ && w->o[r].cls == CL_RIDE && track_mode(g, r) && w->o[r].door > 0) {
            const Obj *dr = &w->o[w->o[r].door];
            outline(g, dr->ax + DX[dr->dir & 3], dr->ay + DY[dr->dir & 3], (g->frame_count & 8) ? g->c_green : g->c_white);
            if (w->o[r].exitdoor) outline(g, w->o[r].bx, w->o[r].by, g->c_yellow);
        }
    }
    if (g->pince > 0 && w->o[g->pince].cls == CL_STAFF) {      /* pince : l'employé suit la souris, à la taille du monde */
        if (!g->legacy && g->hover_tx >= 0) outline(g, g->hover_tx, g->hover_ty, pince_ok(g, g->hover_tx, g->hover_ty) ? g->c_green : g->c_red);
        const Obj *o = &w->o[g->pince];
        int mx = g->legacy ? PINCE_WX : g->ui.mx / world_zoom, my = g->legacy ? PINCE_WY : g->ui.my / world_zoom;
        if (o->frame > 0 && o->frame < g->anim.nfra) anim_draw(&g->fb, &g->spr, &g->anim, o->frame, mx, my + g->anim.fra[o->frame].h);
    }
    if (cur_sel(g) > 0 && w->o[cur_sel(g)].cls == CL_STAFF
        && (w->o[cur_sel(g)].state == S_CLN_SHOW || w->o[cur_sel(g)].state == S_CLN_EDIT)) {
        /* 0x64940 : la tournée du nettoyeur désigné, case par case ; le point visé clignote ; en tracé, la case
           sous le curseur est marquée (rouge si on ne peut pas y poser de point) */
        const Obj *o = &w->o[cur_sel(g)];
        static int16_t rt[512];
        int n = staff_route_path(&g->sim, cur_sel(g), rt, 512);
        for (int k = 0; k < n; k++) outline(g, rt[k] % 64, rt[k] / 64, g->c_white);
        for (int k = 0; k < 8 && o->route[k] != -1; k++)
            outline(g, o->route[k] % 64, o->route[k] / 64, k == o->rt_j && (g->frame_count & 8) ? g->c_white : g->c_yellow);
        if (o->state == S_CLN_EDIT && g->hover_tx >= 0)
            outline(g, g->hover_tx, g->hover_ty, (props_at(&g->sim, g->hover_tx, g->hover_ty) & 0x1A) ? g->c_green : g->c_red);
    }
    if (g->selected > 0) {
        const Obj *o = &w->o[g->selected];
        if (o->cls == CL_RIDE) {
            const RideModel *m = &g->rules.ride[o->model];
            for (int k = 0; k < m->ntiles; k++) outline(g, o->ax + m->tdx[k], o->ay + m->tdy[k], g->c_white);
        } else if (o->cls == CL_SHOP) {
            const ShopModel *m = &g->rules.shop[o->model];
            for (int k = 0; k < m->ntiles; k++) outline(g, o->ax + m->tdx[k], o->ay + m->tdy[k], g->c_white);
        }
    }

    static int16_t rowobj[MAX_OBJ];
    if (g->tiny) { anim_tiny_dx = 3; anim_tiny_dy = 4; }      /* Maj + T : 0xD6640 = 3, 0xD6642 = 4, 0xD667C = 8 */
    for (int ty = ty0; ty < ty1; ty++) {
        for (int tx = MAP_W - 1; tx >= 0; tx--) {
            const Tile *t = &w->map[ty][tx];
            int sx, sy; tile_origin(g, tx, ty, &sx, &sy);
            if (sx < -60 || sx > WORLD_W + 30) continue;
            if (t->decor) spr_draw(fb, &g->blk, t->decor, sx, sy + 16 - g->blk.e[t->decor].h);
            if (t->dmodel) draw_anim_tile(g, anim_first(&g->anim, g->rules.decor[t->dmodel - 1].anim), tx, ty);
        }
        /* objets de la rangée : règle de 0x1C22A / 0x1C90B (origine de la case + sous-position),
           case par case de droite à gauche comme le sol */
        int nro = 0;
        /* 0x1B837 : chaque case de la rangée, de droite à gauche, dessine la chaîne de ses objets (0x1C22A) ; les pièces
           de voie sont des objets de la case comme les autres (posées avant les voitures, donc dessinées avant elles) */
        for (int i = 1; i < MAX_OBJ; i++) if (w->o[i].cls != CL_FREE && (w->o[i].y >> 8) == ty) rowobj[nro++] = (int16_t)i;
        for (int a = 1; a < nro; a++) {          /* tri stable par x de case décroissant */
            int16_t v = rowobj[a]; int b = a - 1, kx = w->o[v].x >> 8;
            while (b >= 0 && (w->o[rowobj[b]].x >> 8) < kx) { rowobj[b + 1] = rowobj[b]; b--; }
            rowobj[b + 1] = v;
        }
        for (int ri = 0; ri < nro; ri++) {
            int i = rowobj[ri];
            const Obj *o = &w->o[i];
            int px, py; obj_screen(g, o, &px, &py);
            switch (o->cls) {
            case CL_GATE: {
                /* 0x1F8F8 : +0x0A du portail = n° d'animation. État 6 (barrières) : origine + (12 + 4, 8),
                   parc fermé : 319 si +0x0A = 319, sinon 544 ; ouvert : 317 si +0x0A = 319, sinon 318.
                   Autres états : MSTA[+0x0A] à (12 + 7, 15). */
                int ox, oy; tile_origin(g, o->x >> 8, o->y >> 8, &ox, &oy);
                int a = o->frame;
                if (o->state == 6) {
                    a = w->park.open ? (o->frame == 319 ? 317 : 318) : (o->frame == 319 ? 319 : 544);
                    ox += 16; oy += 8;
                } else { ox += 19; oy += 15; }
                if (a > 0) anim_draw(fb, &g->spr, &g->anim, anim_first(&g->anim, a), ox, oy);
                if (o->state == 6 && o->frame == 319 && g->screen == SCREEN_GAME) gate_marquee(g, ox + 14, oy - 50);
                break;
            }
            case CL_RIDE: {
                /* 0x1D87A : la première attraction en marche dessinée (ou la sélectionnée) qui a un morceau */
                if (o->phase != 0 && g->rules.ride[o->model].music && !g->w.neg.kind &&   /* négociation : écran à part, sans la vue */
                    (g->music_state != 1 || g->selected == i)) { g->music_ride = i; g->music_state = 1; }
                /* secousses quand l'usure atteint la fiabilité (0x1D87A : y += (horloge & 3) − 1) */
                int shake = o->wear >= w->r_rel[o->model] ? (w->clock & 3) - 1 : 0;
                /* 0x1D87A : origine de la case + (24 × sous-x / 256 + sous-y / 32, sous-y / 16), comme les autres objets
                   (obj_screen) ; relu le 20/11 */
                if (o->state == 0x24) {               /* 0x1D87A : château qui s'envole (0x66976) : 1er élément agrandi de
                                                         (taille + 10 × +0xB1) / taille (repère VGA, 5 ici), y − hauteur +0x5F / 4 */
                    if (o->frame > 0 && o->frame < g->anim.nfra) {
                        int fw = g->anim.fra[o->frame].w, fh = g->anim.fra[o->frame].h, gr = 5 * (o->fly_s1 & 255);
                        if (fw && fh) anim_draw_scaled1(fb, &g->spr, &g->anim, o->frame, px, py - ((uint16_t)o->fly_z >> 2), fw + gr, fh + gr);
                    }
                    break;
                }
                draw_ride_frame(g, o, o->frame, px, py + shake);
                if (o->wear >= w->r_rel[o->model]) {   /* 0x1D87A : fumée R+0x8E (animation 0x2CE / 2 posée à la construction),
                                                          image suivante sauf une fois sur (2 × fiabilité − usure) */
                    Obj *wo = &w->o[i];
                    if (wo->lp_anim <= 0) wo->lp_anim = (int16_t)anim_first(&g->anim, 0x2CE / 2);
                    int n = 2 * w->r_rel[o->model] - o->wear;
                    if (n < 2 || w->clock % (uint32_t)n != 0) wo->lp_anim = (int16_t)anim_next(&g->anim, wo->lp_anim);
                    if (wo->lp_anim > 0) anim_draw(fb, &g->spr, &g->anim, wo->lp_anim, px, py + shake);
                }
                if (g->rules.ride[o->model].mode == 30) {   /* 0x1D87A : spectacle, décor R+0x87 puis numéro R+0x89 */
                    if (o->stage_frame > 0) anim_draw(fb, &g->spr, &g->anim, o->stage_frame, px, py + shake);
                    if (o->phase && o->phase != 4 && o->show_frame > 0) anim_draw(fb, &g->spr, &g->anim, o->show_frame, px, py + shake);
                }
                break;
            }
            case CL_BARRIER:                      /* 0x1F8F8 état 2 : à la sous-position, comme les autres objets */
                anim_draw(fb, &g->spr, &g->anim, o->frame, px, py);
                break;
            case CL_SHOP: case CL_TOILET: case CL_DOOR:
                if (o->cls != CL_SHOP) {          /* 0x1C5E9 / 0x1C22A : origine de la case + (12 + 7, 15) */
                    int ox, oy; tile_origin(g, o->x >> 8, o->y >> 8, &ox, &oy);
                    px = ox + 19; py = oy + 15;
                }
                anim_draw(fb, &g->spr, &g->anim, o->frame, px, py);
                if (o->cls == CL_DOOR) door_sign(g, o, px, py);
                if (o->cls == CL_SHOP) {
                    const ShopModel *sm = &g->rules.shop[o->model];
                    /* 0x35xxx : à la pose, +0x5F = 1re image de l'animation de service (+0x28) : le vendeur est
                       toujours dessiné (0x1ECD6), et s'anime pendant un service */
                    int sf = o->serv_frame ? o->serv_frame : sm->serv ? anim_first(&g->anim, sm->serv) : 0;
                    if (sf) anim_draw(fb, &g->spr, &g->anim, sf, px, py);
                    /* 0x1ECD6 : marchandise du modèle (+0x67 ≠ −1) épuisée → panneau (animation 0x49C / 2) */
                    if (sm->stock >= 0 && sm->stock < NSTOCK && w->park.stock[sm->stock].qty == 0)
                        anim_draw(fb, &g->spr, &g->anim, anim_first(&g->anim, 0x49C / 2), px, py);
                }
                break;
            case CL_PEEP: case CL_STAFF: case CL_INTRUDER: case CL_FX:
                if (o->tile < 0) break;
                if (o->cls == CL_STAFF && o->state == S_HELD) break;   /* tenu par la pince : il n'est plus à sa place */
                if (o->cls == CL_STAFF && (o->state == S_CLN_TOILET || o->state == 0x20)) break;   /* 0x1E9A7 : états absents de sa table
                   (0x1E9B3 : 0x20, 0x28, 0x2A…) → pas dessiné ; 0x28 = nettoyeur dans les toilettes */
                /* 0x1E9A7 : mécanicien aux états 12, 14, 16 (arrivée, réparation, fin), +0x20 nul ou multiple de 5
                   → HAMMER (0x80FE0(0, 0x16), pas s'il joue déjà) */
                if (o->cls == CL_STAFF && (o->state == S_MEC_ARRIVE || o->state == S_MEC_REPAIR || o->state == S_MEC_DONE)
                    && o->since % 5 == 0 && g->music && !g->paused) snd_fb(g, 0x16, 1, px, py);
                if (o->cls == CL_PEEP && o->state == P_GAME) break;   /* 0x1C9EE : l'état 0x16 (il joue au stand) n'est pas dans la
                   table du dessin des visiteurs → pas dessiné, comme en attraction (0x0E) ou dans le bus (0x1C) */
                if (o->cls == CL_PEEP && o->state == P_TOILET) {   /* 0x1CE36 : état 78, +0x14 = 1 → FLUSH (pas s'il joue déjà) */
                    if (o->timer == 1 && g->music && !g->paused) snd_fb(g, SFX_FLUSH, 1, px, py);
                    break;
                }
                if (o->cls == CL_PEEP && (o->state == P_FLY || o->state == P_FLY2 || o->state == P_FLY3)) py -= o->state == P_FLY ? o->fly_z / 2 : o->fly_z / 4;   /* 0x1D4C6 : z/2 ; 0x1D5C5 : z/4, puis agrandi (plus bas) */
                if (o->cls == CL_PEEP && o->umbrella && (w->weather & 7))   /* 0x1D037 : parapluie (animation 0x46C / 2) avant le visiteur */
                    anim_draw(fb, &g->spr, &g->anim, anim_first(&g->anim, 0x46C / 2), px, py);
                if (o->cls == CL_PEEP && (o->state == P_FLY2 || o->state == P_FLY3) && o->fly_s1 > 0
                    && o->frame > 0 && o->frame < g->anim.nfra) {   /* 0x1D5C5 → 0x67182 : agrandi de 10 × +0xB1 points */
                    const AnimFrame *fr = &g->anim.fra[o->frame];
                    anim_draw_scaled(fb, &g->spr, &g->anim, o->frame, px, py, fr->w + 10 * o->fly_s1, fr->h + 10 * o->fly_s1);
                } else {
                    int df = o->frame;
                    /* Correction (thème OpenTP seulement) : la recherche « personnel » fait monter la vitesse
                       +0x13 des employés jusqu'à 0x80 (0x53F13, sans plafond) ; 0x62FEA et les autres marches remettent
                       la marche à sa 1re image à chaque case, donc à 4 tops ou moins par case les jambes ne bougent
                       plus (glissade). On dessine alors le cycle de marche selon l'horloge (une image tous les 4 tops) ;
                       la simulation n'est pas touchée, le mode Legacy reste celui de 1994. */
                    if (!g->legacy && o->cls == CL_STAFF && o->speed > 16 && o->type >= 0 && o->type < MAX_STAFF_TYPES
                        && g->rules.staff[o->type].walk > 0 && o->anim == g->rules.staff[o->type].walk + (o->dir & 3)) {
                        int f0 = anim_first(&g->anim, o->anim), n = 1;
                        for (int f = anim_next(&g->anim, f0); f > 0 && f != f0 && n < 32; f = anim_next(&g->anim, f)) n++;
                        df = f0;
                        for (int k = (int)((w->clock >> 2) + (uint32_t)i) % n; k > 0; k--) df = anim_next(&g->anim, df);
                    }
                    anim_draw(fb, &g->spr, &g->anim, df, px, py);
                }
                if (o->cls == CL_PEEP && o->owned) {   /* 0x1D087 : objets possédés (+0x52), un par bit, animation 0xB53A2[bit]
                                                          avancée de (+0x8C % 4) images ; +0x8C monte tous les 8 tops */
                    int ph = (o->carry_anim + (int)(w->clock >> 3)) & 3;
                    for (int k = 0; k < 16; k++) {
                        if (!(o->owned & (1u << k)) || !g->rules.own_anim[k]) continue;
                        int f = anim_first(&g->anim, g->rules.own_anim[k]);
                        for (int j = ph; j > 0 && f > 0; j--) { int nf = anim_next(&g->anim, f); if (nf <= 0) break; f = nf; }
                        if (f > 0) anim_draw(fb, &g->spr, &g->anim, f, px, py);
                    }
                }
                if (o->cls == CL_PEEP && o->state == P_BACK && o->cash && g->music && !g->paused)
                    snd_fb(g, SFX_CASH, 1, px, py);   /* 0x1CE56 : état 24 et +5 & 1 → CASH (pas s'il joue déjà) */
                /* 0x1CE75 : état 26 (pause, bulle), visiteur choisi (0xD6678), un seul par image (0xD6630, remis à 0 par
                   0x1B837) → son d'humeur 0x80FE0 : bonheur < 0 → 0xB4C9A[type] (11 GRPBOO1), < seuil « content » (K+0)
                   → 0xB4CAA (10 GRPBOO), sinon 0xB4CBA (2 GIGGLE / 5 LAUGH selon le type) */
                if (o->cls == CL_PEEP && o->state == P_PAUSE && i == cur_sel(g) && g->music && !g->paused && !mood_done) {
                    int t = o->type & 7;
                    uint32_t a = o->happy < 0 ? 0xB4C9A : o->happy < w->park.happy_hi ? 0xB4CAA : 0xB4CBA;
                    snd_fb(g, (int16_t)(g->rules.tab[a - 0xB0000 + 2 * t] | g->rules.tab[a - 0xB0000 + 2 * t + 1] << 8), 1, px, py);
                    mood_done = 1;
                }
                /* 0x1CF1B : états 8 et 26, premier pas (+0x14 = 1) sur une case sale (déchets ≥ 4 : +3 & 4) → 0x26 (HURRAY) */
                if (o->cls == CL_PEEP && (o->state == P_WALK || o->state == P_PAUSE) && o->steps == 1 && g->music && !g->paused
                    && in_map(o->x >> 8, o->y >> 8) && (w->map[o->y >> 8][o->x >> 8].flags & 4))
                    snd_fb(g, 0x26, 1, px, py);
                if (o->cls == CL_PEEP && o->bubble_timer > 0) anim_draw(fb, &g->spr, &g->anim, o->bubble_frame, px, py);
                /* 0x1D1BA..0x1D270 : avec l'outil 8 (désigner), souris SUR le visiteur (x ± largeur / 2 de l'image, y entre
                   y − hauteur et y) et délai +0x8B écoulé → +5 |= 0x40 (bulle et pause au prochain choix). Le remake prenait
                   « visiteur dans la vue » : des bulles partout. */
                if (o->cls == CL_PEEP && o->pause_cd <= 0 && g->tool == TOOL_NONE && (g->lg_tool == 8 || (!g->legacy && g->lg_tool == 0)) && !g->pince
                    && o->frame >= 0 && o->frame < g->anim.nfra) {
                    int mx, my; mouse_world(g, &mx, &my);
                    const AnimFrame *fr = &g->anim.fra[o->frame];
                    int hw = fr->w / 2;
                    if (mx >= px - hw && mx < px + hw && my >= py - fr->h && my < py) w->o[i].seen = 1;
                }
                break;
            case CL_CAR: {                    /* 0x1DD27 : animation = fiche de la pièce [+5 + 2 × sens] ; calage relu (origine de la case + sous-position, comme obj_screen) */
                if (o->state == 12) break;        /* dans un looping : dessinée par la pièce (0x1FEB5) */
                if (o->state == 0x20) {           /* 0x1DD27 état 0x20 (déraillée) : image fixe MSTA[0x3C2 / 2] si l'attraction
                                                     est le modèle de nom 0xDB, sinon MSTA[0x146 / 2], sans passagers,
                                                     remontée de la hauteur de chute +0x98 */
                    int rm = o->link > 0 && w->o[o->link].cls == CL_RIDE ? w->o[o->link].model : -1;
                    int a = rm >= 0 && g->rules.ride[rm].lang == 0xDB ? 0x3C2 / 2 : 0x146 / 2;
                    draw_car_frame(g, anim_first(&g->anim, a), px, py - o->fall / 2, 0, 1);
                    break;
                }
                int t = track_at(&g->sim, o->x >> 8, o->y >> 8);
                if (!t) break;
                const Obj *pc = &w->o[t];
                /* 0x1DD27 : y − sous-x × fiche[+0x12] / 256 − sous-y × fiche[+0x13] / 256 + fiche[+0x14] − hauteur × 24
                   (coordonnées SVGA ; divisées par 2 ici) */
                const uint8_t *rec = g->rules.trk_rec[pc->type & 3][pc->shape2 >= 0 && pc->shape2 < 24 ? pc->shape2 : 0];
                int a = rec[5 + 2 * (o->dir & 3)] | rec[6 + 2 * (o->dir & 3)] << 8;
                int dy = -((o->x & 255) * (int8_t)rec[0x12] >> 8) - ((o->y & 255) * (int8_t)rec[0x13] >> 8) + (int8_t)rec[0x14];
                dy = pc->type == 3 ? dy / 2 - 12 : dy / 2 - pc->height * 12;   /* monorail : −0x18 au lieu de la hauteur */
                if (o->link > 0 && w->o[o->link].wear > w->r_rel[w->o[o->link].model]) dy -= (rand() & 3) >> 1;   /* 0x1DD27 : tremblement 0..3 px SVGA si usure > fiabilité */
                if (a > 0 && a < g->anim.nstart) draw_car_frame(g, anim_first(&g->anim, a), px, py + dy, o->head, pc->type == 3 && o->state != 0x22);
                /* 0x1DD27 : bruit de la pièce (+0x15 + sens) tant que la voiture roule, une fois à la fois */
                {   /* 0x1DD27 : une fois par pièce (+0x20 de la voiture) : on retient la case où le son a été joué,
                       sinon le bruit, relancé à chaque image dès qu'il se termine, tourne en boucle */
                    static int16_t snd_tile[MAX_OBJ];
                    int id = rec[0x15 + (o->dir & 3)];
                    if (o->state == 10 && id && snd_tile[i] != o->tile && g->music && !g->paused && px > -32 && px < g->fb.w + 32 && py > -32 && py < g->fb.h + 32) {
                        snd_fb(g, id, 1, px, py); snd_tile[i] = (int16_t)o->tile;
                    }
                }
                break;
            }
            case CL_TRACK:                    /* 0x1F205 */
                draw_track(g, o);
                break;
            case CL_BUS:
                if (o->state != BUS_ABSENT) draw_bus(g, o);
                break;
            case CL_SIGN: {
                /* 0x1F8F8 état 8 : poteau MSTA[0x158/2] à (+15, +31) de la case, puis pour chaque cible
                   l'élément (case * 4 + sens) de MSTA[0x15A/2] (0x20BEB) */
                /* origine de la case + (15, 31) d'après le code ; vérifié sur les 7 panneaux de SAVE/DEMO.GY
                   (le poteau tombe sur sa case sans le décalage (+8, +48) des autres objets) */
                int bx = px + 19, by = py + 15;
                anim_draw(fb, &g->spr, &g->anim, anim_first(&g->anim, 0x158 / 2), bx, by);
                int f = anim_first(&g->anim, 0x15A / 2);
                for (int k = 0; k < 3; k++) {
                    if (!o->sign_tgt[k] || f <= 0 || f >= g->anim.nfra) continue;
                    int e = g->anim.fra[f].elem;
                    for (int n = k * 4 + o->sign_dir[k]; n > 0 && e > 0 && e < g->anim.nele; n--) e = g->anim.ele[e].next;
                    if (e > 0 && e < g->anim.nele) {
                        const AnimElem *el = &g->anim.ele[e];
                        spr_draw_ex(fb, &g->spr, el->tab_off / 6, bx + el->x, by + el->y, el->flags & 1);
                    }
                }
                break;
            }
            }
        }
    }
    {   /* attraction / boutique à poser : son image suit le curseur, au-dessus du parc */
        if (g->hover_tx >= 0 && g->screen == SCREEN_GAME && g->tool == TOOL_ITEM && g->tool_def >= 0) {
            const ItemDef *d = &g->defs[g->tool_def];
            Obj o; memset(&o, 0, sizeof o);
            /* sol de l'emprise (la petite butte posée à la construction), rangée par rangée, x décroissant */
            if (d->kind == ITEM_RIDE) {
                const RideModel *m = &g->rules.ride[d->model];
                int ax, ay; ride_anchor(g, d->model, g->hover_tx, g->hover_ty, &ax, &ay);
                int trk = m->mode == 4 || m->mode == 6 || m->mode == 28;
                {
                    int ok = ride_fits(&g->sim, d->model, ax, ay) && w->park.money - w->park.committed >= def_cost(g, d);
                    for (int r = -8; r <= 8; r++) for (int c = 8; c >= -8; c--) for (int k = 0; k < m->ntiles; k++) {
                        if (m->tdy[k] != r || m->tdx[k] != c) continue;
                        int tx = ax + c, ty = ay + r, sx, sy; if (!in_map(tx, ty)) continue;
                        tile_origin(g, tx, ty, &sx, &sy); int id = ground_sprite(g, m->ttype[k]);
                        spr_draw(fb, &g->blk, id, sx, sy + 16 - g->blk.e[id].h);
                        if (!ok) outline(g, tx, ty, g->c_red);
                    }
                    int off = m->obj_off, oy = (off + 32) >= 0 ? (off + 32) / 64 : -((-(off + 32) + 63) / 64), ox = off - oy * 64;
                    if (trk) {                             /* station : sortie (case 0xAB) et entrée qui dessine la station */
                        const Rules *R = &g->rules;
                        int orr = (w->track_orient + 2) & 3, se = R->st_exit[orr], sx, sy;
                        int ex = ax + (se == -1 ? -1 : se == 1 ? 1 : 0), ey = ay + (se == 64 ? 1 : se == -64 ? -1 : 0);
                        if (in_map(ex, ey)) { tile_origin(g, ex, ey, &sx, &sy); int id = ground_sprite(g, 0xAB); spr_draw(fb, &g->blk, id, sx, sy + 16 - g->blk.e[id].h); }
                        int an = m->door_kind == 0x26A ? R->st_door[orr] : m->door_kind ? R->door_dir_anim[orr] : 0;
                        if (an) { tile_origin(g, ax, ay, &sx, &sy); anim_draw(fb, &g->spr, &g->anim, anim_first(&g->anim, an), sx + 19, sy + 15); }
                    } else {
                    o.cls = CL_RIDE; o.model = (int16_t)d->model;
                    o.x = (ax + ox) * 256 + m->subx; o.y = (ay + oy) * 256 + m->suby;
                    int px, py; obj_screen(g, &o, &px, &py);
                    draw_ride_frame(g, &o, anim_first(&g->anim, m->an_idle ? m->an_idle : m->icon), px, py);
                    }
                }
            } else if (d->kind == ITEM_SHOP) {
                const ShopModel *m = &g->rules.shop[d->model];
                int ok = shop_fits(&g->sim, d->model, g->hover_tx, g->hover_ty) && w->park.money - w->park.committed >= d->cost;
                for (int r = -8; r <= 8; r++) for (int c = 8; c >= -8; c--) for (int k = 0; k < m->ntiles; k++) {
                    if (m->tdy[k] != r || m->tdx[k] != c) continue;
                    int tx = g->hover_tx + c, ty = g->hover_ty + r, sx, sy; if (!in_map(tx, ty)) continue;
                    tile_origin(g, tx, ty, &sx, &sy); int id = ground_sprite(g, T_SHOP);
                    spr_draw(fb, &g->blk, id, sx, sy + 16 - g->blk.e[id].h);
                    if (!ok) outline(g, tx, ty, g->c_red);
                }
                o.x = g->hover_tx * 256 + 128; o.y = g->hover_ty * 256 + 128;
                int px, py; obj_screen(g, &o, &px, &py);
                anim_draw(fb, &g->spr, &g->anim, anim_first(&g->anim, m->icon), px, py);
            }
        }
    }
    anim_tiny_dx = anim_tiny_dy = 0;
    if (game_enh(g, E_QUEUETIME) && g->screen == SCREEN_GAME) queue_clock_fb(g);
    tut_draw_world(g);
    render_weather(g);
    render_fireworks(g);
}

/* ---------------------------------------------------------- interface */

static void screen_to_tile(const Game *g, int wx, int wy, int *tx, int *ty)
{
    wx += g->w.camx; wy += g->w.camy;
    int y = wy >= 0 ? wy / 16 : (wy - 15) / 16;
    int r = wy - y * 16, lx = wx - 8 * y - r / 2;
    *ty = y; *tx = lx >= 0 ? lx / 24 : (lx - 23) / 24;
}

static int happy_pct(const Game *g)
{
    const Park *p = &g->w.park;
    int n = p->n_happy + p->n_meh + p->n_unhappy;
    return n ? (p->n_happy * 100 + p->n_meh * 50) / n : 0;
}

/* Bandeau défilant lettre par lettre (comme le jeu d'origine) : la partie visible de msg dans maxw points */
static void ticker_text(Game *g, const char *msg, int maxw, int size, int font, char *vis)
{
    Ui *u = &g->ui;
    msg = T(msg);
    if (ui_text_width(u, msg, size, font) <= maxw) { snprintf(vis, 300, "%s", msg); return; }
    char loop[600]; snprintf(loop, sizeof loop, "%s   \xe2\x80\xa2   %s", msg, msg);
    int len = (int)strlen(msg) + 7;
    if (!g->paused) g->ticker += 0.12f;
    int k = (int)g->ticker % len;
    while (k > 0 && ((unsigned char)loop[k] & 0xC0) == 0x80) k--;   /* pas au milieu d'un caractère UTF-8 */
    int n = 0;
    while (loop[k + n] && n < 290) {
        int m = n + 1; while (((unsigned char)loop[k + m] & 0xC0) == 0x80) m++;
        char tmp[300]; memcpy(tmp, loop + k, (size_t)m); tmp[m] = 0;
        if (ui_text_width(u, tmp, size, font) > maxw) break;
        n = m;
    }
    memcpy(vis, loop + k, (size_t)n); vis[n] = 0;
}

static const char *lang_nice(Game *g, int group, int k);

/* ============================================================== didacticiel (0x59C85, état 0xBA0F8)
   « Déjà joué ? NON » → étape 0. Chaque étape affiche le texte LANG 25 du même numéro (0x5E2C5, sauf 26) et
   attend une action ; l'original fait clignoter ses icônes et les cases à toucher, le remake fait clignoter
   l'onglet / la vignette / le bouton équivalents et les mêmes cases du parc. Pendant tout le didacticiel,
   l'argent reste celui du départ (J+10 = J+6 à chaque image) et seuls le château mou (attraction 0x14) et le
   stand de glaces (boutique 0x21) sont disponibles ; 600 tops après la fin, tout est rendu. */
enum { TUT_RIDE = 14, TUT_SHOP = 0, TUT_SHARK = 0, TUT_MECH = 1, TUT_CLEANER = 2 };

static int tut_has(Game *g, int x, int y, int bit) { return in_map(x, y) && (g->rules.props[g->w.map[y][x].type] & bit); }

static int tut_obj_at(Game *g, int cls, int x, int y, int type)
{
    for (int i = 1; i < MAX_OBJ; i++) {
        const Obj *o = &g->w.o[i];
        if (o->cls != cls || obj_tx(o) != x || obj_ty(o) != y) continue;
        if (cls == CL_RIDE && o->model != type) continue;
        if (cls == CL_SHOP && o->model != type) continue;
        if (cls == CL_STAFF && o->type != type) continue;
        return i;
    }
    return 0;
}

static int tut_selected(Game *g, int kind, int model)
{
    return g->tool == TOOL_ITEM && g->tool_def >= 0 && g->defs[g->tool_def].kind == kind && g->defs[g->tool_def].model == model;
}

static void tut_tiles(Game *g, int x0, int y0, int x1, int y1) { g->tut_nt = 2; g->tut_tx[0] = x0; g->tut_ty[0] = y0; g->tut_tx[1] = x1; g->tut_ty[1] = y1; }

/* à chaque image de jeu, avant l'interface : surlignages, verrous et passage à l'étape suivante */
static void tut_update(Game *g)
{
    g->tut_tab = g->tut_card = -1; g->tut_gate = 0; g->tut_nt = 0;
    if (g->tut < 0) return;
    World *w = &g->w; Park *p = &w->park; Sim *s = &g->sim;
    if (g->tut == 0) {                                 /* 0x59C06 : vue sur le bas du parc */
        memcpy(g->tut_ravail, w->r_avail, sizeof g->tut_ravail); memcpy(g->tut_savail, w->s_avail, sizeof g->tut_savail);
        g->tut_money = p->money;
        w->camx = (int16_t)(34 * 24 + 51 * 8 - WORLD_W / 2); w->camy = (int16_t)(51 * 16 - WORLD_H / 2);
        g->tut = 1; g->tut_t = 0;
        return;
    }
    if (g->tut < 27) {                                 /* verrous et argent tenus à chaque image */
        for (int m = 0; m < MAX_RIDE_MODELS; m++) if (m != TUT_RIDE) w->r_avail[m] = 0;
        for (int m = 0; m < MAX_SHOP_MODELS; m++) if (m != TUT_SHOP) w->s_avail[m] = 0;
        p->money = g->tut_money;
    }
    int blink = (w->clock & 15) > 7, step = g->tut;
    switch (step) {
    case 1: if (w->clock > 400 || (g->ui.pressed && w->clock > 50)) g->tut++; break;
    case 2: case 11:                                   /* icône des chemins (mode 2) */
        g->tut_tab = CAT_PATHS; g->tut_card = game_find_def(g, ITEM_PATH, 0);
        if (tut_selected(g, ITEM_PATH, 0)) g->tut++;
        break;
    case 3: tut_tiles(g, 38, 53, 28, 53); if (tut_has(g, 28, 53, 2) && tut_has(g, 38, 53, 2)) g->tut++; break;
    case 4: g->tut_tab = CAT_RIDES; if (g->cat == CAT_RIDES || tut_selected(g, ITEM_RIDE, TUT_RIDE)) g->tut++; break;
    case 5: g->tut_tab = CAT_RIDES; g->tut_card = game_find_def(g, ITEM_RIDE, TUT_RIDE); if (tut_selected(g, ITEM_RIDE, TUT_RIDE)) g->tut++; break;
    case 6: {                                          /* château sur la case 0xC61 (33, 49) ; ailleurs, il est détruit */
        const RideModel *m = &g->rules.ride[TUT_RIDE];
        int off = m->obj_off, oy = (off + 32) >= 0 ? (off + 32) / 64 : -((-(off + 32) + 63) / 64), ox = off - oy * 64;
        g->tut_nt = 0;
        for (int k = 0; k < m->ntiles && g->tut_nt < 2; k++) if (k == 0 || k == m->ntiles - 1) { g->tut_tx[g->tut_nt] = 33 - ox + m->tdx[k]; g->tut_ty[g->tut_nt++] = 49 - oy + m->tdy[k]; }
        for (int i = 1; i < MAX_OBJ; i++) {
            Obj *o = &w->o[i];
            if (o->cls != CL_RIDE) continue;
            if (obj_tx(o) == 33 && obj_ty(o) == 49) { g->tut++; g->tut_t = i; break; }
            demolish(s, i); toast(g, T("Placez le château sur les cases qui clignotent"));
        }
        break;
    }
    case 7: {                                          /* entrée en ('$', '2') = (36, 50) */
        int r = (int)g->tut_t; tut_tiles(g, 36, 50, 36, 50);
        if (r > 0 && w->o[r].door && obj_tx(&w->o[w->o[r].door]) == 36 && obj_ty(&w->o[w->o[r].door]) == 50) g->tut++;
        else if (r > 0 && !w->placing && !w->o[r].door) { w->placing = (int16_t)r; w->place_step = 1; g->tool = TOOL_DOOR; }
        break;
    }
    case 8: {                                          /* sortie : la case 0x3282 (32, 50) porte le drapeau 0x20 */
        int r = (int)g->tut_t; tut_tiles(g, 32, 50, 32, 50);
        if (tut_has(g, 32, 50, 0x20) || (r > 0 && w->o[r].exitdoor && obj_tx(&w->o[w->o[r].exitdoor]) == 32 && obj_ty(&w->o[w->o[r].exitdoor]) == 50)) g->tut++;
        else if (r > 0 && !w->placing && !w->o[r].exitdoor) { w->placing = (int16_t)r; w->place_step = 2; g->tool = TOOL_DOOR; }
        break;
    }
    case 9: g->tut_tab = CAT_PATHS; g->tut_card = game_find_def(g, ITEM_QUEUE, 0); if (tut_selected(g, ITEM_QUEUE, 0)) g->tut++; break;
    case 10: tut_tiles(g, 36, 51, 36, 52); if (tut_has(g, 36, 51, 8) && tut_has(g, 36, 52, 8)) g->tut++; break;
    case 12: tut_tiles(g, 32, 52, 32, 51); if (tut_has(g, 32, 52, 2) && tut_has(g, 32, 51, 2)) g->tut++; break;
    case 13: g->tut_tab = CAT_SHOPS; if (g->cat == CAT_SHOPS) g->tut++; break;
    case 14: g->tut_tab = CAT_SHOPS; g->tut_card = game_find_def(g, ITEM_SHOP, TUT_SHOP); if (tut_selected(g, ITEM_SHOP, TUT_SHOP)) g->tut++; break;
    case 15:                                           /* stand sur la case 0xD1D (29, 52) ; ailleurs, détruit */
        tut_tiles(g, 29, 52, 29, 52);
        for (int i = 1; i < MAX_OBJ; i++) {
            Obj *o = &w->o[i];
            if (o->cls != CL_SHOP) continue;
            if (obj_tx(o) == 29 && obj_ty(o) == 52) { g->tut++; break; }
            demolish(s, i); toast(g, T("Placez la boutique sur la case qui clignote"));
        }
        break;
    case 16: g->tut_gate = 1; if (p->open) g->tut++; break;
    case 17: case 20: case 23: {                       /* icône du personnel (mode 9) */
        int t = step == 17 ? TUT_SHARK : step == 20 ? TUT_CLEANER : TUT_MECH;
        g->tut_tab = CAT_STAFF; if (g->cat == CAT_STAFF || tut_selected(g, ITEM_STAFF, t)) g->tut++;
        break;
    }
    case 18: case 21: case 24: {
        int t = step == 18 ? TUT_SHARK : step == 21 ? TUT_CLEANER : TUT_MECH;
        g->tut_tab = CAT_STAFF; g->tut_card = game_find_def(g, ITEM_STAFF, t); if (tut_selected(g, ITEM_STAFF, t)) g->tut++;
        break;
    }
    case 19: tut_tiles(g, 32, 54, 32, 54); if (tut_obj_at(g, CL_STAFF, 32, 54, TUT_SHARK)) g->tut++; break;   /* 0x3680 */
    case 22: tut_tiles(g, 30, 53, 30, 53); if (tut_obj_at(g, CL_STAFF, 30, 53, TUT_CLEANER)) g->tut++; break; /* 0x3578 */
    case 25: tut_tiles(g, 34, 52, 34, 52); if (tut_obj_at(g, CL_STAFF, 34, 52, TUT_MECH)) g->tut++; break;    /* 0x3488 */
    case 26: g->tut = 27; g->tut_t = (long)w->clock + 600; break;
    case 27:
        if ((long)w->clock >= g->tut_t) {              /* tables d'origine rendues (0x80958) */
            memcpy(w->r_avail, g->tut_ravail, sizeof g->tut_ravail); memcpy(w->s_avail, g->tut_savail, sizeof g->tut_savail);
            g->tut = -1;
        }
        break;
    }
    (void)blink;
}

/* les cases à toucher clignotent dans la vue (0x55BD4 avec le bloc 0xD3B90 + 0x204, une image sur deux) */
static void tut_draw_world(Game *g)
{
    if (g->tut < 0 || !g->tut_nt) return;
    int k = (g->w.clock & 15) > 7 ? 0 : 1;
    if (g->tut_nt == 2 && (g->tut_tx[0] != g->tut_tx[1] || g->tut_ty[0] != g->tut_ty[1])) outline(g, g->tut_tx[k], g->tut_ty[k], g->c_yellow);
    else if (k) outline(g, g->tut_tx[0], g->tut_ty[0], g->c_yellow);
    if (g->tut == 6) for (int i = 0; i < 2; i++) outline(g, g->tut_tx[i], g->tut_ty[i], g->c_green);
}

/* halo clignotant autour d'un élément d'interface à toucher */
static void tut_halo(Game *g, int x, int y, int w, int h)
{
    if (((g->frame_count >> 3) & 1) == 0) return;
    Ui *u = &g->ui;
    ui_rect(u, x - 4, y - 4, w + 8, 3, 1, 0xFFFFB000u); ui_rect(u, x - 4, y + h + 1, w + 8, 3, 1, 0xFFFFB000u);
    ui_rect(u, x - 4, y - 4, 3, h + 8, 1, 0xFFFFB000u); ui_rect(u, x + w + 1, y - 4, 3, h + 8, 1, 0xFFFFB000u);
}

/* le texte de l'étape (groupe LANG 25) dans la bulle du conseiller ; 26 n'est jamais affiché (passage immédiat à 27) */
static void ui_tutorial(Game *g)
{
    if (g->tut < 1 || g->tut == 26) return;
    Ui *u = &g->ui;
    int w = 640, x = 14, y = TOP_H + 56, tx0 = x + (g->adv_img >= 0 ? 84 : 16);
    int th = text_wrap(u, tx0, 0, x + w - 16 - tx0, 17, FONT_REGULAR, 0, lang_nice(g, 25, g->tut));   /* mesure */
    int h = th + 58 < 118 ? 118 : th + 58;
    ui_rect(u, x + 3, y + 4, w, h, 10, 0x40000000u);
    ui_rect(u, x, y, w, h, 10, PL_BLACK);
    ui_rect(u, x + 1, y + 1, w - 2, h - 2, 9, 0xFFFFFDE8u);
    int tx = x + 16;
    if (g->adv_img >= 0) { ui_image_fit(u, g->adv_img, x + 10, y + 12, 62, 74); tx = x + 84; }
    text_wrap(u, tx, y + 14, x + w - 16 - tx, 17, FONT_REGULAR, COL_TEXT, lang_nice(g, 25, g->tut));
    ui_text(u, x + 16, y + h - 22, 12, FONT_BOLD, 0xFF777777u, ALIGN_LEFT, T("Visite guidée — étape %d / 26"), g->tut > 26 ? 26 : g->tut);
    if (ui_button(u, x + w - 150, y + h - 34, 134, 26, g->tut >= 27 ? T("Fermer") : T("Quitter la visite"), 13, 0)) {
        memcpy(g->w.r_avail, g->tut_ravail, sizeof g->tut_ravail); memcpy(g->w.s_avail, g->tut_savail, sizeof g->tut_savail);
        g->tut = -1;
    }
    ui_block(u, x, y, w, h);
}

/* Le conseiller d'origine, en bas à gauche de la vue (0x5E2C5) : son portrait (MREQ-0 n° 20) et sa bulle
   (HPANEL-0 n° 81 gauche, 82 milieu répété, 83 droite) où défile son avis. Un clic sur lui ouvre la fenêtre. */
static void ui_advisor_corner(Game *g)
{
    Ui *u = &g->ui;
    if (g->adv_img < 0) return;
    int w = 62, h = 74, x = 8, y = (g->legacy ? UI_H - 44 * 2 : UI_H - (g->build_min ? BUILD_MIN_H : BOTTOM_H)) - h - 2;
    int hov = ui_hover(u, x, y, w, h);
    if (g->adv_bubble > 0 && !g->paused) g->adv_bubble--;
    const char *msg = g->adv_hn ? g->adv_hist[0] : T("Bonjour ! Je vous donnerai ici mes conseils.");
    if ((g->adv_bubble > 0 || hov) && g->bub_img[0] >= 0 && g->bub_img[1] >= 0 && g->bub_img[2] >= 0) {
        int bx = x + w - 4, by = y + 8, bh = 46, maxw = UI_W - bx - 24 - 56 - 46;
        if (maxw > 760) maxw = 760;
        int tw = ui_text_width(u, msg, 15, FONT_BOLD);
        int inner = tw < maxw ? tw : maxw;
        inner = (inner + 15) / 16 * 16;                     /* le milieu se répète par morceaux entiers */
        ui_image(u, g->bub_img[0], bx, by, 56, bh);
        for (int k = 0; k < inner; k += 16) ui_image(u, g->bub_img[1], bx + 56 + k, by, 16, bh);
        ui_image(u, g->bub_img[2], bx + 56 + inner, by, 46, bh);
        char vis[300]; ticker_text(g, msg, inner, 15, FONT_BOLD, vis);
        ui_text(u, bx + 50, by + (bh - 15) / 2 - 1, 15, FONT_BOLD, 0xFF222222u, ALIGN_LEFT, "%s", vis);
        if (ui_hover(u, bx, by, 56 + inner + 46, bh) && u->pressed) { g->adv_open = 1; g->adv_unread = 0; u->clicks++; u->pressed = 0; }
        ui_block(u, bx, by, 56 + inner + 46, bh);
    }
    ui_image(u, g->adv_img, x, y, w, h);
    if (hov && u->pressed) { g->adv_open = !g->adv_open; g->adv_unread = 0; u->clicks++; u->pressed = 0; }
    ui_block(u, x, y, w, h);
}

/* ------------------------------------------------ fenêtres multiples
   Ids : 1 parc, 2 finances, 3 recherche, 4 pensées, 5 fiche, 10 bourse, 12 graphiques, 13 stocks (empilées) ;
   6 pause, 7 nouveauté, 8 conseiller, 9 négociation / enchère, 11 fin d'année (par-dessus, non empilées). */
static const int KIND_ID[10] = { 0, 1, 2, 3, 4, 10, 12, 13, 14, 16 };   /* 14 listes, 16 carte (17 : sauvegardes) */
static int id_kind(int id) { for (int k = 1; k < 10; k++) if (KIND_ID[k] == id) return k; return 0; }
static int managed(int id) { return id == 5 || id_kind(id) != 0; }
static void win_front(Game *g, int id)
{
    int n = 0;
    for (int k = 0; k < g->nz; k++) if (g->zord[k] != id) g->zord[n++] = g->zord[k];
    g->zord[n++] = id; g->nz = n;
}
static void win_set(Game *g, int id, int on)
{
    if (on) { g->open[id] = 1; win_front(g, id); return; }
    g->open[id] = 0;
    int n = 0;
    for (int k = 0; k < g->nz; k++) if (g->zord[k] != id) g->zord[n++] = g->zord[k];
    g->nz = n;
}
static void win_toggle(Game *g, int kind)
{
    int id = KIND_ID[kind];
    if (g->open[id] && g->nz && g->zord[g->nz - 1] != id) { win_front(g, id); g->winshade[id] = 0; return; }   /* derrière : on l'amène devant */
    win_set(g, id, !g->open[id]);
    if (g->open[id]) g->winshade[id] = 0;
}
static void win_close_all(Game *g) { memset(g->open, 0, sizeof g->open); g->nz = 0; }

static uint32_t win_accent(int id)
{
    switch (id) {
    case 1: return 0xFF3E9E52u;   /* parc : vert */
    case 2: return 0xFFD4A017u;   /* finances : or */
    case 3: return 0xFF7D4FC4u;   /* recherche : violet */
    case 4: return 0xFF3A86D4u;   /* pensées : bleu */
    case 5: return 0xFF6C7A89u;   /* fiche : ardoise */
    case 8: return 0xFFE07B39u;   /* conseiller : orange */
    case 10: return 0xFF1F9E9Au;  /* bourse : sarcelle */
    case 12: return 0xFFE0613Au;  /* graphiques : corail */
    case 13: return 0xFF9C6B3Eu;  /* stocks : brun */
    case 14: return 0xFF5C8A3Au;  /* listes : olive */
    case 16: return 0xFF2E7DB0u;  /* carte : bleu de Prusse */
    case 17: return 0xFF4A5A70u;  /* sauvegardes */
    case 9: case 11: return 0xFFC9A227u;
    }
    return 0;
}

/* Fenêtre repliée : un résumé tient lieu de titre (infos rapides) */
static void win_summary(Game *g, int id, const char *title, char *buf, size_t n)
{
    const Park *p = &g->w.park; char m[32];
    switch (id) {
    case 1: snprintf(buf, n, T("%s · %d visiteurs · %d %% contents"), title, p->present, happy_pct(g)); break;
    case 2: fmt_money(m, sizeof m, p->money); snprintf(buf, n, "%s · %s", title, m); break;
    case 3: { int tot = 0; for (int k = 0; k < 6; k++) tot += p->res_budget[k]; snprintf(buf, n, T("%s · %d / mois"), title, tot); } break;
    case 4: snprintf(buf, n, T("%s · %d %% contents"), title, happy_pct(g)); break;
    case 10: fmt_money(m, sizeof m, p->share_price); snprintf(buf, n, T("%s · action %s"), title, m); break;
    case 13: { int lo = 1 << 30, k = -1; for (int i = 0; i < NSTOCK; i++) if (g->rules.stock_lang[i] && p->stock[i].qty < lo) { lo = p->stock[i].qty; k = i; }
               if (k >= 0) { char nm[32]; nice_name(nm, sizeof nm, lang(g, g->rules.stock_lang[k])); snprintf(buf, n, "%s · %s : %d", title, nm, lo); }
               else snprintf(buf, n, "%s", title); } break;
    default: snprintf(buf, n, "%s", title);
    }
}


/* Petite grande roue (icône du menu de l'application) : 8 nacelles colorées qui tournent lentement */
static void draw_wheel(Ui *u, int x, int y, long frame, uint32_t ink)
{
    int cx = x + 9, cy = y + 8, r = 7;
    for (int k = 0; k < 8; k++) {                                   /* pieds */
        ui_rect(u, cx - 1 - k / 2 * 1 - k / 3, cy + 1 + k, 2, 1, 0, ink);
        ui_rect(u, cx + k / 2 + k / 3, cy + 1 + k, 2, 1, 0, ink);
    }
    for (int k = 0; k < 24; k++) {                                  /* jante */
        double a = k * 6.2831853 / 24;
        ui_rect(u, cx + (int)lround(r * cos(a)), cy + (int)lround(r * sin(a)), 1, 1, 0, ink);
    }
    ui_rect(u, cx - r + 1, cy, 2 * r - 1, 1, 0, ink); ui_rect(u, cx, cy - r + 1, 1, 2 * r - 1, 0, ink);   /* rayons */
    static const uint32_t CAB[4] = { 0xFFD8403Au, 0xFFF2B830u, 0xFF3FA7E0u, 0xFF57C05Au };
    double rot = (double)frame / 90.0;
    for (int k = 0; k < 8; k++) {                                   /* nacelles */
        double a = rot + k * 6.2831853 / 8;
        int nx = cx + (int)lround(r * cos(a)), ny = cy + (int)lround(r * sin(a));
        ui_rect(u, nx - 1, ny - 1, 3, 3, 0, CAB[k & 3]);
    }
    ui_rect(u, cx - 1, cy - 1, 3, 3, 0, ink);
}

/* triangle « lecture » vers la droite, h impair */
static void play_tri(Ui *u, int x, int cy, int h, uint32_t c)
{
    for (int k = 0; k <= h / 2; k++) ui_rect(u, x + k, cy - (h / 2 - k), 1, 2 * (h / 2 - k) + 1, 0, c);
}

/* « ? » : outil 8 d'origine (désigner un objet), sans outil de construction */
/* Gomme « Effacer » (outil Démolir) dessinée à la manière des icônes de 1994 (HPANEL-0) : contour noir, gomme
   rose en relief, fourreau bleu ciel rayé, miettes ; créée une fois, une seule commande de dessin */
static void select_tool(Game *g, int tool, int def);
/* Thème Origine : le motif d'une icône de la barre du bas de 1994 (HPANEL-0), détouré : on garde les points chauds
   (rouge, or, orangé), on retire le fond bleu du bouton d'origine ; petite ombre bleu nuit. Créé une fois. */
static int is_bg(uint32_t c, const uint32_t *bg, int n) { for (int k = 0; k < n; k++) if (bg[k] == c) return 1; return 0; }
static int hp_detour(Game *g, int spr)
{
    static int cache[84]; static int init;
    if (!init) { for (int k = 0; k < 84; k++) cache[k] = -2; init = 1; }
    if (spr < 0 || spr >= 84) return -1;
    if (cache[spr] != -2) return cache[spr];
    cache[spr] = -1;
    if (g->hp_img[spr] < 0) return -1;
    const ImageRGBA *s = &g->ui.images[g->hp_img[spr]];
    static uint32_t bg[64]; static int nbg = -1;          /* teintes du fond des boutons : celles du grand panneau n° 21 (sauf le noir) */
    if (nbg < 0) {
        nbg = 0;
        if (g->hp_img[21] >= 0) {
            const ImageRGBA *p21 = &g->ui.images[g->hp_img[21]];
            for (int k = 0; k < p21->w * p21->h && nbg < 64; k++) {
                uint32_t c = p21->px[k] & 0xFFFFFFu; int seen = c == 0;
                for (int j = 0; j < nbg && !seen; j++) seen = bg[j] == c;
                if (!seen) bg[nbg++] = c;
            }
        }
    }
    #define HOT(c) (((c) >> 24) && !is_bg((c) & 0xFFFFFFu, bg, nbg))
    int x0 = s->w, y0 = s->h, x1 = -1, y1 = -1;
    for (int yy = 4; yy < s->h - 4; yy++) for (int xx = 4; xx < s->w - 4; xx++)
        if (HOT(s->px[yy * s->w + xx])) { if (xx < x0) x0 = xx; if (yy < y0) y0 = yy; if (xx > x1) x1 = xx; if (yy > y1) y1 = yy; }
    if (x1 < x0) return -1;
    int W = x1 - x0 + 3, H = y1 - y0 + 3;
    ImageRGBA q = { W, H, calloc((size_t)W * H, 4) };
    if (!q.px) return -1;
    for (int yy = 0; yy <= y1 - y0; yy++) for (int xx = 0; xx <= x1 - x0; xx++) {
        uint32_t c = s->px[(y0 + yy) * s->w + x0 + xx];
        if (!HOT(c)) continue;
        q.px[(yy + 1) * W + xx + 1] = c;
        if (!q.px[(yy + 2) * W + xx + 2]) q.px[(yy + 2) * W + xx + 2] = 0xFF0C2C65u;
    }
    #undef HOT
    return cache[spr] = ui_add_image(&g->ui, q);
}

/* Pièce d'or dessinée à la manière des icônes de 1994 : contour noir, or en 4 tons de la palette du jeu, liseré,
   « $ » en relief, reflet blanc. Créée une fois. */
static int coin_img(Game *g)
{
    static int img = -2;
    if (img != -2) return img;
    static const char *P[18] = {
        "......kkkkkk......",
        "....kkYYYYYYkk....",
        "...kYYyyyyyyYYk...",
        "..kYyyWYYYYyyyok..",
        ".kYyyWYYdYYYyyook.",
        ".kYyWYYdddddYyyok.",
        "kYyyYYdYdYYYYyyook",
        "kYyYYYdYdYYYYYyook",
        "kYyYYYYdddddYYyook",
        "kYyYYYYYYdYdYYyook",
        "kYyYYYYYYdYdYYyook",
        "kYyyYYdddddYYyyook",
        ".kYyyYYYdYYYyyook.",
        ".kYyyyYYYYYyyyook.",
        "..kYyyyyyyyyyook..",
        "...kooooooooook...",
        "....kkoooooookk...",
        "......kkkkkk......" };
    enum { N = 18 };
    ImageRGBA im = { N, N, calloc(N * N, 4) };
    if (!im.px) return img = -1;
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        char c = P[y][x];
        im.px[y * N + x] = c == 'k' ? 0xFF000000u : c == 'Y' ? 0xFFFFDB51u : c == 'y' ? 0xFFF7B238u : c == 'o' ? 0xFFC78A24u
                         : c == 'd' ? 0xFF864918u : c == 'W' ? 0xFFFFFFFFu : 0;
    }
    return img = ui_add_image(&g->ui, im);
}

static int eraser_img(Game *g)
{
    static int img = -2;
    if (img != -2) return img;
    enum { W = 26, H = 20 };
    ImageRGBA im = { W, H, calloc(W * H, 4) };
    if (!im.px) return img = -1;
    const int EW = 18, EH = 13, oy = 1;
    for (int r = 0; r < EH; r++) {
        int x0 = 1 + (EH - 1 - r) * 2 / 3;                      /* légère pente, comme posée de biais */
        for (int c = 0; c < EW; c++) {
            uint32_t col;
            int edge = r == 0 || r == EH - 1 || c == 0 || c == EW - 1;
            if (edge || c == 7) col = 0xFF000000u;
            else if (c < 7) col = r == 1 ? 0xFFFFCFCFu : r >= EH - 4 ? 0xFFCB1C1Cu : (c == 2 && r == 3) ? 0xFFFFFFFFu : c == 1 ? 0xFFFF9A9Au : 0xFFFF6969u;   /* gomme */
            else col = r == 1 ? 0xFFBAFFFFu : r >= EH - 4 ? 0xFF2859A6u : (c == 11 || c == 14) ? 0xFF3C79D7u : 0xFF6DC3FFu;   /* fourreau */
            int x = x0 + c, y = oy + r;
            if (x >= 0 && x < W && y >= 0 && y < H) im.px[y * W + x] = col;
        }
    }
    static const int8_t CR[][2] = { { 1, 16 }, { 3, 17 }, { 5, 16 }, { 6, 18 }, { 8, 17 } };   /* miettes */
    for (size_t k = 0; k < sizeof CR / sizeof CR[0]; k++) {
        im.px[CR[k][1] * W + CR[k][0]] = k & 1 ? 0xFF000000u : 0xFFCB1C1Cu;
        if (CR[k][0] + 1 < W) im.px[CR[k][1] * W + CR[k][0] + 1] = 0xFFFF9A9Au;
    }
    return img = ui_add_image(&g->ui, im);
}

static void help_tool(Game *g)
{
    if (g->tool == TOOL_DOOR) toast(g, T("Entrée/sortie à poser plus tard depuis la fiche de l'attraction"));
    g->tool = TOOL_NONE; g->w.placing = 0; g->w.place_step = 0; pince_release(g, 1); g->lg_tool = 8;
    if (g->cat == CAT_BULLDOZE) g->cat = CAT_RIDES;
}

static void ui_top_bar(Game *g)
{
    ui_layer(&g->ui);
    Ui *u = &g->ui;
    Park *p = &g->w.park;
    /* barre des menus (Mac OS 8) : face grise, filet noir dessous, coins de l'écran arrondis */
    const int MB = 22;
    ui_rect(u, 0, 0, UI_W, MB, 0, ui_tc(TC_MENUBAR));
    if (ui_theme == THEME_ORIGINAL && ui_tex_blue >= 0) {   /* Origine : barre des menus au grain bleu des boutons de 1994 */
        ui_tile(u, ui_tex_blue, 0, 1, UI_W, MB - 3, 2);
        ui_rect(u, 0, MB - 3, UI_W, 2, 0, 0xFF3C79D7u);
    }
    ui_rect(u, 0, 0, UI_W, 1, 0, ui_menubar_ink() == 0xFFFFFFFFu ? 0x30FFFFFFu : 0xFFFFFFFFu);   /* barre foncée : filet discret */
    ui_rect(u, 0, MB - 1, UI_W, 1, 0, PL_BLACK);
    for (int k = 0; k < 5 && ui_theme == THEME_PLATINUM; k++) {   /* coins noirs arrondis du haut de l écran (Mac) */
        int c = (int)(5 - __builtin_sqrt((double)(25 - (5 - k) * (5 - k))) + 0.5);
        if (c > 0) { ui_rect(u, 0, k, c, 1, 0, PL_BLACK); ui_rect(u, UI_W - c, k, c, 1, 0, PL_BLACK); }
    }
    ui_block(u, 0, 0, UI_W, TOP_H);
    int mx = 12;
    {   /* menu de l'application : ouvre le menu du jeu */
        int w = ui_text_width(u, T("OpenTP"), 15, FONT_BOLD) + 44;
        int on = g->menu_open || ((u->down & 1) && ui_hover(u, mx, 0, w, MB - 1));
        if (ui_menu_title(u, mx, 0, w, MB - 1, "", g->menu_open)) g->menu_open = 1;
        uint32_t ink = on ? (ui_theme != THEME_ORIGINAL ? 0xFFFFFFFFu : COL_TEXT) : ui_menubar_ink();
        draw_wheel(u, mx + 9, 2, (long)g->frame_count, ink);
        ui_text(u, mx + 32, (MB - 1 - 15) / 2 - 1, 15, FONT_BOLD, ink, ALIGN_LEFT, T("OpenTP"));
        mx += w;
    }
    static const char *WN[9] = { "Parc", "Finances", "Recherche", "Pensées", "Bourse", "Graphiques", "Stocks", "Listes", "Carte" };
    for (int i = 0; i < 9; i++) {
        if (i == 5) continue;                          /* graphiques : onglet de la fenêtre Finances */
        if (i == 6 && p->mode != 2) continue;          /* commandes de stock : mode Globale seulement (0x79A04) */
        int w = ui_text_width(u, WN[i], 15, FONT_BOLD) + 22;
        /* 0x4E359 : Recherche clignote (horloge & 15 > 7) tant qu'une nouveauté n'a pas été vue */
        int flash = i == WIN_RESEARCH - 1 && g->w.res_flash && (g->w.clock & 15) > 7;
        if (ui_menu_title(u, mx, 0, w, MB - 1, WN[i], g->open[KIND_ID[i + 1]] || flash)) win_toggle(g, i + 1);
        mx += w;
    }
    vues_x = -1;
    if (game_enh(g, E_HEAT)) {                         /* amélioration : menu « Vues » (statistique coloriée sur le parc) */
        int w = ui_text_width(u, T("Vues"), 15, FONT_BOLD) + 22;
        if (ui_menu_title(u, mx, 0, w, MB - 1, T("Vues"), g->heat_menu || g->heat_mode)) g->heat_menu = !g->heat_menu;
        vues_x = mx; vues_w = w; mx += w;
    } else { g->heat_menu = 0; g->heat_mode = 0; }
    int day, month, year; day_month_year(&g->sim, &day, &month, &year);
    if (g->w.park.park_name[0])
        ui_text(u, UI_W - 16, 3, 15, FONT_BOLD, ui_menubar_ink(), ALIGN_RIGHT, T("%s  \xe2\x80\x94  %d %s, an %d"), g->w.park.park_name, day, T(MONTHS[month]), year);
    else ui_text(u, UI_W - 16, 3, 15, FONT_BOLD, ui_menubar_ink(), ALIGN_RIGHT, T("%d %s, an %d"), day, T(MONTHS[month]), year);

    /* barre d'outils : état du parc dans des champs creusés, boutons biseautés à droite */
    int y0 = MB, th = TOP_H - MB;
    ui_bevel(u, 0, y0, UI_W, th, 0, COL_PANEL);
    ui_rect(u, 0, TOP_H - 1, UI_W, 1, 0, 0xFF555555u);
    char m[48]; fmt_money(m, sizeof m, p->money);
    int x = 10, fy = y0 + 4, fh = th - 8;
    int mw = ui_text_width(u, m, 16, FONT_BOLD) + 24; if (mw < 110) mw = 110;
    mw += 18;
    ui_frame(u, x, fy, mw, fh, 1, 0xFFFFFFFFu);
    if (ui_theme == THEME_ORIGINAL && coin_img(g) >= 0) ui_image(u, coin_img(g), x + 5, fy + (fh - 18) / 2, 18, 18);   /* pièce d'or façon 1994 */
    else {   /* pièce */
        int cx = x + 6, cy = fy + (fh - 14) / 2;
        ui_rect(u, cx, cy, 14, 14, 7, 0xFF9A6A10u); ui_rect(u, cx + 1, cy + 1, 12, 12, 6, 0xFFF2C440u);
        ui_rect(u, cx + 4, cy + 3, 6, 8, 3, 0xFFD9A11Fu); ui_rect(u, cx + 3, cy + 2, 3, 2, 1, 0xFFFFF0B0u);
    }
    ui_text(u, x + mw - 8, fy + (fh - 16) / 2 - 1, 16, FONT_BOLD, p->money < 0 ? COL_BAD : COL_TEXT, ALIGN_RIGHT, "%s", m);
    x += mw + 14;
    ui_text(u, x, fy + (fh - 14) / 2 - 1, 14, FONT_REGULAR, COL_TEXT, ALIGN_LEFT, T("Visiteurs :"));
    x += ui_text_width(u, T("Visiteurs :"), 14, FONT_REGULAR) + 6;
    ui_frame(u, x, fy, 58, fh, 1, 0xFFFFFFFFu);
    ui_text(u, x + 50, fy + (fh - 16) / 2 - 1, 16, FONT_BOLD, COL_TEXT, ALIGN_RIGHT, "%d", p->present);
    x += 58 + 14;
    {   /* bonheur : visage, pourcentage, barre contents / moyens / mécontents ; clic → Pensées */
        int hp = happy_pct(g), tot = p->n_happy + p->n_meh + p->n_unhappy;
        int bw = 236, hx = x;
        int hov = ui_hover(u, hx, fy - 1, bw, fh + 2);
        if (hov && u->pressed) { win_toggle(g, WIN_THOUGHTS); u->clicks++; u->pressed = 0; }
        int face_spr = -1;
        if (ui_theme == THEME_ORIGINAL) {                    /* visage d'époque : barre du bas de 1994, table 0xB93BC (7 humeurs) */
            int32_t hv = rivals_player_k32(&g->sim, 0xAE), H = p->happy_hi, L = p->happy_lo;
            int k = H + 300 < hv ? 0 : H + 50 < hv ? 1 : H - 50 < hv ? 2 : L + 50 < hv ? 3 : L - 50 < hv ? 4 : L - 300 < hv ? 5 : 6;
            int sp = g->rules.tab[0xB93BC - 0xB0000 + k];
            if (sp > 0 && sp < 84) face_spr = g->hp_img[sp];
        }
        if (face_spr >= 0) ui_image_fit(u, face_spr, hx - 1, fy - 1, 26, fh + 2);
        else {   /* visage dessiné, continu : teinte rouge → jaune → vert et bouche de la grimace au sourire selon le bonheur */
            int cx = hx + 1, cy = fy + (fh - 22) / 2, D = 22;
            int r1, g1, b1, t = hp < 0 ? 0 : hp > 100 ? 100 : hp;
            if (t < 50) { r1 = 0xE0; g1 = 0x40 + (0xC0 - 0x40) * t / 50; b1 = 0x3A; }
            else { r1 = 0xE0 - (0xE0 - 0x58) * (t - 50) / 50; g1 = 0xC0 - (0xC0 - 0xBE) * (t - 50) / 50; b1 = 0x3A + (0x50 - 0x3A) * (t - 50) / 50; }
            uint32_t fc = 0xFF000000u | (uint32_t)r1 << 16 | (uint32_t)g1 << 8 | (uint32_t)b1;
            uint32_t hi = 0xFF000000u | (uint32_t)(r1 + (255 - r1) / 2) << 16 | (uint32_t)(g1 + (255 - g1) / 2) << 8 | (uint32_t)(b1 + (255 - b1) / 2);
            for (int yy = 0; yy < D; yy++) {                     /* disque en pixels, contour noir */
                double dy = yy + 0.5 - D / 2.0; int hw = (int)(sqrt(D * D / 4.0 - dy * dy) + 0.5);
                if (hw <= 0) continue;
                ui_rect(u, cx + D / 2 - hw, cy + yy, 2 * hw, 1, 0, PL_BLACK);
                int iw = hw - 1 - (yy == 0 || yy == D - 1); if (iw > 0) ui_rect(u, cx + D / 2 - iw, cy + yy, 2 * iw, 1, 0, yy < 4 ? hi : fc);
            }
            ui_rect(u, cx + 5, cy + 4, 3, 2, 0, 0xC0FFFFFFu);   /* reflet */
            int eh = t < 20 ? 2 : 3;                            /* yeux (plissés quand on est très malheureux) */
            ui_rect(u, cx + 7, cy + 7 + (3 - eh), 2, eh, 0, PL_BLACK); ui_rect(u, cx + 13, cy + 7 + (3 - eh), 2, eh, 0, PL_BLACK);
            if (t < 20) { ui_rect(u, cx + 6, cy + 5, 3, 1, 0, PL_BLACK); ui_rect(u, cx + 13, cy + 5, 3, 1, 0, PL_BLACK); }   /* sourcils froncés */
            double c = (t - 50) / 50.0 * 3.5;                  /* courbure de la bouche : −3.5 (grimace) .. +3.5 (sourire) */
            if (t >= 85) ui_rect(u, cx + 8, cy + 14, 6, 2, 0, 0xFFFFFFFFu);   /* grand sourire : les dents */
            for (int i = 0; i < 10; i++) {
                double q = (i - 4.5) / 4.5; int my = cy + 15 + (int)lround(c * (1 - q * q) - c * 0.5);
                ui_rect(u, cx + 6 + i, my - 1, 1, 2, 0, PL_BLACK);
            }
        }
        ui_text(u, hx + 28, fy + (fh - 16) / 2 - 1, 16, FONT_BOLD, COL_TEXT, ALIGN_LEFT, "%d %%", hp);
        int sx = hx + 80, sw = bw - 84, sy = fy + 3, sh = fh - 6;
        ui_frame(u, sx, sy, sw, sh, 1, 0xFFEEEEEEu);
        static const uint32_t C3[3] = { 0xFF55BB55u, 0xFFEEBB33u, 0xFFDD4444u };
        int val[3] = { p->n_happy, p->n_meh, p->n_unhappy }, ix = sx + 2, iw = sw - 4;
        for (int k = 0; k < 3 && tot; k++) {
            int seg = k == 2 ? sx + 2 + iw - ix : iw * val[k] / tot;
            if (seg > 0) { ui_rect(u, ix, sy + 2, seg, sh - 4, 0, C3[k]); ui_rect(u, ix, sy + 2, seg, 1, 0, 0x80FFFFFFu); }
            ix += seg;
        }
        x += bw + 14;
    }
    int bx = UI_W - 10 - (game_enh(g, E_FAST) ? 5 : 4) * 36 - 12 - 130, fwx = bx - 44, qx = fwx - 40;   /* × 8 : un segment de plus */
    if (g->adv_img < 0) {   /* sans les images d'origine : bouton et bandeau défilant dans la barre d'outils */
        int on = g->adv_open;
        int flash = g->adv_unread && (g->w.clock & 16);
        int ax = x;
        if (ui_bevel_button(u, ax, fy - 1, 30, fh + 2, "", 14, on || flash)) { g->adv_open = !g->adv_open; g->adv_unread = 0; }
        /* icône : bulle de dialogue */
        uint32_t ic = on || flash ? 0xFFFFFFFFu : PL_BLACK, bg = on || flash ? 0xFF999999u : COL_PANEL;
        ui_rect(u, ax + 7, fy + 4, 16, 11, 4, ic); ui_rect(u, ax + 8, fy + 5, 14, 9, 3, bg);
        ui_rect(u, ax + 10, fy + 15, 3, 2, 0, ic); ui_rect(u, ax + 9, fy + 17, 2, 2, 0, ic);
        ui_rect(u, ax + 11, fy + 8, 2, 2, 0, ic); ui_rect(u, ax + 14, fy + 8, 2, 2, 0, ic); ui_rect(u, ax + 17, fy + 8, 2, 2, 0, ic);
        int tx = ax + 36, tw = qx - 14 - tx;
        if (tw > 80) {
            ui_frame(u, tx, fy, tw, fh, 1, 0xFFFFFFE8u);
            const char *msg = g->adv_hn ? g->adv_hist[0] : T("Le conseiller vous donnera ici ses avis.");
            int mw = ui_text_width(u, msg, 14, FONT_REGULAR);
            char vis[300]; (void)mw;
            ticker_text(g, msg, tw - 16, 14, FONT_REGULAR, vis);
            ui_text(u, tx + 8, fy + (fh - 14) / 2 - 1, 14, FONT_REGULAR, COL_TEXT, ALIGN_LEFT, "%s", vis);
            if (ui_hover(u, tx, fy, tw, fh) && u->pressed) { g->adv_open = 1; g->adv_unread = 0; u->clicks++; u->pressed = 0; }
        }
    }

    if (!g->legacy && !g->rclick_destroy) {   /* clic moderne : la gomme (outil Démolir, à bascule) à la place du « ? » */
        int ex = qx, on = g->tool == TOOL_BULLDOZE, im = eraser_img(g);
        if (ui_bevel_button(u, ex, fy - 1, 34, fh + 2, "", 14, on)) select_tool(g, TOOL_BULLDOZE, 0);
        if (im >= 0) ui_image(u, im, ex + 17 - 13 + on, fy + fh / 2 - 10 + on, 26, 20);
        if (ui_hover(u, ex, fy - 1, 34, fh + 2)) ui_text(u, ex + 17, TOP_H + 6, 13, FONT_REGULAR, COL_TEXT, ALIGN_CENTER, "%s", T("Effacer : démolir allées, décors, constructions"));
    }
    if (g->rclick_destroy) {   /* « ? » : désigner un objet (outil 8 d'origine) ; utile seulement quand le clic droit démolit */
        int sel = g->tool == TOOL_NONE && !g->pince && g->lg_tool == 8;
        int qi = ui_theme == THEME_ORIGINAL ? hp_detour(g, 15) : -1;   /* Origine : le « ? » rouge de 1994 */
        if (ui_bevel_button(u, qx, fy - 1, 34, fh + 2, qi >= 0 ? "" : "?", 17, sel)) help_tool(g);
        if (qi >= 0) { int d = (u->down & 1) && ui_hover(u, qx, fy - 1, 34, fh + 2); ui_image_fit(u, qi, qx + 4 + d, fy + 2 + d, 26, fh - 4); }
        if (ui_hover(u, qx, fy - 1, 34, fh + 2)) ui_text(u, qx + 17, TOP_H + 6, 13, FONT_REGULAR, COL_TEXT, ALIGN_CENTER, T("Désigner un objet (aucun outil)"));
    }
    {   /* feux d'artifice (touche F) : bouton à bascule, étoile éclatée */
        int on = p->fw == 1;
        if (ui_bevel_button(u, fwx, fy - 1, 34, fh + 2, "", 14, on)) toggle_fireworks(g);
        uint32_t ic = on ? 0xFFFFE070u : 0xFFCC3355u;
        int cx = fwx + 17, cy = fy + fh / 2;
        static const int8_t RX[8] = { 0, 5, 7, 5, 0, -5, -7, -5 }, RY[8] = { -7, -5, 0, 5, 7, 5, 0, -5 };
        for (int k = 0; k < 8; k++) ui_rect(u, cx + RX[k] - 1, cy + RY[k] - 1, 3, 3, 1, ic);
        ui_rect(u, cx - 2, cy - 2, 4, 4, 2, on ? 0xFFFFFFFFu : 0xFF3366CCu);
        if (ui_hover(u, fwx, fy - 1, 34, fh + 2)) ui_text(u, fwx + 17, TOP_H + 6, 13, FONT_REGULAR, COL_TEXT, ALIGN_CENTER, on ? T("Arrêter les feux d'artifice (F)") : T("Feux d'artifice : 5 par top (F)"));
    }
    if (g->tut_gate) tut_halo(g, bx, fy - 1, 130, fh + 2);
    if (ui_bevel_button(u, bx, fy - 1, 130, fh + 2, p->open ? T("Parc ouvert") : T("Parc fermé"), 14, !p->open)) {
        park_toggle_key(g);
        toast(g, p->open ? T("Le parc est ouvert") : T("Le parc est fermé : les visiteurs ne peuvent plus entrer"));
    }
    bx += 130 + 12;
    {   /* vitesse : pilule arrondie à 4 segments (pause, ▶, ▶▶, ▶▶▶) */
        static const char *TIP[5] = { "Pause", "Vitesse normale", "Vitesse × 2", "Vitesse × 4", "Vitesse × 8" };
        static const int SPD[5] = { 0, 1, 2, 4, 8 };
        int nseg = game_enh(g, E_FAST) ? 5 : 4;               /* amélioration : × 8 */
        int sw = 36, W = nseg * sw, H = fh + 2, X = bx, Y = fy - 1, rr = H / 2;
        ui_rect(u, X, Y, W, H, rr, PL_BLACK);
        ui_rect(u, X + 2, Y + 2, W - 4, H - 4, rr - 2, 0xFFFFF7E6u);
        ui_rect(u, X + 2 + rr / 2, Y + 3, W - 4 - rr, 2, 0, 0xFFFFFFFFu);
        for (int i = 0; i < nseg; i++) {
            int sx = X + i * sw, on = i == 0 ? g->paused : (!g->paused && g->speed == SPD[i]);
            int hov = ui_hover(u, sx, Y, sw, H);
            if (on) ui_rect(u, sx + 3, Y + 3, sw - 6, H - 6, (H - 6) / 2, ui_tc(TC_PRESSED));
            else if (hov) ui_rect(u, sx + 3, Y + 3, sw - 6, H - 6, (H - 6) / 2, 0x22000000u);
            if (i > 0) ui_rect(u, sx, Y + 6, 1, H - 12, 0, 0x40000000u);
            uint32_t ic = on ? PL_BLACK : 0xFF4A4F5Cu;
            int cy = Y + H / 2;
            if (i == 0) { ui_rect(u, sx + sw / 2 - 5, cy - 5, 3, 11, 0, ic); ui_rect(u, sx + sw / 2 + 2, cy - 5, 3, 11, 0, ic); }
            else for (int k = 0, nt = i, tx0 = sx + sw / 2 - nt * 3 - 1; k < nt; k++) play_tri(u, tx0 + k * 6, cy, 11, ic);
            if (hov) ui_text(u, sx + sw / 2, TOP_H + 6, 13, FONT_REGULAR, COL_TEXT, ALIGN_CENTER, "%s", TIP[i]);
            if (hov && u->pressed) {
                u->clicks++; u->pressed = 0;
                if (i == 0) g->paused = !g->paused; else { g->paused = 0; g->speed = SPD[i]; g->ospd = g->speed - 1; }
            }
        }
        ui_block(u, X, Y, W, H);
    }
}

static void select_tool(Game *g, int tool, int def)
{
    if (g->tool == tool && (tool != TOOL_ITEM || g->tool_def == def)) g->tool = TOOL_NONE;
    else { g->tool = tool; g->tool_def = def; }
}

/* Vignette façon Finder (vue par icônes) : icône sur fond blanc, nom dessous ; sélection = icône assombrie
   et nom en blanc sur fond de surlignage */
static int card(Game *g, int x, int y, int image, const char *name, long price, const char *unit, int selected, int affordable)
{
    Ui *u = &g->ui;
    int w = 124, h = 92, hov = ui_hover(u, x, y, w, h);
    if (image >= 0) ui_image_fit(u, image, x + 22, y + 4, w - 44, 46);
    if (selected) ui_rect(u, x + 20, y + 2, w - 40, 50, 3, 0x66000044u);
    int tw = ui_text_width(u, name, 13, FONT_BOLD) + 8; if (tw > w) tw = w;
    if (selected) ui_rect(u, x + (w - tw) / 2, y + 54, tw, 17, 0, 0xFF333399u);
    ui_text(u, x + w / 2, y + 55, 13, FONT_BOLD, selected ? 0xFFFFFFFFu : affordable ? COL_TEXT : 0xFF888888u, ALIGN_CENTER, "%s", name);
    if (price >= 0) {
        char m[40], m2[56]; fmt_money(m, sizeof m, price);
        snprintf(m2, sizeof m2, "%s%s", m, unit);
        ui_text(u, x + w / 2, y + 73, 12, FONT_REGULAR, affordable ? 0xFF444444u : COL_BAD, ALIGN_CENTER, "%s", m2);
    }
    ui_block(u, x, y, w, h);
    return hov && u->pressed ? ui_take(u) : 0;
}

/* ============================================================== interface Legacy (jeu de 1994)
   Panneau du bas d'origine (0x4DE1A / 0x4DFAC / 0x4E359) : table 0xB93C3, 12 octets par zone (x0, y0, x1, y1, sprite
   normal, sprite choisi, drapeaux d'action) ; entrées 4..13 = les 10 icônes (48 × 44) à y 436 de l'écran 640 × 480,
   14 / 15 = fonds des petits boutons, 16.. = petits boutons (deux rangées). Ici tout est agrandi × 2. */
#define LG_S 2
#define LG_Y (UI_H - 44 * LG_S)
static int lg16(const Game *g, int a) { return g->rules.tab[a - 0xB0000] | g->rules.tab[a - 0xB0000 + 1] << 8; }
static int lg8(const Game *g, int a) { return g->rules.tab[a - 0xB0000]; }


/* icônes 4..13 du panneau Legacy : allée, file, écrans d'achat d'origine (0x35F21), carte, outil 8, visiteurs, banque */
static void lg_open(Game *g, int n, int obj);
static void lf_visitors_init(Game *g);
static void lg_click(Game *g, int e)
{
    int was = g->legacy_sel;
    g->legacy_sel = was == e ? -1 : e;
    switch (e) {
    case 4: g->cat = CAT_PATHS; if (g->legacy_sel == e) select_tool(g, TOOL_ITEM, game_find_def(g, ITEM_PATH, 0)); else g->tool = TOOL_NONE; break;
    case 5: g->cat = CAT_PATHS; if (g->legacy_sel == e) select_tool(g, TOOL_ITEM, game_find_def(g, ITEM_QUEUE, 0)); else g->tool = TOOL_NONE; break;
    case 6: g->lg_scr = 1; g->lg_cur = 0; break;        /* 0x35F21(1) : écran 0x36 */
    case 7: g->lg_scr = 2; g->lg_cur = 0; break;        /* 0x3A */
    case 8: g->lg_scr = 4; g->lg_cur = 0; break;        /* 0x3E : décor */
    case 9: g->lg_scr = 3; g->lg_cur = 0; break;        /* 0x3C : personnel */
    case 10: lg_open(g, 0x40, 0); break;                    /* 0x40641 : carte d'origine (état 0x12) */
    case 11: g->tool = TOOL_NONE; g->w.placing = 0; g->w.place_step = 0; pince_release(g, 1); g->lg_tool = 8; break;   /* 0x1629D : outil 8, désigner */
    case 12: lg_open(g, 0x13, 0); lf_visitors_init(g); g->legacy_sel = -1; break;   /* visage : 0x35F21(0x13), état des visiteurs */
    case 13: lg_open(g, 0, 0); g->legacy_sel = -1; break;                    /* $ : 0x35F21(0), banque */
    }
    g->scroll = 0;
}


/* ------------------------------------------------ écrans d'achat d'origine (Legacy) : 0x35F21 / 0x360C5 / 0x370EC
   Écrans 1 attractions (0x36), 2 boutiques (0x3A), 3 personnel (0x3C), 4 décor (0x3E) = gabarits 0x81 fond (MREQ 160
   en mosaïque), 0x80 description, 0x98 valeurs, 0x83 carrousel de 5 + nom + flèches 15-18, puis 0x84..0x87 libellés et
   boutons (table 0xB67C4 : en-tête puis éléments de 11 octets : type, x0, y0, x1, y1, paramètre, en 640 × 480).
   Cadres : 0xB67BE {fond 64, clair 67, 65, ombre 34, 32, texte 37, 128, 0} ; boutons illustrés (type 64) : 0xB7537[code]
   (normal, enfoncé) dans MREQ-0 ; les sprites « -0 » sont en demi-résolution (× 2 dans le repère 640). */
static double LS; static int LX0;
static int lsx(int x) { return LX0 + (int)(x * LS); }
static int lsy(int y) { return (int)(y * LS); }
static uint32_t pal32(Game *g, int i) { const uint8_t *p = &g->pal.rgb[i * 3]; return 0xFF000000u | (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2]; }


/* type 7 (paramètre 179) : cache la rangée de valeurs (champs 292..562) sous le fond — rangée inutilisée */

typedef struct { int def; int img; long price; int dear; } LgItem;

static int lg_items(Game *g, LgItem *it, int max)
{
    int n = 0;
    for (int i = 0; i < g->ndefs && n < max; i++) {
        const ItemDef *d = &g->defs[i];
        int ok = g->lg_scr == 1 ? d->cat == CAT_RIDES : g->lg_scr == 2 ? d->cat == CAT_SHOPS : g->lg_scr == 3 ? d->kind == ITEM_STAFF
               : (d->kind == ITEM_TREE || d->kind == ITEM_TOILET || d->kind == ITEM_FENCE || d->kind == ITEM_LAKE);
        if (!ok || !def_available(g, d)) continue;
        it[n].def = i; it[n].img = d->image; it[n].price = def_cost(g, d);
        it[n].dear = g->w.park.money - g->w.park.committed < it[n].price;   /* 0x360C5 : J+10 − J+0x0E < prix */
        n++;
    }
    return n;
}



static void lg_close(Game *g) { g->lg_scr = 0; g->legacy_sel = -1; }

static void lg_choose(Game *g, const LgItem *it, int track)
{
    const ItemDef *d = &g->defs[it->def];
    if (it->dear) return;                                /* 0xCE9E3 & 1 : trop cher, rien ne se passe */
    int md = d->kind == ITEM_RIDE ? g->rules.ride[d->model].mode : 0;
    if (track && (md == 4 || md == 6 || md == 28)) { g->tool = TOOL_TRACK; g->track_model = d->model; g->track_ride = 0; }   /* bouton 2 (rails) */
    else { g->tool = TOOL_ITEM; g->tool_def = it->def; }
    g->cat = d->cat;
    lg_close(g);
}


/* ------------------------------------------------ autres écrans d'origine (Legacy) : 0x35F21(n) avec n ≠ 1..4
   Fiche 0xB762D + n × 0x15 : liste des gabarits (fin 0xFD), relue ici. 0 banque (0x82), 6 visiteur (0x9A 0xA1 0x89),
   7..10 employé (0x8A + 0x8C nettoyeur / 0x8E artiste / 0x8D mécanicien / 0x8F garde), 0xC boutique (0x90),
   0xD attraction (0x91), 0xE / 0xF / 0x10 listes (0x92 + 0x93 / 0x94 / 0x95), 0x11 stand de jeu (0x96),
   0x13 état des visiteurs (0x99), 0x15 toilettes (0x9C). Le gabarit 0x9A laisse un trou (22..560 × 72..240)
   où le jeu montre le parc autour de l'objet : ici la vue du parc elle-même, centrée sur l'objet. */
typedef struct { int lay, t, x0, y0, x1, y1, pa; } LgEl;



static void lg_center(Game *g, int i)
{
    const Obj *o = &g->w.o[i];
    int tx = o->x >> 8, ty = o->y >> 8;
    if (o->cls == CL_RIDE || o->cls == CL_SHOP || o->cls == CL_TOILET) { tx = o->ax; ty = o->ay; }
    int hx = (lsx(22) + lsx(560)) / (2 * lg_vs(g)), hy = (lsy(72) + lsy(240)) / (2 * lg_vs(g));   /* centre du trou, en pixels du parc (× 2 à l'écran, × 1 en SVGA) */
    if (!g->lg_obj || !(g->lg_scr & 0x100)) { hx = world_w / 2; hy = world_h / 2; }
    g->w.camx = (int16_t)(tx * 24 + ty * 8 + 12 - hx);
    g->w.camy = (int16_t)(ty * 16 + 8 - hy);
}

static void lg_open(Game *g, int n, int obj)
{
    if (obj && !(g->lg_scr & 0x100 && g->lg_obj)) { g->lg_camx = g->w.camx; g->lg_camy = g->w.camy; }
    if (!obj && g->lg_scr & 0x100 && g->lg_obj) { g->w.camx = (int16_t)g->lg_camx; g->w.camy = (int16_t)g->lg_camy; }
    if (n >= 0xE && n <= 0x10 && (g->lg_scr & 0xFF) != n) { g->lg_row = 0; g->lg_top = 0; if (!g->lg_sort) g->lg_sort = 1; }
    g->lg_scr = 0x100 | n; g->lg_obj = obj;
    if (obj && g->w.o[obj].cls == CL_STAFF) g->lg_save = g->w.o[obj].salary;
}

static void lg_shut(Game *g, int keep_cam)
{
    if (g->lg_scr & 0x100 && g->lg_obj && !keep_cam) { g->w.camx = (int16_t)g->lg_camx; g->w.camy = (int16_t)g->lg_camy; }
    g->lg_scr = 0; g->lg_obj = 0; g->legacy_sel = -1;
}

/* écran de l'objet cliqué (0x15FBD cas 0x0C… / 0x1E43A) */
static void lg_open_obj(Game *g, int i)
{
    const Obj *o = &g->w.o[i];
    int n = -1;
    switch (o->cls) {
    case CL_RIDE: n = 0xD; break;
    case CL_SHOP: n = g->rules.shop[o->model].cat == 8 ? 0x11 : 0xC; break;
    case CL_TOILET: n = 0x15; break;
    case CL_PEEP: n = 6; break;
    case CL_STAFF: { int c = g->rules.staff[o->type].cat; n = c == SC_CLEANER ? 7 : c == SC_ARTIST ? 8 : c == SC_MECHANIC ? 9 : 10; break; }
    }
    if (n >= 0) lg_open(g, n, i);
}


#include "legacy_fb.inc"

static void lg_shut(Game *g, int keep_cam);
static void lg_open(Game *g, int n, int obj);
static int lg_screen_fb(Game *g, int n)                 /* écrans déjà dessinés comme l'original ; 0 = pas encore porté */
{
    World *w = &g->w; Park *p = &w->park; int code;
    int info = n == 6 || (n >= 7 && n <= 10) || n == 0xC || n == 0xD || n == 0x11 || n == 0x15;
    int list = n >= 0xE && n <= 0x10;
    if (n != 0 && n != 0x12 && n != 0x13 && n != 0x40 && n != 0x41 && n != 0x44 && n != 0x4E && n != 0x52 && !info && !list) return 0;
    lf_begin(g);
    if (n == 0x52) {                                    /* entrepôt (0x79A04) ; retour à l'écran d'avant (0xB9ED8) : les visiteurs */
        LBn = 0;
        if (lf_stock_room(g)) lg_open(g, 0x13, 0);
        lf_present(g, &STPAL);
        ui_block(&g->ui, 0, 0, UI_W, UI_H);
        return 1;
    }
    if (n == 0x4E) {                                    /* recherche (0x51780) ; retour à l'écran d'avant (0xD660E) : les visiteurs */
        LBn = 0;
        if (lf_research(g)) lg_open(g, 0x13, 0);
        lf_present(g, &RESPAL);
        ui_block(&g->ui, 0, 0, UI_W, UI_H);
        return 1;
    }
    if (n == 0x44) {                                    /* bourse (0x4B56C) ; on revient à l'écran d'avant (0xB9EDB) : la banque */
        LBn = 0;
        if (lf_stock(g)) { lf_stock_close(g); lg_open(g, 0, 0); }
        lf_present(g, &g->pal);
        ui_block(&g->ui, 0, 0, UI_W, UI_H);
        return 1;
    }
    if (n == 0x12) {                                    /* nouveauté (0x3A8EF) */
        code = lf_newitem(g, g->lg_newk, g->lg_newm);
        lf_panel(g, 0);
        if (code == 3 || code == 4) lg_shut(g, 0);
        lf_present(g, &g->pal);
        ui_block(&g->ui, 0, 0, UI_W, UI_H);
        return 1;
    }
    if (n == 0x41) {                                    /* livre de comptes (écran 0x40 d'origine) */
        LBn = 0; Palette *pal = &g->pal;
        if (lf_ledger(g, &pal)) lg_open(g, 0, 0);       /* retour à l'écran d'avant (0xD660E) : la banque */
        lf_present(g, pal);
        ui_block(&g->ui, 0, 0, UI_W, UI_H);
        return 1;
    }
    if (n == 0x40) {                                    /* carte (0x3F975) */
        LBn = 0;
        if (lf_map(g)) { g->lg_scr = 0; g->legacy_sel = -1; }
        lf_panel(g, 0);
        lf_present(g, &g->pal);
        ui_block(&g->ui, 0, 0, UI_W, UI_H);
        return 1;
    }
    if (n == 0x13) {
        code = lf_visitors(g);
        lf_panel(g, 0);
        if (code == 3 || code == 4) lg_shut(g, 0);
        else if (code == 36) { lg_open(g, 0x4E, 0); lf_res_open(g); }   /* '$' : 0xD3828 = 0x515A0 */
        else if (code == 35) { lg_open(g, 0x52, 0); lf_sto_open(g); }   /* '#' : 0xD3828 = 0x798D7 */
        lf_present(g, &g->pal);
        ui_block(&g->ui, 0, 0, UI_W, UI_H);
        return 1;
    }
    if (list) {
        code = lf_list(g, n);
        lf_panel(g, 0);
        int oi = g->lg_row >= 0 && g->lg_row < LRn ? LR[g->lg_row].obj : 0;
        switch (code) {
        case 11: if (oi) { LRscr = -1; lg_shut(g, 0); g->lg_back = n; lg_open_obj(g, oi); } break;   /* fiche de la ligne */
        case 14: if (oi) { LRscr = -1; lg_shut(g, 1); g->lg_selobj = oi; lg_center(g, oi); } break;
        case 25: case 26: case 27: lg_open(g, 0xE + code - 25, 0); break;
        case 3: case 4: LRscr = -1; lg_shut(g, 0); break;
        }
        lf_present(g, &g->pal);
        ui_block(&g->ui, 0, 0, UI_W, UI_H);
        return 1;
    }
    if (info) {
        int oi = g->lg_obj; Obj *o = &w->o[oi];
        if (!oi || o->cls == CL_FREE || (n == 6 && (o->cls != CL_PEEP || o->state == 0x1C))) { lg_shut(g, 0); return 1; }   /* 0x3854C : parti → fermé */
        int tx = o->x >> 8, ty = o->y >> 8;
        if (o->cls == CL_RIDE || o->cls == CL_SHOP || o->cls == CL_TOILET) { tx = o->ax; ty = o->ay; }
        w->camx = (int16_t)(tx * 24 + ty * 8 + 12 - (22 + 560) / 4); w->camy = (int16_t)(ty * 16 + 8 - (72 + 240) / 4);
        int rn = RN_on;
        if (rn) lmpress = 0;                             /* 0x793B1 est modal : la fiche ne répond plus */
        code = lf_info(g, n, oi);
        lf_panel(g, 0);
        if (rn) {
            code = 0;
            int k = lf_rename(g);
            if (k == 1) lf_rn_store(g);
            if (k) RN_on = 0;
        } else if (n != 6 && lf_title_hit(g)) {          /* 0x3854C : clic sur le titre (pas pour un visiteur, écran 0x42) */
            int kind = n == 0xD ? 0 : (n == 0xC || n == 0x11) ? 1 : n == 0x15 ? 3 : 2, m = kind == 2 ? o->type : o->model;
            lf_rn_start(g, kind, m);
        }
        int md = o->model, ty2 = o->type;
        switch (code) {                                  /* 0x3B76E */
        case 19:
            if (n == 0xD && o->seats > 1) o->seats--;
            else if ((n == 0xC || n == 0x11) && w->s_price[md] > 0) w->s_price[md]--;
            else if (n >= 7 && n <= 10 && g->rules.staff[ty2].salary + 1 < o->salary) o->salary -= 2;
            break;
        case 20:
            if (n == 0xD && o->seats < w->r_seats[md]) o->seats++;
            else if ((n == 0xC || n == 0x11) && w->s_price[md] < 0x3E6) w->s_price[md]++;
            else if (n >= 7 && n <= 10) o->salary = (int16_t)(o->salary < 5999 ? o->salary + 2 : 6000);
            break;
        case 28: if (w->s_chance[md] > 1) w->s_chance[md]--; break;
        case 29: if (w->s_chance[md] < 100) w->s_chance[md]++; break;
        case 30: if (w->s_value[md] > 400) w->s_value[md] -= 400; else w->s_value[md] = 0; break;
        case 31: if (w->s_value[md] < 4000) w->s_value[md] += 400; break;
        case 33: if (w->s_seas[md] > 0) w->s_seas[md]--; break;
        case 34: if (w->s_seas[md] < 4) w->s_seas[md]++; break;
        case 10: fire_staff(&g->sim, oi); lg_shut(g, 0); break;
        case 14:                                                     /* 0x3C086 : fiche d'attraction (écran 0x14) → son film */
            lg_shut(g, 1); lg_center(g, oi);
            if (oi > 0 && g->w.o[oi].cls == CL_RIDE) movie_start(g, 2, g->w.o[oi].model, oi);
            break;
        case 25: case 26: case 27: lg_shut(g, 0); lg_open(g, 0xE + code - 25, 0); break;
        case 32: lg_shut(g, 0); g->cat = CAT_PATHS; select_tool(g, TOOL_ITEM, game_find_def(g, ITEM_QUEUE, 0)); break;   /* outil 0x0B : file depuis l'entrée */
        case 4: if (n >= 7 && n <= 10) o->salary = (int16_t)g->lg_save; lg_shut(g, 0); break;   /* annuler : +0x9A ← +0x1C */
        case 3: lg_shut(g, 0); break;
        }
        lf_present(g, &g->pal);
        ui_block(&g->ui, 0, 0, UI_W, UI_H);
        return 1;
    }
    code = lf_bank(g);
    lf_panel(g, 0);
    switch (code) {                                     /* 0x3B76E */
    case 21: econ_repay(&g->sim); break;
    case 22: econ_borrow(&g->sim); break;
    case 19: p->entry_price = (int16_t)(p->entry_price < 3 ? 0 : p->entry_price - 2); break;
    case 20: p->entry_price = (int16_t)(p->entry_price < 0x7CE ? p->entry_price + 2 : 2000); break;
    case 8: lg_open(g, 0x44, 0); lf_stock_open(g); break;   /* 0x4B11E : bourse */
    case 9: lg_open(g, 0x41, 0); break;                /* 0x77A55 : livre de comptes */
    case 3: case 4: lg_shut(g, 0); break;
    }
    lf_present(g, &g->pal);
    ui_block(&g->ui, 0, 0, UI_W, UI_H);
    return 1;
}

void game_lg_vinit(Game *g) { lf_visitors_init(g); }
void game_lg_sinit(Game *g) { lf_stock_open(g); }
void game_lg_rinit(Game *g) { lf_res_open(g); }
void game_lg_stinit(Game *g) { lf_sto_open(g); }
void game_test_qw(Game *g, int k, int *x, int *y, int *n) { if (k < 0) { for (int i = 0; i < 5; i++) if (QW[i].st != 2) qw_close(i); return; } if (QW[k].st == 2) qw_open(g, k); *x = QW[k].x; *y = QW[k].y; *n = QW[k].n; }   /* pour les essais */
void game_test_win(Game *g, int kind) { win_toggle(g, kind); }   /* pour les essais */
int game_test_slot(Game *g, int k, int save) { char p[600]; slot_path(g, k, p, sizeof p); return save ? save_write(g, p) : load_from(g, p); }
int game_test_pince(Game *g, int i, int phase, int x, int y)   /* pour les essais : 0 prendre, 1 poser, 2 annuler */
{
    if (phase == 0) { int r = pince_take(g, i); if (r && g->legacy) g->lg_tool = 0x13; return r; }
    if (phase == 1) return pince_drop(g, x, y);
    pince_release(g, 1); return 1;
}   /* pour les essais */

/* écrans d'achat d'origine (0x35F21(1..4), mise à jour 0x370EC, boutons 0x3B76E) */
static void lg_buy_fb(Game *g)
{
    LgItem it[64]; int n = lg_items(g, it, 64);
    if (g->lg_cur >= n) g->lg_cur = n - 1;
    if (g->lg_cur < 0) g->lg_cur = 0;
    lf_begin(g);
    int code = lf_buy(g, g->lg_scr, it, n);
    lf_panel(g, 0);
    if (code == 23 && n) {                                /* case du carrousel : celle sous la souris */
        const uint8_t *e = lf_layout(g, 0x83);
        for (int s = 0; s < 5 && e; s++) { LfEl b; lf_el(e + s * 11, &b); int k = g->lg_cur - 2 + s;
            if (lmx >= b.x0 && lmx < b.x1 && lmy >= b.y0 && lmy < b.y1 && k >= 0 && k < n) { lg_choose(g, &it[k], 0); break; } }
    }
    switch (code) {
    case 15: g->lg_cur = 0; break;
    case 16: if (g->lg_cur > 0) g->lg_cur--; break;
    case 17: if (g->lg_cur < n - 1) g->lg_cur++; break;
    case 18: g->lg_cur = n - 1; break;
    case 3: if (n) lg_choose(g, &it[g->lg_cur], 0); else lg_close(g); break;
    case 2: if (n) lg_choose(g, &it[g->lg_cur], 1); break;
    case 4: lg_close(g); g->tool = TOOL_NONE; break;
    case 25: case 26: case 27: lg_close(g); lg_open(g, 0xE + code - 25, 0); break;
    }
    lf_present(g, &g->pal);
    ui_block(&g->ui, 0, 0, UI_W, UI_H);
}

/* écran ouvert (achat, banque, carte, visiteurs, listes, fiches…) : un clic gauche sur une icône 4..13 du panneau
   ferme l'écran et fait ce que fait l'icône ; l'icône de l'écran ouvert le ferme seulement. Pas pour les écrans
   sans panneau (livre de comptes, bourse, recherche, entrepôt). */
static int lg_bar_switch(Game *g)
{
    int scr = g->lg_scr, n = scr & 0xFF;
    if (!g->ui.pressed || RN_on) return 0;
    if ((scr & 0x100) && (n == 0x41 || n == 0x44 || n == 0x4E || n == 0x52)) return 0;
    lf_geom(g);
    int mx = (int)((g->ui.mx - LFX) / LFS), my = (int)((g->ui.my - LFY) / LFS);
    for (int e = 4; e <= 13; e++) {
        LfPE q = lf_pe(g, e);
        if (!(mx >= q.x0 && mx < q.x1 && my >= q.y0 - 4 && my < q.y1)) continue;
        g->ui.pressed = 0; g->ui.clicks++;
        int same = (!(scr & 0x100) && ((e == 6 && n == 1) || (e == 7 && n == 2) || (e == 8 && n == 4) || (e == 9 && n == 3)))
                || ((scr & 0x100) && ((e == 10 && n == 0x40) || (e == 12 && n == 0x13) || (e == 13 && n == 0)));
        lf_leave(g);
        if (scr & 0x100) lg_shut(g, 0); else lg_close(g);
        if (!same) { g->legacy_sel = -1; lg_click(g, e); }
        return 1;
    }
    return 0;
}

/* clics du panneau : gauche 0x15FBD, droit 0x1788D (entrée e) */
static void lg_panel_input(Game *g)
{
    World *w = &g->w; Sim *s = &g->sim;
    if (!lmpress && !lmrpress) return;
    for (int e = 4; e <= 28; e++) {
        LfPE q = lf_pe(g, e);
        int y0 = e <= 15 ? q.y0 - 4 : q.y0;
        if (!(lmx >= q.x0 && lmx < q.x1 && lmy >= y0 && lmy < q.y1)) continue;
        if (e == 14 || e == 15) continue;
        int L = lmpress, sel = g->lg_selobj > 0 && w->o[g->lg_selobj].cls != CL_FREE ? g->lg_selobj : 0;
        Obj *o = sel ? &w->o[sel] : NULL;
        int ride = o && o->cls == CL_RIDE, m = o ? o->model : 0;
        g->ui.pressed = 0; g->ui.rpressed = 0; lmpress = lmrpress = 0; g->ui.clicks++;
        if (e <= 13) {
            if (L) { lg_click(g, e); return; }
            if (e == 4 || (e >= 6 && e <= 9)) {                 /* 0x1788D : liste rapide (fenêtre 0, 1, 2, 3, 4) */
                int k = e == 4 ? 0 : e - 5;
                if (QW[k].st == 2) qw_open(g, k); else qw_front(g, k);
                if (e == 6) g->w.track_orient = 2;                 /* B+0x680 = 2 */
                return;
            }
            if (e == 10) lg_open(g, 0x40, 0);                  /* écran 0x0B : la carte */
            else if (e == 11) { g->tool = TOOL_NONE; g->w.placing = 0; g->w.place_step = 0; pince_release(g, 1); g->lg_tool = 8; }   /* 0x17BA7 : outil 8 */
            else if (e == 12) { lg_open(g, 0x13, 0); lf_visitors_init(g); }
            else if (e == 13) lg_open(g, 0x41, 0);             /* 0x77A55 : livre de comptes */
            return;
        }
        if (e >= 16 && e <= 21 && !o) return;
        if (o && o->cls == CL_STAFF && e >= 16 && e <= 21) {   /* employé choisi (0x15FBD cas 0x0C..0x11 ; clic droit : rien) */
            int cln = g->rules.staff[o->type].init == 0x16;
            if (!L) return;
            switch (e) {
            case 16: if (cln) staff_designate(s, sel); break;                         /* 0x64387(0x10) */
            case 17: if (cln) staff_route_clear(s, sel); break;                       /* 0x64387(0x11) */
            case 21: if (cln) staff_route_edit(s, sel); break;                        /* 0x64387(0x15) : outil 0x14 */
            case 19: if (o->state == S_MEC_IDLE) { g->lg_tool = 0x15; g->send_staff = sel; } break;   /* outil 0x15 : envoyer */
            case 20: if (pince_take(g, sel)) g->lg_tool = 0x13; break;                /* outil 0x13 : la pince */
            }
            return;
        }
        switch (e) {
        case 16:                                               /* places : ± max / 10 (1 si max < 10) */
            if (ride) { int mx = w->r_seats[m], st = mx < 10 ? 1 : mx / 10;
                if (L) { if (o->seats < mx) o->seats += (int16_t)st; if (o->seats > mx) o->seats = (int16_t)mx; }
                else if (o->seats) o->seats -= (int16_t)st; }
            break;
        case 17:                                               /* durée : ± durée max / 8 */
            if (ride) { int st = w->r_dur[m] >> 3;
                if (L) { if (o->ride_time < w->r_dur[m]) o->ride_time += (int16_t)st; }
                else if (o->ride_time > 0) o->ride_time -= (int16_t)st; }
            break;
        case 18:
            if (L) { g->lg_back = 0; lg_open_obj(g, sel); }   /* cas 0x0E : l'écran de l'objet */
            else lg_center(g, sel);                            /* 0x1788D(0x12) : la vue sur l'objet */
            break;
        case 19: if (L && ride) ride_call_mechanic(s, sel); break;   /* cas 0x0F : 0x3302A */
        case 20:                                               /* cas 0x10 : ouvrir / fermer */
            if (L && ride) {
                if (g->rules.ride[m].mode == 6) { if (o->open == 1) coaster_close(s, sel); else coaster_open(s, sel); }
                else if (o->open == 1) { ride_evacuate(s, sel); o->open = 0; } else if (o->open == 0) o->open = 1;
            }
            break;
        case 21:                                               /* vitesse +0x13 de 0 à 6 */
            if (ride) { if (L) { if (o->delay > 0) o->delay--; } else if (o->delay < 6) o->delay++; }
            break;
        case 22: {                                             /* cas 0x12 : nouveautés de la recherche */
            int n = 0;
            for (int k = 0; k < g->rules.nride; k++) if (w->r_avail[k] & 2 && ++n == 1) { g->lg_newk = 4; g->lg_newm = k; lg_open(g, 0x12, 0); }
            for (int k = 0; k < g->rules.nshop; k++) if (w->s_avail[k] & 2 && ++n == 1) { g->lg_newk = 10; g->lg_newm = k; lg_open(g, 0x12, 0); }
            if (n < 2) w->new_item = 0;
            break;
        }
        case 23: case 24: case 25: case 26: {                 /* employé suivant de ce genre (+0x63D), vue sur lui */
            static const int INIT[4] = { 2, 8, 0x34, 0x16 };
            for (int k = 1; k <= MAX_OBJ; k++) {
                int i = (g->lg_staffcyc + k) % MAX_OBJ;
                if (i > 0 && w->o[i].cls == CL_STAFF && g->rules.staff[w->o[i].type].init == INIT[e - 23]) {
                    g->lg_staffcyc = i; g->lg_selobj = i; lg_center(g, i); break;
                }
            }
            break;
        }
        }
        return;
    }
}

/* vue du parc d'origine : le parc au-dessus, le panneau 0x4DE1A / 0x4E359 en bas */
/* 0x205D7 : sur une case non interdite, une attraction (classe 4), son guichet (6) ou une boutique (10) ne se démolit
   pas tout de suite : écran 0x4A, boîte de confirmation 0x78B7E. Renvoie l'objet à confirmer, ou 0. */
static int dem_target(Game *g, int x, int y)
{
    if (!in_map(x, y) || (g->w.map[y][x].flags & TF_FORBID)) return 0;
    int b = g->w.map[y][x].bld;
    if (b <= 0) return 0;
    if (g->w.o[b].cls == CL_DOOR) b = g->w.o[b].link;
    return b > 0 && (g->w.o[b].cls == CL_RIDE || g->w.o[b].cls == CL_SHOP) ? b : 0;
}
static int bulldoze_ask(Game *g, int x, int y)                   /* 1 : boîte ouverte ou déjà ouverte */
{
    int b = dem_target(g, x, y);
    if (!b) return 0;
    if (!g->dem_obj) { g->dem_obj = b; g->painting = 0; }
    return 1;
}
/* 0x78B7E : titre = nom du modèle ; texte LANG 283 « … QUI VOUS A COUTE %d » (prix du modèle, fiche vivante +0xA2 /
   boutique 0xD3CAB), remplacé par LANG 284 (« moins d'un mois, ne coûtera rien ») si le chantier n'est pas payé (+0x38) */
static void dem_texts(Game *g, int o, char *title, size_t tn, char *body, size_t bn)
{
    const Obj *b = &g->w.o[o];
    int shop = b->cls == CL_SHOP, cost = shop ? g->w.s_cost[b->model] : g->w.r_cost[b->model];
    snprintf(title, tn, "%s", mdl_name(g, shop ? 1 : 0, b->model));
    if (b->owed) snprintf(body, bn, "%s", lang(g, 284));
    else { char f[160]; snprintf(f, sizeof f, "%s", lang(g, 283)); char *p = strstr(f, "%d");
           if (p) { *p = 0; snprintf(body, bn, "%s%d%s", f, cost, p + 2); } else snprintf(body, bn, "%s", f); }
}
static void dem_apply(Game *g, int yes)
{
    int o = g->dem_obj; g->dem_obj = 0;
    if (yes && o > 0 && (g->w.o[o].cls == CL_RIDE || g->w.o[o].cls == CL_SHOP)) {
        if (g->selected == o) g->selected = 0;
        if (g->lg_selobj == o) g->lg_selobj = 0;
        demolish(&g->sim, o);                                    /* 0x31748 attraction / 0x35C4A boutique */
    }
}
static void ui_window(Game *g, int id, int *x, int *y, int w, int h, const char *title, int *close);
static void ui_demolish_window(Game *g)                         /* thème OpenTP */
{
    g->click_snd = 0x1A;   /* 0x78F89 : BUTTON3 */
    Ui *u = &g->ui;
    if (g->dem_obj <= 0 || (g->w.o[g->dem_obj].cls != CL_RIDE && g->w.o[g->dem_obj].cls != CL_SHOP)) { g->dem_obj = 0; return; }
    char title[64], body[200]; dem_texts(g, g->dem_obj, title, sizeof title, body, sizeof body);
    ui_block(u, 0, 0, UI_W, UI_H);
    ui_rect(u, 0, 0, UI_W, UI_H, 0, 0x50000000u);
    int w = 520, h = 230, x = (UI_W - w) / 2, y = (UI_H - h) / 2, close = 0;
    ui_window(g, 18, &x, &y, w, h, T("Démolir"), &close);
    char t2[80]; nice_name(t2, sizeof t2, title);
    ui_text(u, x + w / 2, y + 48, 17, FONT_BOLD, COL_TEXT, ALIGN_CENTER, "%s", t2);
    char b2[200]; nice_name(b2, sizeof b2, body);
    text_wrap(u, x + 28, y + 82, w - 56, 15, FONT_REGULAR, COL_TEXT, b2);
    if (ui_button(u, x + 28, y + h - 54, 150, 36, T("Démolir"), 15, 1)) dem_apply(g, 1);
    else if (ui_button(u, x + w - 178, y + h - 54, 150, 36, T("Annuler"), 15, 0) || close) dem_apply(g, 0);
}

/* 0x149A4 : les fonctions de pose sont appelées en essai (dernier argument 0) ; ici la pose est faite sur le monde,
   puis le monde est remis tel quel. Renvoie 1 si la case accepte l'objet. */
static int lg_try(Game *g, int tool, int x, int y)
{
    static World bak; Sim *s = &g->sim;
    memcpy(&bak, &g->w, sizeof bak); int sn = s->sfx_n, r = 0;
    switch (tool) {
    case 1: r = place_fence(s, g->defs[g->tool_def].model, x, y); break;
    case 2: r = place_path(s, x, y); break;
    case 3: r = place_queue(s, x, y); break;
    case 4: r = place_water(s, x, y); break;
    }
    memcpy(&g->w, &bak, sizeof bak); s->sfx_n = sn;
    return r > 0;
}
static void lg_main_view(Game *g)
{
    lf_begin(g);
    lf_world(0, 0, 640, 480 - 0x2C);
    if (g->pince > 0) mouse_world(g, &PINCE_WX, &PINCE_WY);      /* l'employé tenu est dessiné avec le parc, sous la souris */
    lf_panel(g, 1);
    if (MB_bar < 0 && !g->dem_obj) {                              /* 0x149A4 : aide de la souris → 0xD661E (règle 12) */
        static const uint8_t ZH[22] = { [4] = 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 0, 0, 0x11, 0x12, 0x13, 0x17, 0x19, 0x1B };
        int help = 0, inpanel = 0;
        for (int e = 4; e <= 21; e++) {                           /* 0x14685 : toutes les zones 4..21 de 0xB93C3 sont vues, la
                                                                     dernière touchée l'emporte (14 et 15, drapeau 0 : pas d'appel) */
            LfPE q = lf_pe(g, e);
            int y0 = e <= 15 ? q.y0 - 4 : q.y0;
            if (lmx >= q.x0 && lmx < q.x1 && lmy >= y0 && lmy < q.y1) { inpanel = 1; if (ZH[e]) help = ZH[e]; }
        }
        if (!inpanel && lmy >= 0 && lmy < 480 - 0x2C && in_map(g->hover_tx, g->hover_ty)) {   /* zone 0x1D : la vue, selon l'outil 0xD6670 */
            int x = g->hover_tx, y = g->hover_ty, pr = g->rules.props[tile_at(&g->sim, x, y)->type];
            if (g->tool == TOOL_ITEM && g->tool_def >= 0) {
                int k = g->defs[g->tool_def].kind;
                if (k == ITEM_FENCE) help = lg_try(g, 1, x, y) ? 5 : !(pr & 1) ? 6 : 0;          /* outil 1 : 0x287D8 */
                else if (k == ITEM_PATH) help = lg_try(g, 2, x, y) ? 1 : !(pr & 2) ? 2 : 0;      /* outil 2 : 0x28943 */
                else if (k == ITEM_QUEUE) help = lg_try(g, 3, x, y) ? 3 : !(pr & 8) ? 4 : 0;     /* outil 3 : 0x28E5A */
            } else if (g->tool == TOOL_TRACK && g->track_model >= 0) {
                int md = g->rules.ride[g->track_model].mode;
                if (md == 4) help = lg_try(g, 4, x, y) ? 0x20 : !(pr & 0x40) ? 0x21 : 0;      /* outil 4 : 0x29340 */
                else if (md == 6) help = track_at(&g->sim, x, y) ? 0x1D : 0x1C;             /* outil 9 : 0x439DC (pièce de voie sur la case) */
            }
        }
        if (help) g->sim.adv_help = help;
    }
    if (g->adv_bubble > 0 && !g->paused) g->adv_bubble--;
    if (g->tut < 1 && !g->lg_adv_off) lf_advisor(g, g->adv_bubble > 0 && g->adv_hn ? g->adv_hist[0] : NULL);   /* 0x5E2C5 */
    if (g->dem_obj) {                                             /* écran 0x4A : la boîte 0x78F89 prend tous les clics */
        int k = lf_demolish(g);
        if (k) dem_apply(g, k == 1);
        g->ui.pressed = g->ui.rpressed = 0; lmrpress = 0;
    } else if (lf_menubar_input(g)) { }                           /* 0x4FD85 : barre de menus */
    else if (qw_input(g)) { lmpress = lmrpress = 0; g->ui.pressed = g->ui.rpressed = 0; }   /* 0x6B9CB : une fenêtre prend le clic */
    else lg_panel_input(g);
    qw_draw(g);                                                   /* 0x6BF89, après la météo */
    lf_menubar_draw(g);                                           /* 0x50651 */
    lf_present(g, &g->pal);
    ui_block(&g->ui, 0, LFY + (int)((480 - 0x2C) * LFS), UI_W, UI_H);   /* le panneau ne laisse pas passer les clics */
}

static void ui_legacy_screen(Game *g)
{
    if (lg_screen_fb(g, g->lg_scr & 0xFF)) return;
    lg_shut(g, 0);                                     /* tous les écrans d'origine passent par lg_screen_fb */
}

static void ui_build_panel(Game *g)
{
    Ui *u = &g->ui;
    Park *p = &g->w.park;
    int bh = g->build_min && !g->legacy ? BUILD_MIN_H : BOTTOM_H;
    int y0 = UI_H - bh - (g->legacy ? 44 * 2 : 0), px = 6, pw = UI_W - 12, ph = bh - 6;
    int ty = y0 + ui_palette(u, px, y0, pw, ph, T("Construction"));   /* palette flottante Platinum */
    {   /* bouton replier / déplier (remake), à droite de la barre de titre ; Tab fait de même */
        int bw2 = 26, bx2 = px + pw - bw2 - 4, by2 = y0 + 2, bhh = ty - y0 - 4;
        int hov = ui_hover(u, bx2, by2, bw2, bhh);
        uint32_t ink = ui_tc(TC_TITLETEXT);
        if (hov) ui_rect(u, bx2, by2, bw2, bhh, 3, 0x40FFFFFFu);
        int cx2 = bx2 + bw2 / 2, cy2 = by2 + bhh / 2;
        for (int k = 0; k < 5; k++) {                       /* chevron : vers le bas pour replier, vers le haut pour déplier */
            int row = g->build_min ? cy2 - 2 + k : cy2 + 2 - k;
            ui_rect(u, cx2 - 1 - k, row, 2 + 2 * k, 1, 0, ink);
        }
        if (hov && u->pressed) { ui_take(u); g->build_min = !g->build_min; settings_save(g); }
    }
    if (g->build_min && !g->legacy) return;
    static const char *CATS[CAT__COUNT] = { "Attractions", "Boutiques", "Allées & équipements", "Personnel", "Démolir" };
    int x = px + 12, tabh = 24, ly = ty + 4 + tabh;              /* onglets, puis le panneau qu'ils ouvrent */
    /* zone de liste blanche (creusée), dessinée avant les onglets : l'onglet choisi s'y raccorde */
    int lx = px + 8, lw = pw - 16, lh = y0 + ph - 8 - ly;
    ui_frame(u, lx, ly, lw, lh, 1, 0xFFFFFFFFu);
    ui_tab_face = 0xFFFFFFFFu;
    if (g->cat == CAT_BULLDOZE) g->cat = CAT_RIDES;         /* plus d'onglet Démolir : clic droit (1994) ou gomme (clic moderne) */
    for (int i = 0; i < CAT_BULLDOZE; i++) {
        int w = ui_text_width(u, CATS[i], 14, FONT_BOLD) + 26;
        if (g->tut_tab == i && g->cat != i) tut_halo(g, x, ty + 4, w, tabh);
        if (ui_tab(u, x, ty + 4, w, tabh, CATS[i], 14, g->cat == i)) {
            g->cat = i; g->scroll = 0;
            if (i == CAT_BULLDOZE) select_tool(g, TOOL_BULLDOZE, 0);
            else if (g->tool == TOOL_BULLDOZE) g->tool = TOOL_NONE;
        }
        x += w + 2;
    }
    ui_tab_face = 0;
    if (g->tool == TOOL_DOOR)
        ui_text(u, px + pw - 14, ty + 8, 14, FONT_BOLD, COL_TEXT, ALIGN_RIGHT, g->w.place_step == 1 ? T("Cliquez au bord de l'attraction : entrée") : T("Cliquez au bord de l'attraction : sortie"));
    else if (g->tool == TOOL_ITEM && g->tool_def >= 0 && g->defs[g->tool_def].kind == ITEM_RIDE
             && (g->rules.ride[g->defs[g->tool_def].model].mode == 4 || g->rules.ride[g->defs[g->tool_def].model].mode == 6 || g->rules.ride[g->defs[g->tool_def].model].mode == 28))
        ui_text(u, px + pw - 14, ty + 8, 14, FONT_REGULAR, 0xFF444444u, ALIGN_RIGHT, T("Station : clic droit pour la tourner"));
    else if (g->tool == TOOL_TRACK)
        ui_text(u, px + pw - 14, ty + 8, 14, FONT_REGULAR, 0xFF444444u, ALIGN_RIGHT,
                g->rules.ride[g->track_model].mode == 6 ? T("Voie : glisser depuis un bout libre ; clic gauche sur une pièce = monter, droit = descendre") : T("Glisser pour creuser ; « Circuit » à nouveau pour finir"));
    else if (g->tool != TOOL_NONE)
        ui_text(u, px + pw - 14, ty + 8, 14, FONT_REGULAR, 0xFF444444u, ALIGN_RIGHT, "%s", g->rclick_destroy ? T("? : terminer l'outil ; clic droit : démolir") : T("Clic droit : annuler"));
    int listh = lh - 4 - 16, cy = ly + 2 + (listh - 92) / 2, cx = lx + 6 - g->scroll, total = 0, tip = -1, tipx = 0;
    for (int i = 0; i < g->ndefs; i++) {
        const ItemDef *d = &g->defs[i];
        if (d->cat != g->cat || !def_available(g, d)) continue;
        int cost = def_cost(g, d);
        if (g->tut_card == i && !(g->tool == TOOL_ITEM && g->tool_def == i)) {   /* didacticiel : la vignette à choisir, rendue visible */
            if (cx < lx) g->scroll -= lx - cx + 8; else if (cx + 124 > lx + lw) g->scroll += cx + 124 - lx - lw + 8;
            if (cx > lx - 130 && cx < lx + lw) tut_halo(g, cx, cy, 124, 92);
        }
        if (cx > lx - 130 && cx < lx + lw) {                     /* seulement les vignettes visibles */
            /* 0x3B76E, écran 0x36 : action 1 = poser la station / le bâtiment (outil 5) ; action 2 = le circuit :
               outil 10 (voie) pour le mode 6, sinon l'outil proposé +0xB5 (4 rivière, 16 circuit auto) */
            int md = d->kind == ITEM_RIDE ? g->rules.ride[d->model].mode : 0, circ = md == 4 || md == 6 || md == 28;
            int bxc = cx + 124 - 62, byc = cy + 2, hitc = 0;
            int on_c = circ && g->tool == TOOL_TRACK && g->track_model == d->model;
            if (circ && ui_hover(u, bxc, byc, 60, 20) && u->pressed) { hitc = 1; u->pressed = 0; }
            if (!g->legacy && ui_hover(u, cx, cy, 124, 92) && cx >= lx && cx + 124 <= lx + lw) { tip = i; tipx = cx; }
            if (card(g, cx, cy, d->image, d->name, cost, d->kind == ITEM_STAFF ? T(" / mois") : "",
                     g->tool == TOOL_ITEM && g->tool_def == i, p->money - p->committed >= cost)) {
                if (p->money - p->committed >= cost) select_tool(g, TOOL_ITEM, i);
                else toast(g, T("Pas assez d'argent"));
            }
            if (circ) {
                ui_bevel_button(u, bxc, byc, 60, 20, T("Circuit"), 12, on_c);
                if (hitc) {
                    if (on_c) g->tool = TOOL_NONE;
                    else {
                        g->tool = TOOL_TRACK; g->track_model = d->model; g->track_ride = 0;
                        toast(g, md == 6 ? lang_nice(g, 0, 485) : md == 4 ? T("Creusez la rivière en glissant (bouton gauche) ; fermez la boucle, puis posez la station contre elle")
                                                                         : T("Tracez la piste en glissant (bouton gauche) ; fermez la boucle, puis posez la station contre elle"));
                    }
                }
            }
        }
        cx += 128; total += 128;
    }
    if (tip >= 0) {   /* infobulle de la vignette survolée (remake) : caractéristiques utiles avant d'acheter */
        const ItemDef *d = &g->defs[tip];
        char l1[96] = "", l2[96] = "";
        if (d->kind == ITEM_RIDE) {
            const RideModel *m = &g->rules.ride[d->model];
            const World *w = &g->w;
            snprintf(l1, sizeof l1, T("Excitation %d · Places %d · Fiabilité %d"), w->r_excite[d->model], w->r_seats[d->model], w->r_rel[d->model]);
            snprintf(l2, sizeof l2, T("%d case%s au sol%s"), m->ntiles, m->ntiles > 1 ? "s" : "",
                     m->mode == 4 || m->mode == 6 || m->mode == 28 ? T(" · circuit à tracer (bouton Circuit)") : "");
        } else if (d->kind == ITEM_SHOP) {
            const ShopModel *m = &g->rules.shop[d->model];
            snprintf(l1, sizeof l1, T("Valeur de l'article %d · prix de vente %d"), g->w.s_value[d->model], g->w.s_price[d->model]);
            snprintf(l2, sizeof l2, T("%d case%s au sol%s"), m->ntiles, m->ntiles > 1 ? "s" : "", m->stock >= 0 ? T(" · marchandise à commander") : "");
        }
        if (l1[0]) {
            int tw = ui_text_width(u, l1, 13, FONT_REGULAR), tw2 = ui_text_width(u, l2, 13, FONT_REGULAR);
            if (tw2 > tw) tw = tw2;
            tw += 24;
            int bx = tipx + 62 - tw / 2, by = y0 - 54;
            if (bx < 8) bx = 8;
            if (bx + tw > UI_W - 8) bx = UI_W - 8 - tw;
            ui_frame(u, bx, by, tw, 46, 0, 0xFFFFFFCCu);
            ui_text(u, bx + 12, by + 7, 13, FONT_BOLD, COL_TEXT, ALIGN_LEFT, "%s", l1);
            ui_text(u, bx + 12, by + 25, 13, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s", l2);
        }
    }
    /* les vignettes qui débordent sont masquées par les bords du panneau */
    ui_rect(u, px + 2, ly, lx - px - 2, lh, 0, COL_PANEL);
    ui_rect(u, lx + lw, ly, px + pw - 2 - (lx + lw), lh, 0, COL_PANEL);
    if (ui_theme == THEME_ORIGINAL) {                          /* bords du champ de 1994 : biseau orangé à gauche, clair à droite */
        ui_tile(u, ui_tex_face, px + 2, ly, lx - px - 2, lh, 3); ui_tile(u, ui_tex_face, lx + lw, ly, px + pw - 2 - (lx + lw), lh, 3);
        ui_rect(u, lx, ly + 4, 2, lh - 8, 0, PL_SHADOW); ui_rect(u, lx + lw - 2, ly + 4, 2, lh - 8, 0, PL_LIGHT);
    } else {
    ui_rect(u, lx, ly, 1, lh, 0, 0xFF888888u); ui_rect(u, lx + 1, ly + 1, 1, lh - 2, 0, 0xFF000000u);
    ui_rect(u, lx + lw - 1, ly, 1, lh, 0, 0xFFFFFFFFu); ui_rect(u, lx + lw - 2, ly + 1, 1, lh - 2, 0, 0xFF000000u);
    }
    int maxs = total - (lw - 12);
    if (ui_hover(u, lx, ly, lw, lh) && u->wheel) g->scroll -= u->wheel * 60;
    if (g->scroll > maxs) g->scroll = maxs;
    if (g->scroll < 0) g->scroll = 0;
    g->scroll = ui_hscroll(u, lx + 1, ly + lh - 17, lw - 2, g->scroll, maxs > 0 ? maxs : 0, lw - 12);
}

/* Fenêtre Platinum déplaçable par sa barre de titre ; double-clic sur le titre : repli */
static void ui_window(Game *g, int id, int *x, int *y, int w, int h, const char *title, int *close)
{
    Ui *u = &g->ui;
    if (!g->winset[id]) { g->winx[id] = *x; g->winy[id] = *y; g->winset[id] = 1; }
    if (g->drag_win == id) {
        if (u->down & 1) { g->winx[id] = u->mx - g->drag_dx; g->winy[id] = u->my - g->drag_dy; }
        else g->drag_win = 0;
    }
    if (g->winx[id] < -w + 80) g->winx[id] = -w + 80;
    if (g->winx[id] > UI_W - 80) g->winx[id] = UI_W - 80;
    if (g->winy[id] < TOP_H) g->winy[id] = TOP_H;
    if (g->winy[id] > UI_H - UI_TITLE_H) g->winy[id] = UI_H - UI_TITLE_H;
    if (g->drag_win != id && !g->winshade[id]) {   /* hors glisser : la fenêtre revient entière à l'écran si elle y tient
                                                      (interface agrandie, fenêtre rétrécie, position d'une autre taille) */
        if (w <= UI_W) { if (g->winx[id] > UI_W - w) g->winx[id] = UI_W - w; if (g->winx[id] < 0) g->winx[id] = 0; }
        if (h <= UI_H - TOP_H) { if (g->winy[id] > UI_H - h) g->winy[id] = UI_H - h; }
        else g->winy[id] = TOP_H;
    }
    *x = g->winx[id]; *y = g->winy[id];
    u->suppress = 0;
    u->noinput = managed(id) && g->owner_win != id;   /* une autre fenêtre est devant, sous la souris */
    char sum[160]; int sh = g->winshade[id], ww = w;
    if (sh) { win_summary(g, id, title, sum, sizeof sum); title = sum; int tw = ui_text_width(u, sum, 16, FONT_BOLD) + 110; ww = tw < w ? (tw > 220 ? tw : 220) : w; }
    g->winw[id] = ww; g->winh[id] = sh ? UI_TITLE_H + 2 : h;
    int fr = g->top_win == id || (managed(id) && g->nz && g->zord[g->nz - 1] == id);
    if (ui_window_accent(u, *x, *y, ww, h, title, close, &g->winshade[id], fr, win_accent(id)) && u->pressed && !g->drag_win) {
        if (g->title_click_id == id && g->frame_count - g->title_click_frame < 18) {   /* double-clic : repli */
            g->winshade[id] = !g->winshade[id]; g->title_click_id = 0; u->pressed = 0;
        } else {
            g->title_click_id = id; g->title_click_frame = (long)g->frame_count;
            g->drag_win = id; g->drag_dx = u->mx - *x; g->drag_dy = u->my - *y; u->pressed = 0;
        }
    }
    if (g->winshade[id]) u->suppress = 1;      /* repliée : le contenu n'est ni dessiné ni cliquable */
}

static void stat_line(Game *g, int x, int y, int w, const char *label, const char *value, uint32_t col)
{
    ui_text(&g->ui, x, y, 15, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s", label);
    ui_text(&g->ui, x + w, y, 15, FONT_BOLD, col, ALIGN_RIGHT, "%s", value);
}


/* Ligne « libellé  [−] valeur [+] » ; renvoie −1 / +1 / 0 */
static int stepper(Game *g, int x, int y, int w, const char *label, const char *value)
{
    Ui *u = &g->ui;
    ui_text(u, x, y + 6, 15, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s", label);
    int r = 0;
    if (ui_button(u, x + w - 132, y, 32, 28, "−", 18, 0)) r = -1;
    ui_text(u, x + w - 66, y + 6, 15, FONT_BOLD, COL_GOLD, ALIGN_CENTER, "%s", value);
    if (ui_button(u, x + w - 32, y, 32, 28, "+", 18, 0)) r = 1;
    return r;
}

/* Ligne « libellé ……… valeur » puis curseur pleine largeur (molette : pas fin) ; renvoie 1 si *v a changé. 46 points de haut. */
static int slider_row(Game *g, int id, int x, int y, int w, const char *label, const char *value, int *v, int lo, int hi, int step)
{
    Ui *u = &g->ui;
    ui_text(u, x, y, 15, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s", label);
    ui_text(u, x + w, y, 15, FONT_BOLD, COL_GOLD, ALIGN_RIGHT, "%s", value);
    return ui_slider(u, id, x, y + 20, w, 20, v, lo, hi, step, ui_theme == THEME_PIXEL ? 0xFFF2B830u : COL_ACCENT2);
}

static const char *thought_text(Game *g, int anim);
/* Station de rivière (mode 4) ou de circuit auto (mode 0x1C) encore en place ? */
int track_mode(Game *g, int r)
{
    if (r <= 0 || r >= MAX_OBJ || g->w.o[r].cls != CL_RIDE) return 0;
    int md = g->rules.ride[g->w.o[r].model].mode;
    return md == 4 || md == 28 || md == 6;
}
/* ------------------------------------------------ icônes des boutons de la fiche d'attraction
   Boutons d'origine du panneau (0x15FBD, objet choisi 0xD6678) : 0x10 ouvrir/fermer, 0x0C places (+0x26),
   0x0D durée (+0x34), 0x11 vitesse (+0x13), 0x0E statistiques, 0x0F réparer (0x3302A) ; clic gauche +,
   clic droit − (0x175B5). Redessinés au trait dans le style de l'interface. */
static void ic_dot(Ui *u, int x, int y, int t, uint32_t c) { ui_rect(u, x - t / 2, y - t / 2, t, t, t / 2, c); }
static void ic_line(Ui *u, int x0, int y0, int x1, int y1, int t, uint32_t c)
{
    int dx = x1 - x0, dy = y1 - y0, n = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
    if (!n) { ic_dot(u, x0, y0, t, c); return; }
    for (int i = 0; i <= n; i++) ic_dot(u, x0 + dx * i / n, y0 + dy * i / n, t, c);
}
static void ic_arc(Ui *u, int cx, int cy, int r, int a0, int a1, int t, uint32_t c)   /* degrés, 0 = droite, sens horaire */
{
    for (int a = a0; a <= a1; a += 6) {
        double rad = a * 3.14159265 / 180.0;
        ic_dot(u, cx + (int)(r * cos(rad)), cy + (int)(r * sin(rad)), t, c);
    }
}
/* Amélioration « Reconstruire à neuf » (remake) : on paie le prix d'achat actuel du modèle, l'attraction reste en
   place et repart à neuf (usure et compteur de tours +0x3A à zéro). Pas pendant une réparation (ouverte = 0xFF). */
static void ride_rebuild(Game *g, int i)
{
    Obj *r = &g->w.o[i]; Park *p = &g->w.park;
    if (r->cls != CL_RIDE || r->open == 0xFF) { toast(g, T("Impossible pendant une réparation")); return; }
    int32_t cost = g->w.r_cost[r->model];
    if (p->money - p->committed < cost) { toast(g, T("Pas assez d'argent")); return; }
    ledger(&g->sim, 0, -cost);                     /* catégorie 0 : achat d'attraction */
    r->wear = 0; r->nrides = 0;
    char m[32], t[96]; fmt_money(m, sizeof m, cost); snprintf(t, sizeof t, T("Attraction remise à neuf (%s)"), m); toast(g, t);
}

enum { IC_OPEN, IC_SEATS, IC_TIME, IC_SPEED, IC_INFO, IC_REPAIR, IC_SIGN, IC_DEMOLISH, IC_VIDEO, IC_REBUILD };
static void draw_icon(Ui *u, int icon, int cx, int cy, int state, uint32_t ink)
{
    switch (icon) {
    case IC_OPEN: {                                          /* cadenas ouvert (vert) / fermé (rouge) */
        uint32_t c = state ? 0xFF2E8B57u : 0xFFC0392Bu;
        ui_rect(u, cx - 9, cy - 1, 18, 13, 3, c);
        ui_rect(u, cx - 7, cy + 1, 14, 2, 1, 0x60FFFFFFu);
        ic_dot(u, cx, cy + 5, 4, 0xFF222222u);
        if (state) { ic_arc(u, cx + 5, cy - 5, 6, 180, 360, 3, 0xFF555555u); ic_line(u, cx + 11, cy - 5, cx + 11, cy - 2, 3, 0xFF555555u); }
        else { ic_arc(u, cx, cy - 4, 6, 180, 360, 3, 0xFF555555u); ic_line(u, cx - 6, cy - 4, cx - 6, cy - 1, 3, 0xFF555555u); ic_line(u, cx + 6, cy - 4, cx + 6, cy - 1, 3, 0xFF555555u); }
        break; }
    case IC_SEATS:                                           /* deux personnages */
        ic_dot(u, cx - 6, cy - 7, 7, ink); ui_rect(u, cx - 11, cy - 2, 10, 13, 4, ink);
        ic_dot(u, cx + 6, cy - 5, 7, 0xFF7F8C8Du); ui_rect(u, cx + 1, cy, 10, 11, 4, 0xFF7F8C8Du);
        break;
    case IC_TIME:                                            /* horloge */
        ic_dot(u, cx, cy, 24, ink); ic_dot(u, cx, cy, 18, 0xFFFFFFFFu);
        ic_line(u, cx, cy, cx, cy - 7, 3, 0xFF222222u); ic_line(u, cx, cy, cx + 5, cy + 2, 3, 0xFF222222u);
        ic_dot(u, cx, cy, 4, 0xFFC0392Bu);
        break;
    case IC_SPEED: {                                         /* compteur, aiguille selon la vitesse 0..6 */
        ic_arc(u, cx, cy + 5, 11, 180, 360, 3, ink);
        ic_arc(u, cx, cy + 5, 11, 300, 360, 3, 0xFFC0392Bu);
        double a = (180 + state * 30) * 3.14159265 / 180.0;
        ic_line(u, cx, cy + 5, cx + (int)(9 * cos(a)), cy + 5 + (int)(9 * sin(a)), 2, 0xFF222222u);
        ic_dot(u, cx, cy + 5, 5, 0xFF222222u);
        break; }
    case IC_INFO:
        ic_dot(u, cx, cy, 24, ink);
        ic_dot(u, cx, cy - 6, 4, 0xFFFFFFFFu); ui_rect(u, cx - 2, cy - 2, 4, 10, 1, 0xFFFFFFFFu);
        break;
    case IC_REPAIR:                                          /* clé plate */
        ic_line(u, cx - 8, cy + 8, cx + 4, cy - 4, 4, 0xFF7F8C8Du);
        ic_arc(u, cx + 6, cy - 6, 6, 0, 270, 3, 0xFF7F8C8Du);
        ic_dot(u, cx - 8, cy + 8, 5, 0xFF555555u);
        break;
    case IC_SIGN:                                            /* panneau fléché */
        ui_rect(u, cx - 1, cy - 4, 3, 16, 0, 0xFF8B5A2Bu);
        ui_rect(u, cx - 10, cy - 11, 16, 9, 1, ink);
        ic_line(u, cx + 6, cy - 11, cx + 11, cy - 7, 2, ink); ic_line(u, cx + 11, cy - 7, cx + 6, cy - 3, 2, ink);
        ui_rect(u, cx + 5, cy - 10, 3, 7, 0, ink);
        break;
    case IC_REBUILD:                                         /* deux flèches en cercle (remise à neuf) */
        ic_arc(u, cx, cy, 9, 20, 160, 3, ink); ic_arc(u, cx, cy, 9, 200, 340, 3, ink);
        ic_line(u, cx + 9, cy - 1, cx + 13, cy - 6, 2, ink); ic_line(u, cx + 9, cy - 1, cx + 4, cy - 4, 2, ink);
        ic_line(u, cx - 9, cy + 1, cx - 13, cy + 6, 2, ink); ic_line(u, cx - 9, cy + 1, cx - 4, cy + 4, 2, ink);
        break;
    case IC_VIDEO:                                           /* écran et triangle « lecture » */
        ui_rect(u, cx - 11, cy - 8, 22, 16, 2, ink);
        ui_rect(u, cx - 9, cy - 6, 18, 12, 1, 0xFF222222u);
        for (int k = 0; k < 5; k++) ui_rect(u, cx - 3 + k, cy - 4 + k, 1, 9 - 2 * k, 0, 0xFFFFFFFFu);
        break;
    case IC_DEMOLISH:                                        /* bulldozer */
        ui_rect(u, cx - 6, cy - 6, 14, 9, 2, 0xFFE0A030u);
        ui_rect(u, cx - 3, cy - 10, 6, 5, 1, 0xFFE0A030u);
        ui_rect(u, cx - 7, cy + 3, 16, 7, 3, 0xFF333333u);
        ui_rect(u, cx - 12, cy - 4, 3, 13, 1, 0xFF7F8C8Du);
        break;
    }
}

/* Bouton à icône biseauté ; renvoie +1 (clic gauche) ou −1 (clic droit) ; valeur affichée dessous */
static __attribute__((unused)) int icon_button(Game *g, int x, int y, int sz, int icon, int state, const char *tip, const char *value, int enabled, uint32_t ink, const char **hover_tip)
{
    Ui *u = &g->ui;
    int hov = enabled && ui_hover(u, x, y, sz, sz), down = hov && (u->down & 3);
    ui_bevel(u, x, y, sz, sz, down, hov ? 0xFFEDEDEDu : COL_PANEL);
    draw_icon(u, icon, x + sz / 2 + down, y + sz / 2 + down, state, enabled ? ink : 0xFFAAAAAAu);
    if (!enabled) ui_rect(u, x + 2, y + 2, sz - 4, sz - 4, 0, 0x70DDDDDDu);
    if (value) ui_text(u, x + sz / 2, y + sz + 3, 12, FONT_BOLD, COL_TEXT, ALIGN_CENTER, "%s", value);
    if (hov && hover_tip) *hover_tip = tip;
    if (hov && u->pressed) return ui_take(u);
    if (hov && u->rpressed) { u->clicks++; u->rpressed = 0; return -1; }
    return 0;
}

/* ------------------------------------------------ pupitre de commande (fiche d'attraction) */
static void console_panel(Ui *u, int x, int y, int w, int h)      /* tôle sombre vissée */
{
    ui_rect(u, x, y, w, h, 6, 0xFF1C1F24u);
    ui_grad(u, x + 1, y + 1, w - 2, h - 2, 5, 0xFF3A3F47u, 0xFF262A30u);
    ui_rect(u, x + 2, y + 1, w - 4, 1, 0, 0x30FFFFFFu);
    for (int k = 0; k < 4; k++) {                                   /* vis aux coins */
        int sx = k & 1 ? x + w - 8 : x + 5, sy = k & 2 ? y + h - 8 : y + 5;
        ui_rect(u, sx, sy, 4, 4, 2, 0xFF6B7178u);
    }
}

static void console_led(Ui *u, int x, int y, int on, uint32_t col, const char *label)
{
    if (on) ui_rect(u, x - 4, y - 4, 22, 22, 11, (col & 0x00FFFFFFu) | 0x50000000u);   /* halo */
    ui_rect(u, x, y, 14, 14, 7, 0xFF0E0F11u);
    ui_rect(u, x + 1, y + 1, 12, 12, 6, on ? col : (0xFF000000u | ((col >> 2) & 0x3F3F3F)));
    ui_rect(u, x + 3, y + 3, 5, 4, 2, on ? 0xB0FFFFFFu : 0x30FFFFFFu);
    ui_text(u, x + 20, y + 1, 11, FONT_BOLD, on ? 0xFFF0F0F0u : 0xFF8A9099u, ALIGN_LEFT, "%s", label);
}

/* cadran rond : graduations, zone rouge au-delà de `red` %, aiguille, libellé et valeur */
static void console_dial(Ui *u, int cx, int cy, int r, int pct, int red, const char *label, const char *val)
{
    ui_rect(u, cx - r - 3, cy - r - 3, 2 * r + 6, 2 * r + 6, r + 3, 0xFF0E0F11u);
    ui_grad(u, cx - r, cy - r, 2 * r, 2 * r, r, 0xFFF4F1E6u, 0xFFD9D4C2u);
    for (int a = 150; a <= 390; a += 4) {                            /* zone rouge */
        int p = (a - 150) * 100 / 240;
        if (p >= red) { double rad = a * 3.14159265 / 180.0; ic_dot(u, cx + (int)((r - 6) * cos(rad)), cy + (int)((r - 6) * sin(rad)), 4, 0xFFD04040u); }
    }
    for (int k = 0; k <= 10; k++) {                                   /* graduations */
        double rad = (150 + k * 24) * 3.14159265 / 180.0;
        int r0 = k % 5 ? r - 7 : r - 10;
        ic_line(u, cx + (int)(r0 * cos(rad)), cy + (int)(r0 * sin(rad)), cx + (int)((r - 3) * cos(rad)), cy + (int)((r - 3) * sin(rad)), k % 5 ? 1 : 2, 0xFF333333u);
    }
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    double a = (150 + pct * 240 / 100) * 3.14159265 / 180.0;
    ic_line(u, cx, cy, cx + (int)((r - 6) * cos(a)), cy + (int)((r - 6) * sin(a)), 3, 0xFFC0392Bu);
    ic_dot(u, cx, cy, 7, 0xFF222222u);
    ui_text(u, cx, cy + r * 2 / 5, 10, FONT_BOLD, 0xFF555555u, ALIGN_CENTER, "%s", val ? val : "");
    ui_text(u, cx, cy + r + 6, 11, FONT_BOLD, 0xFFE8E8E8u, ALIGN_CENTER, "%s", label);
}

/* interrupteur à levier (ouvrir / fermer) */
static int console_switch(Game *g, int x, int y, int on, int enabled, const char **tip)
{
    Ui *u = &g->ui;
    int w = 64, h = 72, hov = enabled && ui_hover(u, x, y, w, h);
    ui_rect(u, x + 8, y, w - 16, h, 6, 0xFF15171Au);
    ui_rect(u, x + 10, y + 2, w - 20, h - 4, 5, 0xFF2D3137u);
    int ky = on ? y + 8 : y + h - 34;
    ui_grad(u, x + 14, ky, w - 28, 26, 4, on ? 0xFF5FD37Au : 0xFFE06060u, on ? 0xFF2E8B57u : 0xFFA02828u);
    ui_rect(u, x + 16, ky + 2, w - 32, 3, 1, 0x60FFFFFFu);
    ui_text(u, x + w / 2, on ? y + h - 22 : y + 12, 11, FONT_BOLD, 0xFFE8E8E8u, ALIGN_CENTER, "%s", on ? T("MARCHE") : T("ARRÊT"));
    if (hov) *tip = on ? T("Fermer l'attraction") : T("Ouvrir l'attraction");
    if (hov && u->pressed) return ui_take(u);
    return 0;
}

/* écran à cristaux liquides avec ▲ ▼ : clic gauche +, clic droit − (comme les boutons d'origine) */
static int console_lcd_knob(Game *g, int x, int y, int w, const char *label, const char *val, int enabled, const char **tip, const char *t)
{
    Ui *u = &g->ui;
    int h = 78, hov = enabled && ui_hover(u, x, y, w, h);
    ui_text(u, x + w / 2, y, 11, FONT_BOLD, 0xFFB8C0CAu, ALIGN_CENTER, "%s", label);
    ui_rect(u, x + 4, y + 16, w - 8, 34, 4, 0xFF0A0C0Au);
    ui_grad(u, x + 6, y + 18, w - 12, 30, 3, enabled ? 0xFF1E3B22u : 0xFF222222u, enabled ? 0xFF13281Au : 0xFF1A1A1Au);
    ui_text(u, x + w - 12, y + 22, 20, FONT_BOLD, enabled ? 0xFF66FF88u : 0xFF555555u, ALIGN_RIGHT, "%s", val);
    int bw = (w - 12) / 2, r = 0;
    for (int k = 0; k < 2; k++) {
        int bx = x + 4 + k * (bw + 4), by = y + 54, bh = 20;
        int bh2 = enabled && ui_hover(u, bx, by, bw, bh), dn = bh2 && (u->down & 1);
        ui_grad(u, bx, by, bw, bh, 4, dn ? 0xFF2A2E34u : 0xFF5A6068u, dn ? 0xFF3A3F47u : 0xFF3A3F47u);
        int ax = bx + bw / 2, ay = by + bh / 2;
        if (k == 0) for (int i = 0; i < 5; i++) ui_rect(u, ax - i, ay + 2 - 4 + i, 2 * i + 1, 1, 0, enabled ? 0xFFE8E8E8u : 0xFF777777u);
        else for (int i = 0; i < 5; i++) ui_rect(u, ax - i, ay + 2 - i, 2 * i + 1, 1, 0, enabled ? 0xFFE8E8E8u : 0xFF777777u);
        if (bh2 && u->pressed) { r = k == 0 ? 1 : -1; u->clicks++; }
    }
    if (hov) *tip = t;
    if (!r && hov && u->rpressed && ui_hover(u, x, y, w, 52)) { r = -1; u->clicks++; }
    if (!r && hov && u->pressed && ui_hover(u, x, y, w, 52)) { r = 1; u->clicks++; u->pressed = 0; }
    return r;
}

/* bouton poussoir éclairé : icône + légende */
static __attribute__((unused)) int console_push(Game *g, int x, int y, int w, int icon, const char *label, uint32_t col, int enabled, const char **tip, const char *t)
{
    Ui *u = &g->ui;
    int h = 42, hov = enabled && ui_hover(u, x, y, w, h), dn = hov && (u->down & 1);
    ui_rect(u, x, y, w, h, 7, 0xFF15171Au);
    ui_grad(u, x + 2, y + 2 + dn, w - 4, h - 4, 6, enabled ? (hov ? 0xFF4A5059u : 0xFF3D424Au) : 0xFF2A2D31u, 0xFF2A2E34u);
    ui_rect(u, x + 4, y + h - 6, w - 8, 3, 1, enabled ? col : 0xFF444444u);                 /* bandeau lumineux */
    draw_icon(u, icon, x + 20, y + h / 2 - 1 + dn, 0, enabled ? col : 0xFF666666u);
    ui_text(u, x + 36, y + 13 + dn, 12, FONT_BOLD, enabled ? 0xFFF0F0F0u : 0xFF777777u, ALIGN_LEFT, "%s", label);
    if (hov) *tip = t;
    if (hov && u->pressed) return ui_take(u);
    return 0;
}

/* bouton d'action de la fiche (Stats, Réparer, Panneau, Démolir, Film) : le bouton du thème, icône à gauche */
static int theme_push(Game *g, int x, int y, int w, int icon, const char *label, uint32_t col, int enabled, const char **tip, const char *t)
{
    Ui *u = &g->ui;
    int h = 34, hov = ui_hover(u, x, y, w, h), dn = enabled && hov && (u->down & 1);
    int k = ui_button(u, x, y, w, h, "", 14, 0);
    if (!enabled) k = 0;
    uint32_t ink = !enabled ? 0xFF9A9A9Au : ui_theme == THEME_ORIGINAL ? 0xFF0C2C65u : COL_TEXT;
    uint32_t ic = !enabled ? 0xFF9A9A9Au : ui_theme == THEME_ORIGINAL ? (col == 0xFFD04040u ? 0xFFB61010u : 0xFF0C2C65u) : col;
    draw_icon(u, icon, x + 19 + dn, y + h / 2 + dn - (ui_theme == THEME_PIXEL ? 1 : 0), 0, ic);
    ui_text(u, x + 34 + dn, y + (h - 13) / 2 + dn - 1, 13, FONT_BOLD, ink, ALIGN_LEFT, "%s", label);
    if (hov) *tip = t;
    return k;
}

/* Thème Origine : le pupitre de l'attraction de 1994 (barre du bas, icônes 16..21 de HPANEL-0, table 0xB93C3) en
   grand : infos, durée (sablier), places (bonhomme), usure (clé ; clic = mécanicien), ouverte (boule), vitesse
   (cadran). Clic gauche +, clic droit −, comme l'original (0x15FBD cas 0x0C..0x11). */
static int og_ride_deck(Game *g, int sel, int x, int y, int w, const char **tip, int *close)
{
    Ui *u = &g->ui; Sim *s = &g->sim; World *W = &g->w; Obj *o = &W->o[sel];
    int m = o->model, mode = g->rules.ride[m].mode, is_show = mode == 30;
    static const int E[6] = { 18, 17, 16, 19, 20, 21 };
    static const char *LB[6] = { "INFOS", "DURÉE", "PLACES", "USURE", "", "VITESSE" };
    static const char *TP[6] = { "Statistiques de l'attraction", "Durée du tour : clic gauche +, clic droit −",
                                 "Places par tour : clic gauche +, clic droit −", "Usure : cliquez pour appeler un mécanicien",
                                 "Ouvrir / fermer l'attraction", "Vitesse : clic gauche +, clic droit −" };
    int h = 126;
    ui_frame(u, x, y, w, h, 1, PL_WELL);
    int sw = (w - 16) / 6;
    for (int i = 0; i < 6; i++) {
        LfPE e = lf_pe(g, E[i]); int k = 0, spr = e.s0;
        switch (E[i]) {
        case 16: { int mx = W->r_seats[m] ? W->r_seats[m] : 1; k = o->seats * 7 / mx; break; }
        case 17: k = W->r_dur[m] ? o->ride_time * 7 / W->r_dur[m] : 0; break;
        case 19: { int rel = W->r_rel[m] ? W->r_rel[m] : 1; k = (int)((((int64_t)o->wear << 7) / rel) * 7 >> 8);
                   if (o->mech && (W->clock & 0xF) >= 8) { spr = lf_pe(g, 20).s0 + 2; k = 0; } break; }
        case 20: k = o->open == 0 ? 0 : o->open == 0xFF ? 2 : 1; break;
        case 21: k = 6 - o->delay; break;
        }
        if (k < 0) k = 0;
        if (k > 7) k = 7;
        spr += k;
        /* tuile du thème (bouton bleu granuleux, sable si actif) et le motif d'époque détouré, au centre */
        int bx = x + 8 + i * sw, bs = sw - 12 < 58 ? sw - 12 : 58, ix = bx + (sw - bs) / 2, iy = y + 10;
        int hov = ui_hover(u, ix, iy, bs, bs), dn = hov && (u->down & 3);
        int act = (E[i] == 18 && g->ride_details) || (E[i] == 20 && o->open == 1);
        int clk = ui_button(u, ix, iy, bs, bs, "", 13, act ? 3 : 0);
        int gl = hp_detour(g, spr);
        if (gl >= 0) ui_image_fit(u, gl, ix + 8 + dn, iy + 7 + dn, bs - 16, bs - 16);
        if (hov) *tip = T(TP[i]);
        char v[24] = "";
        switch (E[i]) {
        case 16: snprintf(v, sizeof v, "%d / %d", o->seats, W->r_seats[m]); break;
        case 17: if (is_show) snprintf(v, sizeof v, "--"); else snprintf(v, sizeof v, "%d", o->ride_time); break;
        case 19: snprintf(v, sizeof v, "%d %%", W->r_rel[m] ? o->wear * 50 / W->r_rel[m] : 0); break;
        case 21: if (is_show) snprintf(v, sizeof v, "--"); else snprintf(v, sizeof v, "%d", 6 - o->delay); break;
        case 18: snprintf(v, sizeof v, "%s", g->ride_details ? T("ouvert") : T("voir")); break;
        case 20: snprintf(v, sizeof v, "%s", o->open == 1 ? T("ouverte") : o->open == 0xFF ? T("en panne") : T("fermée")); break;
        }
        const char *lab = E[i] == 20 ? T("OUVERTURE") : T(LB[i]);
        ui_text(u, bx + sw / 2, iy + bs + 8, 12, FONT_BOLD, COL_TEXT, ALIGN_CENTER, "%s", lab);
        ui_frame(u, bx + 6, iy + bs + 26, sw - 12, 24, 1, PL_WELL);                 /* petit champ de valeur */
        ui_text(u, bx + sw / 2, iy + bs + 31, 13, FONT_BOLD, 0xFF0C2C65u, ALIGN_CENTER, "%s", v);
        int L = clk, R = hov && u->rpressed;
        if (!L && !R) continue;
        if (R) { u->clicks++; u->rpressed = 0; }
        switch (E[i]) {
        case 18: if (L) g->ride_details = !g->ride_details; break;
        case 17: if (!is_show) { int st = W->r_dur[m] >> 3; if (st < 1) st = 1;
                     if (L) { if (o->ride_time < W->r_dur[m]) o->ride_time += (int16_t)st; } else if (o->ride_time > st) o->ride_time -= (int16_t)st; } break;
        case 16: { int mx = W->r_seats[m], st = mx < 10 ? 1 : mx / 10;
                   if (L) { if (o->seats < mx) o->seats += (int16_t)st; if (o->seats > mx) o->seats = (int16_t)mx; }
                   else if (o->seats > st) o->seats -= (int16_t)st;
                   else o->seats = 1;
                   break; }
        case 19: if (L && !ride_call_mechanic(s, sel)) toast(g, T("Aucun mécanicien libre")); break;
        case 20: if (L) {
                     if (mode == 6) {
                         if (o->open == 1) { coaster_close(s, sel); g->tool = TOOL_TRACK; g->track_ride = sel; g->track_model = m; }
                         else { int er = coaster_open(s, sel);
                             if (er == -1) { toast(g, T("La voie doit faire une boucle fermée")); g->tool = TOOL_TRACK; g->track_ride = sel; g->track_model = m; }
                             else if (er == -2) toast(g, T("Pas assez d'argent pour la voie"));
                             else if (er == -3) toast(g, T("Pas de place sur la voie près de la station pour les voitures"));
                             else { toast(g, T("Attraction ouverte")); if (g->tool == TOOL_TRACK) g->tool = TOOL_NONE; } }
                     } else if (o->open == 1) { ride_evacuate(s, sel); o->open = 0; } else if (o->open == 0) o->open = 1;
                 } break;
        case 21: if (!is_show) { if (L) { if (o->delay > 0) o->delay--; } else if (o->delay < 6) o->delay++; } break;
        }
    }
    (void)close;
    return h;
}

static void ui_info_window(Game *g)
{
    Sim *s = &g->sim;
    World *w = &g->w;
    Obj *o = &w->o[g->selected];
    if (o->cls == CL_DOOR) { g->selected = o->link; o = &w->o[g->selected]; }
    if ((o->cls == CL_TRACK || (o->cls == CL_CAR && o->state != 0x20 && track_at(&g->sim, o->x >> 8, o->y >> 8)))
        && o->link > 0 && o->link < MAX_OBJ && w->o[o->link].cls == CL_RIDE) {   /* wagon sur sa voie / pièce : son attraction */
        g->selected = o->link; o = &w->o[g->selected];
    }
    if (o->cls == CL_FREE || o->cls == CL_BUS || o->cls == CL_FX || o->cls == CL_GATE || o->cls == CL_BARRIER) { g->selected = 0; return; }
    Ui *u = &g->ui;
    char title[64], v[64];
    int wdt = o->cls == CL_RIDE ? 440 : 360, h = o->cls == CL_RIDE ? (ui_theme == THEME_ORIGINAL ? (g->ride_details ? 410 : 300) : g->ride_details ? 560 : 450) : 420, x = UI_W - wdt - 14, y = TOP_H + 14, close = 0, lw = wdt - 36;
    switch (o->cls) {
    case CL_RIDE: nice_name(title, sizeof title, mdl_name(g, 0, o->model)); break;
    case CL_SHOP: nice_name(title, sizeof title, mdl_name(g, 1, o->model)); break;
    case CL_TOILET: nice_name(title, sizeof title, mdl_name(g, 3, o->model)); h = 220; break;
    case CL_STAFF: nice_name(title, sizeof title, mdl_name(g, 2, o->type)); h = g->rules.staff[o->type].cat == SC_CLEANER ? 364 : 294; break;
    case CL_PEEP: nice_name(title, sizeof title, lang(g, 90 + (o->type & 7))); h = 330 + (game_enh(g, E_PEEPINFO) ? 110 : 0); break;
    case CL_INTRUDER: snprintf(title, sizeof title, T("Voyou")); h = 230; break;
    default: snprintf(title, sizeof title, T("Objet n° %d"), g->selected); h = 200; break;
    }
    int rkind = o->cls == CL_RIDE ? 0 : o->cls == CL_SHOP ? 1 : o->cls == CL_STAFF ? 2 : o->cls == CL_TOILET ? 3 : -1;
    if (rkind >= 0) h += 40;
    ui_window(g, 5, &x, &y, wdt, h, title, &close);
    int ly = y + 58;
    if (rkind >= 0) {                                    /* renommer le modèle (0x793B1) : même nom dans les deux thèmes */
        static int rn_obj; static char rn_buf[17];
        int rm = rkind == 2 ? o->type : o->model;
        if (rn_obj == g->selected) {
            ui_textfield(u, 90, x + 18, ly - 4, lw - 150, 30, rn_buf, sizeof rn_buf, (long)g->frame_count);
            if (u->focus != 90 && !rn_buf[0]) u->focus = 90;
            if (ui_button(u, x + 18 + lw - 142, ly - 4, 66, 30, T("OK"), 13, 1) || g->rn_enter) {
                if (rm >= 0 && rm < 32) { char up[32]; lf_up_name(g, rn_buf, up, sizeof up); snprintf(g->w.mname[rkind][rm], sizeof g->w.mname[0][0], "%.16s", up); }
                rn_obj = 0; u->focus = 0; g->rn_enter = 0;
            }
            if (ui_button(u, x + 18 + lw - 70, ly - 4, 70, 30, T("Annuler"), 13, 0)) { rn_obj = 0; u->focus = 0; }
        } else {
            ui_text(u, x + 18, ly + 2, 13, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, g->w.mname[rkind][rm < 32 ? rm : 0][0] ? T("Nom donné à ce modèle") : T("Nom d'origine du modèle"));
            if (ui_button(u, x + 18 + lw - 110, ly - 4, 110, 30, T("Renommer"), 13, 0)) {
                g->click_snd = 0x1A;                       /* 0x793B1 : BUTTON3 */
                rn_obj = g->selected; snprintf(rn_buf, sizeof rn_buf, "%s", ""); u->focus = 90;
            }
        }
        g->rn_enter = 0;
        ly += 40;
    }
    if (o->cls == CL_RIDE) {
        const RideModel *m = &g->rules.ride[o->model];
        /* ---- console de commande : pupitre sombre, voyants, cadrans, écrans à cristaux, interrupteur ---- */
        const char *tip = NULL;
        int is_show = m->mode == 30, cx0 = x + 12, cw0 = wdt - 24;
        int running = o->phase != 0 && o->open == 1, broken = o->open == 0xFF, nodoor = !o->door || (!o->exitdoor && !track_mode(g, g->selected));
        int rel2 = 2 * w->r_rel[o->model], wpc = rel2 ? o->wear * 100 / rel2 : 0;
        int blink = (g->frame_count / 12) & 1;
        if (ui_theme == THEME_ORIGINAL) {                                            /* pupitre de 1994 */
            ly += og_ride_deck(g, g->selected, cx0, ly, cw0, &tip, &close) + 10;
            int vid = movie_exists(g, o->model), rb = game_enh(g, E_REBUILD), n = 2 + (vid != 0) + rb, gap = 8, pw = (cw0 - gap * (n - 1)) / n, k, nx = 2;
            k = theme_push(g, cx0, ly, pw, IC_SIGN, T("PANNEAU"), 0xFF3E9E52u, 1, &tip, T("Poser un panneau vers cette attraction"));
            if (k > 0) { g->sign_target = g->selected; g->tool = TOOL_SIGN; toast(g, T("Cliquez une allée ; recliquez pour tourner la flèche")); }
            k = theme_push(g, cx0 + (pw + gap), ly, pw, IC_DEMOLISH, T("DÉMOLIR"), 0xFFD04040u, 1, &tip, T("Démolir l'attraction"));
            if (k > 0) { demolish(s, g->selected); close = 1; }
            if (rb) {
                char rt[96], m[32]; fmt_money(m, sizeof m, w->r_cost[o->model]); snprintf(rt, sizeof rt, T("Remettre à neuf pour %s (usure et tours à zéro)"), m);
                k = theme_push(g, cx0 + nx * (pw + gap), ly, pw, IC_REBUILD, T("À NEUF"), 0xFF2E8BC0u, o->open != 0xFF, &tip, rt); nx++;
                if (k > 0) ride_rebuild(g, g->selected);
            }
            if (vid) {
                k = theme_push(g, cx0 + nx * (pw + gap), ly, pw, IC_VIDEO, T("FILM"), 0xFF8E6BD4u, 1, &tip, T("Voir le film de présentation de l'attraction"));
                if (k > 0 && movie_start(g, 2, o->model, g->selected)) close = 1;
            }
            ly += 44;
        } else {
        console_panel(u, cx0, ly, cw0, 52);                                          /* rangée de voyants */
        console_led(u, cx0 + 14, ly + 10, o->open == 1, 0xFF33DD55u, T("OUVERTE"));
        console_led(u, cx0 + 14 + cw0 / 4, ly + 10, running && blink, 0xFFFFB020u, T("EN MARCHE"));
        console_led(u, cx0 + 14 + cw0 / 2, ly + 10, broken || wpc >= 50, 0xFFFF4040u, broken ? T("RÉPARATION") : T("DANGER"));
        console_led(u, cx0 + 14 + 3 * cw0 / 4, ly + 10, nodoor, 0xFFFF4040u, T("SANS ACCÈS"));
        ly += 58;
        console_panel(u, cx0, ly, cw0, 112);                                         /* cadrans */
        int dr = 34, dy = ly + 44;
        console_dial(u, cx0 + cw0 / 6, dy, dr, wpc, 50, T("USURE"), NULL);
        char q[16]; snprintf(q, sizeof q, "%d", (int)o->waiting);
        console_dial(u, cx0 + cw0 / 2, dy, dr, o->waiting > 100 ? 100 : (int)o->waiting, 80, T("FILE"), q);
        char e[16]; snprintf(e, sizeof e, "%d", w->r_excite[o->model]);
        console_dial(u, cx0 + 5 * cw0 / 6, dy, dr, w->r_excite[o->model] > 100 ? 100 : w->r_excite[o->model], 101, T("EXCITATION"), e);
        ly += 118;
        console_panel(u, cx0, ly, cw0, 96);                                          /* commandes */
        {
            int k = console_switch(g, cx0 + 14, ly + 12, o->open == 1, o->open != 0xFF, &tip);
            if (k > 0) {
                if (m->mode == 6) {
                    if (o->open == 1) { coaster_close(s, g->selected); g->tool = TOOL_TRACK; g->track_ride = g->selected; g->track_model = o->model; }
                    else {
                        int er = coaster_open(s, g->selected);
                        if (er == -1) { toast(g, T("La voie doit faire une boucle fermée")); g->tool = TOOL_TRACK; g->track_ride = g->selected; g->track_model = o->model; }
                        else if (er == -2) toast(g, T("Pas assez d'argent pour la voie"));
                        else if (er == -3) toast(g, T("Pas de place sur la voie près de la station pour les voitures"));
                        else { toast(g, T("Attraction ouverte")); if (g->tool == TOOL_TRACK) g->tool = TOOL_NONE; }
                    }
                } else if (o->open == 1) { ride_evacuate(s, g->selected); o->open = 0; } else o->open = 1;
            }
            int bx = cx0 + 92, bw = (cw0 - 92 - 12) / 3;
            char vs[16], vt[16], vv[16];
            snprintf(vs, sizeof vs, "%d", o->seats);
            k = console_lcd_knob(g, bx, ly + 8, bw - 8, T("PLACES"), vs, 1, &tip, T("Places par tour : clic gauche +, clic droit −"));
            if (k) {                                         /* 0x0C : +1, ou +max/10 si la capacité ≥ 10 */
                int step = w->r_seats[o->model] >= 10 ? w->r_seats[o->model] / 10 : 1;
                o->seats += (int16_t)(k * step); if (o->seats > w->r_seats[o->model]) o->seats = w->r_seats[o->model]; if (o->seats < 1) o->seats = 1;
            }
            snprintf(vt, sizeof vt, "%d", o->ride_time);
            k = console_lcd_knob(g, bx + bw, ly + 8, bw - 8, T("DURÉE"), is_show ? "--" : vt, !is_show, &tip, T("Durée du tour : clic gauche +, clic droit −"));
            if (k) {                                         /* 0x0D : ± durée maximale / 8 */
                int st8 = w->r_dur[o->model] / 8 > 0 ? w->r_dur[o->model] / 8 : 1;
                o->ride_time += (int16_t)(k * st8); if (o->ride_time > w->r_dur[o->model]) o->ride_time = w->r_dur[o->model]; if (o->ride_time < st8) o->ride_time = (int16_t)st8;
            }
            snprintf(vv, sizeof vv, "%d", 6 - o->delay);
            k = console_lcd_knob(g, bx + 2 * bw, ly + 8, bw - 8, T("VITESSE"), is_show ? "--" : vv, !is_show, &tip, T("Vitesse 0 à 6 : clic gauche +, clic droit −"));
            if (k) { o->delay -= (int16_t)k; if (o->delay < 0) o->delay = 0; if (o->delay > 6) o->delay = 6; }
        }
        ly += 102;
        {                                                                            /* boutons poussoirs éclairés */
            int vid = movie_exists(g, o->model), rb = game_enh(g, E_REBUILD), n = 4 + (vid != 0) + rb, gap = 8, pw = (cw0 - gap * (n - 1)) / n, k, nx = 4;
            k = theme_push(g, cx0, ly, pw, IC_INFO, g->ride_details ? T("MASQUER") : T("STATS"), 0xFF3A86D4u, 1, &tip, T("Statistiques de l'attraction"));
            if (k > 0) g->ride_details = !g->ride_details;
            k = theme_push(g, cx0 + (pw + gap), ly, pw, IC_REPAIR, o->flags ? T("APPELÉ") : T("RÉPARER"), 0xFFE0A030u, o->open != 0xFF && !o->flags, &tip, T("Appeler le mécanicien libre le plus proche"));
            if (k > 0 && !ride_call_mechanic(s, g->selected)) toast(g, T("Aucun mécanicien libre"));
            k = theme_push(g, cx0 + 2 * (pw + gap), ly, pw, IC_SIGN, T("PANNEAU"), 0xFF3E9E52u, 1, &tip, T("Poser un panneau vers cette attraction"));
            if (k > 0) { g->sign_target = g->selected; g->tool = TOOL_SIGN; toast(g, T("Cliquez une allée ; recliquez pour tourner la flèche")); }
            k = theme_push(g, cx0 + 3 * (pw + gap), ly, pw, IC_DEMOLISH, T("DÉMOLIR"), 0xFFD04040u, 1, &tip, T("Démolir l'attraction"));
            if (k > 0) { demolish(s, g->selected); close = 1; }
            if (rb) {
                char rt[96], m[32]; fmt_money(m, sizeof m, w->r_cost[o->model]); snprintf(rt, sizeof rt, T("Remettre à neuf pour %s (usure et tours à zéro)"), m);
                k = theme_push(g, cx0 + nx * (pw + gap), ly, pw, IC_REBUILD, T("À NEUF"), 0xFF2E8BC0u, o->open != 0xFF, &tip, rt); nx++;
                if (k > 0) ride_rebuild(g, g->selected);
            }
            if (vid) {                                       /* code 14 de la fiche d'origine : le film de l'attraction */
                k = theme_push(g, cx0 + nx * (pw + gap), ly, pw, IC_VIDEO, T("FILM"), 0xFF8E6BD4u, 1, &tip, T("Voir le film de présentation de l'attraction"));
                if (k > 0 && movie_start(g, 2, o->model, g->selected)) close = 1;
            }
        }
        ly += 48;
        }
        ui_text(u, x + wdt / 2, ly, 13, FONT_REGULAR, COL_MUTED, ALIGN_CENTER, "%s", tip ? tip : T("Survolez une commande pour son nom"));
        ly += 22;
        if (g->ride_details) {                           /* écran de statistiques (0x0E → 0x35F21(6)) */
            snprintf(v, sizeof v, "%ld", (long)o->carried); stat_line(g, x + 18, ly, lw, T("Passagers transportés"), v, COL_TEXT); ly += 22;
            snprintf(v, sizeof v, "%d", o->nrides); stat_line(g, x + 18, ly, lw, T("Tours effectués"), v, COL_TEXT); ly += 22;
            snprintf(v, sizeof v, "%d / %d", (int)o->wear, 2 * w->r_rel[o->model]); stat_line(g, x + 18, ly, lw, T("Usure (destruction au-delà)"), v, COL_TEXT); ly += 22;
            snprintf(v, sizeof v, "%d", w->r_rel[o->model]); stat_line(g, x + 18, ly, lw, T("Fiabilité"), v, COL_TEXT); ly += 22;
            snprintf(v, sizeof v, "%d.%d", w->r_version[o->model] / 10, w->r_version[o->model] % 10); stat_line(g, x + 18, ly, lw, T("Version"), v, COL_TEXT); ly += 22;
        }
        int by = y + h - 50;
        if (!o->door || (!o->exitdoor && !track_mode(g, g->selected))) {
            if (ui_button(u, x + 18, by, wdt - 36, 36, T("Poser l'entrée et la sortie"), 15, 1)) {
                w->placing = (int16_t)g->selected; w->place_step = o->door ? 2 : 1; g->tool = TOOL_DOOR;
            }
        }
        else if (track_mode(g, g->selected) && ui_button(u, x + 18, by, wdt - 36, 36, g->rules.ride[o->model].mode == 4 ? T("Creuser la rivière") : g->rules.ride[o->model].mode == 6 ? T("Poser la voie") : T("Tracer la piste"), 15, 1)) {
            g->tool = TOOL_TRACK; g->track_ride = g->selected; g->track_model = o->model; close = 1;
        }
    } else if (o->cls == CL_SHOP) {
        const ShopModel *m = &g->rules.shop[o->model];
        int md = o->model;
        snprintf(v, sizeof v, "%ld", (long)o->served); stat_line(g, x + 18, ly, lw, m->cat == 8 ? T("Parties") : T("Clients servis"), v, COL_TEXT); ly += 26;
        if (m->cat == 8) { snprintf(v, sizeof v, "%ld", (long)o->prizes); stat_line(g, x + 18, ly, lw, T("Lots gagnés"), v, COL_TEXT); ly += 26; }
        if (m->stock >= 0 && m->stock < NSTOCK) {
            snprintf(v, sizeof v, "%d à %d", w->park.stock[m->stock].qty, w->park.stock[m->stock].cost);
            stat_line(g, x + 18, ly, lw, T("Stock (prix d'achat)"), v, w->park.stock[m->stock].qty ? COL_TEXT : COL_BAD);
        } else { snprintf(v, sizeof v, "%d", w->s_value[md]); stat_line(g, x + 18, ly, lw, m->cat == 8 ? T("Valeur du lot") : T("Coût de revient"), v, COL_TEXT); }
        ly += 32;
        ui_text(u, x + 18, ly, 13, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, T("Réglages communs à toutes les boutiques de ce type"));
        ly += 24;
        snprintf(v, sizeof v, "%d", w->s_price[md]);
        int sv = w->s_price[md];
        int phi = w->s_value[md] * 4 > 200 ? w->s_value[md] * 4 : 200;     /* curseur jusqu'à 4 × la valeur (998 au plus, comme le jeu) */
        if (phi < sv) phi = sv;
        if (phi > 998) phi = 998;
        if (slider_row(g, 300, x + 18, ly, lw, T("Prix de vente"), v, &sv, 0, phi, 1)) w->s_price[md] = (int16_t)sv;
        ly += 48;
        if (m->seas_type != 6 && m->cat != 8) {
            static const int SEAS_LANG = 285;
            nice_name(v, sizeof v, lang(g, SEAS_LANG + w->s_seas[md]));
            sv = w->s_seas[md];
            if (slider_row(g, 301, x + 18, ly, lw, T("Assaisonnement"), v, &sv, 0, 4, 1)) w->s_seas[md] = (int16_t)sv;
            ly += 48;
        }
        if (m->cat == 8) {
            snprintf(v, sizeof v, "%d %%", w->s_chance[md]);
            sv = w->s_chance[md];
            if (slider_row(g, 302, x + 18, ly, lw, T("Chance de gagner"), v, &sv, 1, 100, 1)) w->s_chance[md] = (int16_t)sv;
            ly += 48;
            snprintf(v, sizeof v, "%d", w->s_value[md]);
            sv = w->s_value[md];
            if (slider_row(g, 303, x + 18, ly, lw, T("Valeur du lot"), v, &sv, 400, 4000, 400)) w->s_value[md] = (int16_t)sv;
            ly += 48;
        }
        if (ui_button(u, x + wdt - 158, y + h - 50, 140, 36, T("Démolir"), 15, 1)) { g->dem_obj = g->selected; close = 1; }
        if (ui_button(u, x + 18, y + h - 50, 140, 36, T("Panneau"), 15, 0)) { g->sign_target = g->selected; g->tool = TOOL_SIGN; toast(g, T("Cliquez une allée ; recliquez pour tourner la flèche")); }
    } else if (o->cls == CL_TOILET) {
        const DecorModel *d = &g->rules.decor[o->model];
        snprintf(v, sizeof v, "%ld / %d", (long)o->served, d->qmax); stat_line(g, x + 18, ly, lw, T("Saleté"), v, o->served > d->qmax / 2 ? COL_BAD : COL_TEXT); ly += 26;
        if (ui_button(u, x + wdt - 158, y + h - 50, 140, 36, T("Démolir"), 15, 1)) { g->dem_obj = g->selected; close = 1; }
    } else if (o->cls == CL_STAFF) {
        const StaffType *t = &g->rules.staff[o->type];
        int months = (w->clock - o->built) / MONTH;
        snprintf(v, sizeof v, T("%d mois"), months); stat_line(g, x + 18, ly, lw, T("Ancienneté"), v, COL_TEXT); ly += 26;
        snprintf(v, sizeof v, "%d", o->salary);
        {   /* +0x9A, comme la fiche d'origine (écrans 7..10) : ± 2, de la paie de base du type à 6000 */
            int k = stepper(g, x + 18, ly, lw, T("Salaire de l'employé"), v);
            if (k < 0 && g->rules.staff[o->type].salary + 1 < o->salary) o->salary -= 2;
            if (k > 0) o->salary = (int16_t)(o->salary < 5999 ? o->salary + 2 : 6000);
        }
        ly += 30;
        snprintf(v, sizeof v, T("%d / mois"), w->park.wage[o->type]); stat_line(g, x + 18, ly, lw, T("Paie du type (négociée)"), v, COL_GOLD); ly += 26;
        if (o->state == S_STRIKE_GO || o->state == S_STRIKE || o->state == S_STRIKE_BACK) { stat_line(g, x + 18, ly, lw, T("État"), o->state == S_STRIKE_BACK ? T("Reprend le travail") : T("En grève"), COL_BAD); ly += 26; }
        const char *lab = t->cat == SC_MECHANIC ? T("Attractions réparées") : t->cat == SC_ARTIST ? T("Visiteurs divertis") : t->cat == SC_CLEANER ? T("Saletés ramassées") : T("Intrus arrêtés");
        snprintf(v, sizeof v, "%d", o->count_b); stat_line(g, x + 18, ly, lw, lab, v, COL_TEXT); ly += 26;
        if (t->cat == SC_CLEANER && o->count_c) { snprintf(v, sizeof v, "%d", o->count_c); stat_line(g, x + 18, ly, lw, T("Pelouse tondue"), v, COL_TEXT); ly += 26; }
        if (t->cat == SC_CLEANER) {          /* tournée (0x64387 : boutons 0x15 tracer, 0x11 effacer) */
            int np = 0; while (np < 8 && o->route[np] != -1) np++;
            int ready = o->state == S_CLN_SHOW || o->state == S_CLN_EDIT;
            if (np) snprintf(v, sizeof v, T("%d point%s"), np, np > 1 ? "s" : ""); else snprintf(v, sizeof v, T("aucune"));
            stat_line(g, x + 18, ly, lw, T("Tournée"), v, COL_TEXT); ly += 30;
            int bw2 = (wdt - 36 - 8) / 2;
            if (ui_button(u, x + 18, ly, bw2, 32, o->state == S_CLN_EDIT ? T("Terminer le tracé") : T("Tracer la tournée"), 14, o->state == S_CLN_EDIT ? 3 : 0)) {
                if (ready) { staff_route_edit(s, g->selected); if (o->state == S_CLN_EDIT) toast(g, T("Cliquez les allées à nettoyer, dans l'ordre (8 points au plus)")); }
                else toast(g, T("Un instant : il finit ce qu'il fait"));
            }
            if (ui_button(u, x + 18 + bw2 + 8, ly, bw2, 32, T("Effacer la tournée"), 14, 0) && ready) staff_route_clear(s, g->selected);
            ly += 40;
        }
        int busy = o->state >= 10 && o->state <= 16, bw3 = (wdt - 36 - 16) / 3;   /* trois boutons côte à côte */
        if (t->cat == SC_MECHANIC && o->state == S_MEC_IDLE &&
            ui_button(u, x + 18 + bw3 + 8, y + h - 50, bw3, 36, T("Envoyer…"), 15, 0)) {   /* outil 0x15 de l'original */
            g->send_staff = g->selected; g->lg_tool = 0x15; g->tool = TOOL_NONE; close = 1;
            toast(g, T("Cliquez l'attraction qu'il doit réparer · clic droit pour annuler"));
        }
        if (ui_button(u, x + 18, y + h - 50, bw3, 36, T("Prendre"), 15, 0)) {   /* la pince (outil 0x13 de l'original) */
            if (busy) toast(g, T("Il répare une attraction : impossible de le déplacer maintenant"));
            else if (pince_take(g, g->selected)) { g->tool = TOOL_NONE; close = 1; toast(g, T("Cliquez où le poser (allée ou herbe libre) · clic droit ou Échap pour annuler")); }
        }
        if (ui_button(u, x + wdt - 18 - bw3, y + h - 50, bw3, 36, T("Congédier"), 15, 1)) { g->w.route_edit = 0; fire_staff(s, g->selected); close = 1; }
    } else if (o->cls == CL_INTRUDER) {                  /* remake : ce que fait le voyou (états de 0x4C592..0x4DAD1) */
        static const char *ST[11] = { "", "Arrive par la route", "Escalade l'arrêt de bus", "Rôde dans les allées",
                                      "Remonte une file d'attente", "Sabote une attraction", "Cherche son chemin",
                                      "Expulsé du parc", "Escorté par un gardien", "Va voler une boutique", "Agresse un artiste" };
        const char *sv = o->state >= 1 && o->state <= 10 ? ST[o->state] : "?";
        stat_line(g, x + 18, ly, lw, T("Activité"), sv, o->state == 5 || o->state == 9 || o->state == 10 ? COL_BAD : COL_TEXT); ly += 26;
        if (o->state == 5 && o->link > 0 && w->o[o->link].cls == CL_RIDE) {
            char nm[64]; nice_name(nm, sizeof nm, mdl_name(g, 0, w->o[o->link].model));
            stat_line(g, x + 18, ly, lw, T("Attraction visée"), nm, COL_BAD); ly += 26;
        }
        stat_line(g, x + 18, ly, lw, T("Pris sur le fait"), (o->flags & 4) ? T("Oui") : T("Non"), (o->flags & 4) ? COL_BAD : COL_TEXT); ly += 30;
        text_wrap(u, x + 18, ly, lw, 13, FONT_REGULAR, COL_MUTED,
                  T("Un gardien l'arrête et l'expulse s'il le voit commettre un méfait. Plus de gardiens, moins de voyous."));
    } else if (o->cls == CL_PEEP) {
        const char *th = thought_text(g, o->bubble);
        if (*th) { ui_text(u, x + 18, ly, 15, FONT_BOLD, COL_ACCENT2, ALIGN_LEFT, "« %s »", th); ly += 28; }
        fmt_money(v, sizeof v, o->money); stat_line(g, x + 18, ly, lw, T("Argent"), v, COL_GOLD); ly += 26;
        snprintf(v, sizeof v, "%d", o->happy); stat_line(g, x + 18, ly, lw, T("Bonheur"), v, o->happy > w->park.happy_hi ? COL_GOOD : o->happy < w->park.happy_lo ? COL_BAD : COL_TEXT); ly += 26;
        snprintf(v, sizeof v, "%d / %d", o->food, o->drink); stat_line(g, x + 18, ly, lw, T("Faim / soif (réserves)"), v, COL_TEXT); ly += 26;
        snprintf(v, sizeof v, "%d", o->rides); stat_line(g, x + 18, ly, lw, T("Attractions faites"), v, COL_TEXT); ly += 26;
        snprintf(v, sizeof v, "%ld", (long)o->stay); stat_line(g, x + 18, ly, lw, T("Séjour"), v, COL_TEXT); ly += 26;
        snprintf(v, sizeof v, "%d", o->nausea); stat_line(g, x + 18, ly, lw, T("Nausée"), v, COL_TEXT); ly += 26;
        snprintf(v, sizeof v, "%d", o->state); stat_line(g, x + 18, ly, lw, T("État"), v, COL_MUTED); ly += 26;
        if (game_enh(g, E_PEEPINFO)) {                     /* amélioration : ce qu'il fait, ce qui le gêne */
            const Park *P = &w->park; char what[96] = "", nm[64] = "";
            int lk = o->link > 0 && o->link < MAX_OBJ ? o->link : 0;
            if (lk && w->o[lk].cls == CL_RIDE) nice_name(nm, sizeof nm, mdl_name(g, 0, w->o[lk].model));
            else if (lk && w->o[lk].cls == CL_SHOP) nice_name(nm, sizeof nm, mdl_name(g, 1, w->o[lk].model));
            switch (o->state) {
            case P_WALK: snprintf(what, sizeof what, "%s", T("Se promène")); break;
            case P_LOST: snprintf(what, sizeof what, "%s", T("Cherche son chemin")); break;
            case P_QWALK: case P_QWAIT: case P_QADV: snprintf(what, sizeof what, T("Fait la queue : %s"), nm); break;
            case P_RIDE: case P_BOAT: case P_KART: snprintf(what, sizeof what, T("Dans : %s"), nm); break;
            case P_SHOPGO: case P_SHOPWAIT: case P_SERVED: case P_GAME: snprintf(what, sizeof what, T("Achète : %s"), nm); break;
            case P_TOILGO: case P_TOILET: snprintf(what, sizeof what, "%s", T("Aux toilettes")); break;
            case P_LEAVE: case P_EXIT: case P_BUSQ: case P_BUS: snprintf(what, sizeof what, "%s", T("Rentre chez lui")); break;
            case P_STUCK: snprintf(what, sizeof what, "%s", T("Coincé : il ne trouve pas d'issue")); break;
            case P_VOMIT: snprintf(what, sizeof what, "%s", T("Malade")); break;
            case P_PAUSE: case P_FPAUSE: snprintf(what, sizeof what, "%s", T("Fait une pause")); break;
            default: snprintf(what, sizeof what, "%s", T("Occupé")); break;
            }
            ui_text(u, x + 18, ly + 4, 14, FONT_BOLD, COL_TEXT, ALIGN_LEFT, "%s", what); ly += 26;
            const char *why[6]; int nw = 0;
            if (o->food <= 1) why[nw++] = T("A faim");
            if (o->drink <= 1) why[nw++] = T("A soif");
            if (o->money < 400) why[nw++] = T("N'a presque plus d'argent");
            if (o->nausea > 6) why[nw++] = T("A mal au coeur");
            if (o->food > 4 || o->drink > 4) { if (nw < 6) why[nw++] = T("Cherche des toilettes"); }
            if (nw < 6 && o->stay >= P->nrides * 2000 && P->nrides) why[nw++] = T("A fait le tour du parc");
            if (!nw) { ui_text(u, x + 18, ly + 2, 13, FONT_REGULAR, COL_GOOD, ALIGN_LEFT, "%s", T("Rien ne le gêne")); ly += 22; }
            for (int k = 0; k < nw && k < 4; k++) { ui_text(u, x + 18, ly + 2, 13, FONT_REGULAR, COL_BAD, ALIGN_LEFT, "- %s", why[k]); ly += 22; }
        }
    } else {                  /* objet inattendu : de quoi le retrouver dans le code */
        snprintf(v, sizeof v, "%d", o->cls); stat_line(g, x + 18, ly, lw, T("Classe"), v, COL_TEXT); ly += 26;
        snprintf(v, sizeof v, "%d", o->state); stat_line(g, x + 18, ly, lw, T("État"), v, COL_TEXT); ly += 26;
        snprintf(v, sizeof v, T("%d,%d  (lien %d)"), o->x >> 8, o->y >> 8, o->link); stat_line(g, x + 18, ly, lw, T("Case"), v, COL_TEXT); ly += 26;
        snprintf(v, sizeof v, "%d", o->frame); stat_line(g, x + 18, ly, lw, T("Image"), v, COL_TEXT); ly += 26;
    }
    if (close) { g->selected = 0; g->w.route_edit = 0; }
}

/* Texte d'une bulle : légende 0xB7958 / 0xB79AD, chaînes du groupe 19 (0xD7B88) */
#define LG_THOUGHTS 19
static const char *thought_text(Game *g, int anim)
{
    const Rules *r = &g->rules;
    if (anim <= 0) return "";
    for (int k = 0; k < 2; k++)
        for (int n = 0; n < r->nthought[k]; n++)
            if (r->thought[k][n].anim == anim) return lang_group(&g->lang, LG_THOUGHTS, r->thought[k][n].text);
    return "";
}

/* « Signification des pensées » (0x36BFC / 0x398DF) : bonnes pensées à gauche, mauvaises à droite,
   catégorie (octet +4 → texte 0..5 du groupe 19) ; parts de visiteurs heureux / indécis / mécontents
   (textes 305-307, titres 308-310). Le nombre de visiteurs qui ont chaque bulle en ce moment est un ajout. */
static void ui_thoughts_window(Game *g)
{
    World *w = &g->w; Park *p = &w->park; const Rules *r = &g->rules;
    Ui *u = &g->ui;
    int wd = 900, h = 580, x = (UI_W - wd) / 2, y = TOP_H + 14, close = 0;
    if (h > UI_H - TOP_H - 4) h = UI_H - TOP_H - 4;
    if (wd > UI_W - 8) wd = UI_W - 8;
    ui_window(g, 4, &x, &y, wd, h, lang(g, 311), &close);
    /* humeur : trois barres lisibles, avec nombre et pourcentage */
    int tot = p->n_happy + p->n_meh + p->n_unhappy;
    static const uint32_t C3[3] = { 0xFF55BB55u, 0xFFEEBB33u, 0xFFDD4444u };
    int val[3] = { p->n_happy, p->n_meh, p->n_unhappy };
    int gx = x + 16, gy = y + 52, gw = wd - 32;
    ui_group(u, gx, gy, gw, 112, T("Humeur des visiteurs"));
    for (int k = 0; k < 3; k++) {
        int ry = gy + 18 + k * 30;
        ui_rect(u, gx + 16, ry + 2, 16, 16, 8, PL_BLACK); ui_rect(u, gx + 17, ry + 3, 14, 14, 7, C3[k]);
        ui_text(u, gx + 42, ry + 1, 15, FONT_BOLD, COL_TEXT, ALIGN_LEFT, "%s", lang(g, 305 + k));
        ui_progress(u, gx + 220, ry, gw - 360, 20, tot ? val[k] * 100 / tot : 0, C3[k]);
        ui_text(u, gx + gw - 16, ry + 1, 15, FONT_BOLD, COL_TEXT, ALIGN_RIGHT, "%d  (%d %%)", val[k], tot ? val[k] * 100 / tot : 0);
    }
    /* pensées : deux listes triées, la plus fréquente en haut */
    int cnt[2][32] = { { 0 } };
    for (int i = 1; i < MAX_OBJ; i++) {
        const Obj *o = &w->o[i];
        if (o->cls != CL_PEEP || !o->in_park || o->bubble_timer <= 0) continue;
        for (int k = 0; k < 2; k++) for (int n = 0; n < r->nthought[k]; n++) if (r->thought[k][n].anim == o->bubble) cnt[k][n]++;
    }
    for (int k = 0; k < 2; k++) {
        int bx = x + 16 + k * (wd - 32) / 2 + (k ? 8 : 0), bw = (wd - 32) / 2 - 8, by = gy + 132, bh = y + h - 16 - by;
        char t[64]; snprintf(t, sizeof t, lang(g, 308 + k), lang(g, 310));
        ui_group(u, bx, by, bw, bh, t);
        int ord[32], n = r->nthought[k], mx = 1;
        for (int i = 0; i < n; i++) { ord[i] = i; if (cnt[k][i] > mx) mx = cnt[k][i]; }
        for (int i = 1; i < n; i++) for (int j = i; j > 0 && cnt[k][ord[j]] > cnt[k][ord[j - 1]]; j--) { int tt = ord[j]; ord[j] = ord[j - 1]; ord[j - 1] = tt; }
        ui_frame(u, bx + 10, by + 14, bw - 20, bh - 24, 1, 0xFFFFFFFFu);
        int cy = by + 18;
        for (int i = 0; i < n && cy < by + bh - 30; i++) {
            int id = ord[i], c = cnt[k][id];
            if (i & 1) ui_rect(u, bx + 12, cy - 2, bw - 24, 22, 0, 0xFFEEEEF6u);      /* lignes alternées */
            if (g->thought_img[k][id] >= 0) ui_image_fit(u, g->thought_img[k][id], bx + 16, cy - 1, 26, 20);
            ui_text(u, bx + 48, cy + 1, 14, FONT_REGULAR, c ? COL_TEXT : 0xFF999999u, ALIGN_LEFT, "%s", lang_group(&g->lang, LG_THOUGHTS, r->thought[k][id].text));
            if (c) ui_rect(u, bx + bw - 110, cy + 5, 70 * c / mx > 2 ? 70 * c / mx : 2, 9, 0, k ? 0xFFDD4444u : 0xFF55BB55u);
            ui_text(u, bx + bw - 18, cy + 1, 14, FONT_BOLD, c ? COL_TEXT : 0xFF999999u, ALIGN_RIGHT, "%d", c);
            cy += 22;
        }
    }
    if (close) g->window = WIN_NONE;
}

/* Conseiller : dernier avis en grand, puis les précédents (fenêtre Platinum) */
static void ui_advisor_window(Game *g)
{
    Ui *u = &g->ui;
    int wd = 460, h = 440, x = 14, y = TOP_H + 14, close = 0;
    ui_window(g, 8, &x, &y, wd, h, T("Conseiller"), &close);
    int ix = x + 18, iy = y + 48;
    if (g->adv_img >= 0) ui_image(u, g->adv_img, ix - 2, iy - 6, 62, 74);   /* portrait d'origine */
    else {
    /* icône : grande bulle de dialogue à la Mac OS */
    ui_rect(u, ix, iy, 48, 34, 10, PL_BLACK); ui_rect(u, ix + 2, iy + 2, 44, 30, 8, 0xFFFFFFE8u);
    for (int k = 0; k < 8; k++) { ui_rect(u, ix + 12 - k / 2, iy + 33 + k, 4 + (k < 6 ? 2 : 0), 1, 0, PL_BLACK); if (k < 5) ui_rect(u, ix + 13 - k / 2, iy + 32 + k, 3, 1, 0, 0xFFFFFFE8u); }
    for (int k = 0; k < 3; k++) ui_rect(u, ix + 12 + k * 10, iy + 15, 5, 5, 2, 0xFF333399u);
    }
    const char *cur = g->adv_hn ? g->adv_hist[0] : T("Rien à signaler pour le moment. Je vous préviendrai si quelque chose ne va pas dans le parc.");
    int th = text_wrap(u, x + 84, y + 50, wd - 104, 15, FONT_BOLD, COL_TEXT, cur);
    int gy = y + 50 + (th > 70 ? th : 70) + 16;
    ui_group(u, x + 14, gy, wd - 28, y + h - 14 - gy, T("Messages précédents"));
    int ly = gy + 16;
    for (int k = 1; k < g->adv_hn && ly < y + h - 40; k++) {
        ui_text(u, x + 26, ly, 12, FONT_BOLD, 0xFF666666u, ALIGN_LEFT, "%d %s", g->adv_hday[k], T(MONTHS[g->adv_hmon[k]]));
        ly += 16;
        ly += text_wrap(u, x + 26, ly, wd - 66, 13, FONT_REGULAR, COL_TEXT, g->adv_hist[k]) + 4;
        if (k + 1 < g->adv_hn) { ui_etched_line(u, x + 26, ly, wd - 66); ly += 6; }
    }
    if (g->adv_hn <= 1) ui_text(u, x + 26, ly, 13, FONT_REGULAR, 0xFF888888u, ALIGN_LEFT, T("Aucun"));
    g->adv_unread = 0;
    if (close) g->adv_open = 0;
}

/* Nouveauté de la recherche : fenêtre avec l'image et le nom, et où la trouver */
static void ui_news_window(Game *g)
{
    World *w = &g->w;
    if (w->nnews <= 0) return;
    if (g->no_news_popup) { w->nnews = 0; return; }   /* option : comportement d'origine, seule l'icône clignote */
    Ui *u = &g->ui;
    int kind = w->news_kind[0], model = w->news_model[0], img = -1;
    const char *name = "", *where = "";
    int placeable = 0;
    for (int i = 0; i < g->ndefs; i++) {
        const ItemDef *d = &g->defs[i];
        int k = (d->kind == ITEM_RIDE || d->kind == ITEM_LOOP) ? 1 : d->kind == ITEM_SHOP ? 2 : (d->kind == ITEM_TREE || d->kind == ITEM_TOILET || d->kind == ITEM_FENCE || d->kind == ITEM_LAKE) ? 3 : 0;
        if (k == kind && d->model == model) { img = d->image; name = d->name; placeable = 1; break; }
    }
    char nm[64];
    if (!placeable) {
        int l = kind == 1 ? g->rules.ride[model].lang : kind == 2 ? g->rules.shop[model].lang : g->rules.decor[model].lang;
        nice_name(nm, sizeof nm, lang(g, l)); name = nm;
    }
    where = kind == 1 ? T("Elle est dans le menu « Attractions ».") : kind == 2 ? T("Elle est dans le menu « Boutiques ».") : T("Il est dans « Allées & équipements ».");
    int wd = 420, h = 300, x = (UI_W - wd) / 2, y = (UI_H - h) / 2, close = 0;
    ui_window(g, 7, &x, &y, wd, h, kind == 1 ? T("Nouvelle attraction") : kind == 2 ? T("Nouvelle boutique") : T("Nouvel équipement"), &close);
    ui_frame(u, x + 20, y + 46, 120, 100, 1, PL_WELL);
    if (img >= 0) ui_image_fit(u, img, x + 26, y + 52, 108, 88);
    ui_text(u, x + 156, y + 56, 18, FONT_BOLD, COL_TEXT, ALIGN_LEFT, "%s", name);
    ui_text(u, x + 156, y + 86, 14, FONT_REGULAR, COL_TEXT, ALIGN_LEFT, "%s", w->park.mode == 2 ? T("La recherche vient de la mettre au point.") : T("Elle vient d'arriver sur le marché."));
    ui_text(u, x + 156, y + 108, 14, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s", placeable ? where : T("Pas encore posable dans le remake."));
    if (ui_button(u, x + wd - 130, y + h - 60, 100, 34, T("OK"), 16, 1) || close) {
        for (int k = 1; k < w->nnews; k++) { w->news_kind[k - 1] = w->news_kind[k]; w->news_model[k - 1] = w->news_model[k]; }
        w->nnews--;
    }
}

/* Écran de négociation 0x44EA5 : en thème OpenTP, une fenêtre avec la scène d'origine (MNEG / MHAND, ng_scene) ;
   en Legacy, l'écran plein cadre d'origine (lf_negot).
   Les règles (barre, minuterie de 620 images, 10 tours de l'adversaire, ±0,2 % par image) sont celles du jeu. */
static int held_in(Ui *u, int x, int y, int w, int h) { return (u->down & 1) && u->mx >= x && u->mx < x + w && u->my >= y && u->my < y + h; }

static void pct_str(char *b, size_t n, int v) { snprintf(b, n, "%s%d,%d %%", v < 0 ? "-" : v > 0 ? "+" : "", abs(v) / 10, abs(v) % 10); }

static void lang_line(Game *g, char *dst, size_t n, int id, int a, int b)
{
    char f[160], nm[200]; snprintf(f, sizeof f, lang(g, id), a, b); snprintf(nm, sizeof nm, "%s", f); sentence_case(nm);
    for (char *c = nm; *c; c++) if (*c == '.' && c[1] >= '0' && c[1] <= '9' && c > nm && c[-1] >= '0' && c[-1] <= '9') *c = ',';
    snprintf(dst, n, "%s", nm);
}

static void ui_negot_window(Game *g)
{
    Sim *s = &g->sim; World *w = &g->w; Negot *n = &w->neg; Park *p = &w->park;
    Ui *u = &g->ui;
    ui_block(u, 0, 0, UI_W, UI_H);
    ui_rect(u, 0, 0, UI_W, UI_H, 0, 0x50000000u);
    /* la scène d'origine (0x44EA5, ng_scene) en tête de la fenêtre, sous elle les commandes du remake */
    int scene = ng_load(g);
    double sc = (UI_H - 20 - 44 - 210) / 400.0; if (sc > 0.9) sc = 0.9; if (sc < 0.5) sc = 0.5;
    int sw = scene ? (int)(640 * sc) : 0, sh = scene ? (int)(400 * sc) : 0;
    int wd = sw + 56 > 640 ? sw + 56 : 640, h = 44 + (scene ? sh + 14 : 0) + 210, x = (UI_W - wd) / 2, y = (UI_H - h) / 2, close = 0;
    if (y < 4) y = 4;
    char title[80]; nice_name(title, sizeof title, lang(g, n->kind == 2 ? 540 : 541));
    ui_window(g, 9, &x, &y, wd, h, title, &close);
    int lx = x + 28, lw = wd - 56, ly = y + 48;
    const char *them = n->kind == 2 ? T("Le syndicat") : T("Les fournisseurs");
    int dir = 0;
    if (!n->result) {
        int bwid = 150, by = ly + (scene ? sh + 14 : 0) + 34;
        if (held_in(u, lx, by, bwid, 40) || g->held[K_LEFT]) dir = -1;
        if (held_in(u, lx + lw - bwid, by, bwid, 40) || g->held[K_RIGHT]) dir = 1;
        int res = negot_frame(s, dir);
        if (res && g->music) { music_stop(g->music); music_sfx(g->music, res == 1 ? 0x0C : 0x27, 1); }   /* 0x44EA5 : échec GRPBOO2, accord HURRAY1 */
    }
    if (g->music) music_tempo(g->music, (0x26C - n->timer) / 8 + 60);   /* 0x80E40 : la musique accélère */
    if (scene) {
        lf_begin(g);
        ng_scene(g, dir, 0);
        static int img = -1;
        if (img < 0) { ImageRGBA im = { 640, 400, calloc(640 * 400, 4) }; img = im.px ? ui_add_image(u, im) : -1; }
        if (img >= 0) {
            uint32_t *d = u->images[img].px;
            for (int i = 0; i < 640 * 400; i++) { const uint8_t *c = &NEGPAL.rgb[LF.px[i] * 3]; d[i] = 0xFF000000u | (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2]; }
            u->img_rev[img]++;
            int ix = x + (wd - sw) / 2;
            ui_rect(u, ix - 2, ly - 2, sw + 4, sh + 4, 0, PL_BLACK);
            ui_image(u, img, ix, ly, sw, sh);
        }
        ly += sh + 14;
    } else {
        ui_text(u, lx, ly, 14, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s",
                n->kind == 2 ? T("Le syndicat réclame une augmentation de salaire pour tout le personnel.")
                             : T("Vos fournisseurs veulent augmenter le prix des marchandises."));
        ly += 30;
    }
    char a[32], b[32]; pct_str(a, sizeof a, n->offer); pct_str(b, sizeof b, n->demand);
    if (!n->result) {
        ui_text(u, lx, ly, 15, FONT_BOLD, 0xFF2F5FBFu, ALIGN_LEFT, T("Votre offre : %s"), a);
        ui_text(u, lx + lw, ly, 15, FONT_BOLD, 0xFFB0402Au, ALIGN_RIGHT, "%s : %s", them, b);
        ly += 34;
        int bwid = 150;
        ui_bevel_button(u, lx, ly, bwid, 40, T("<  Baisser"), 16, dir < 0);
        ui_bevel_button(u, lx + lw - bwid, ly, bwid, 40, T("Monter  >"), 16, dir > 0);
        /* humeur de l'adversaire (0x44EA5 : 6 paliers du rapprochement, ceux de l'animation des mains) */
        int close_pct = 100 - (n->demand - n->offer) * 100 / (n->max - n->floor);
        static const char *MOOD[6] = { "Intraitable", "Très ferme", "Ferme", "Hésitant", "Presque d'accord", "Prêt à signer" };
        int m = close_pct < 0x15 ? 0 : close_pct < 0x29 ? 1 : close_pct < 0x38 ? 2 : close_pct < 0x47 ? 3 : close_pct < 0x56 ? 4 : 5;
        ui_text(u, x + wd / 2, ly + 2, 13, FONT_REGULAR, COL_MUTED, ALIGN_CENTER, "%s :", them);
        ui_text(u, x + wd / 2, ly + 20, 16, FONT_BOLD, COL_TEXT, ALIGN_CENTER, "%s", MOOD[m]);
        ly += 52;
        ui_text(u, lx, ly, 13, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, T("Temps restant"));
        ui_progress(u, lx + 120, ly, lw - 120, 16, n->timer * 100 / 0x26C, n->timer < 124 ? 0xFFE0705Au : 0xFF6FB36Fu);
        ly += 28;
        ui_text(u, lx, ly, 12, FONT_REGULAR, COL_MUTED, ALIGN_LEFT,
                T("Montez votre offre jusqu'à la demande pour conclure. %s"),
                n->kind == 2 ? T("Sans accord, le personnel se met en grève.") : T("Sans accord, vos livraisons sont suspendues."));
        return;
    }
    char l1[200] = "", l2[200] = "";
    if (n->result == 1) {
        lang_line(g, l1, sizeof l1, n->kind == 2 ? 553 : 555, 0, 0);
        lang_line(g, l2, sizeof l2, n->kind == 2 ? 554 : 556, 0, 0);
    } else if (n->kind == 2) {
        if (n->offer < 0) lang_line(g, l1, sizeof l1, 542, -(n->offer / 10), abs(n->offer % 10));
        else if (n->offer == 0) lang_line(g, l1, sizeof l1, 545, 0, 0);
        else { lang_line(g, l1, sizeof l1, 543, 0, 0); lang_line(g, l2, sizeof l2, 544, n->offer / 10, n->offer % 10); }
    } else {
        if (n->offer < 0) lang_line(g, l1, sizeof l1, 550, -(n->offer / 10), abs(n->offer % 10));
        else if (n->offer == 0) lang_line(g, l1, sizeof l1, 552, 0, 0);
        else lang_line(g, l1, sizeof l1, 551, n->offer / 10, n->offer % 10);
    }
    ui_text(u, x + wd / 2, ly, 16, FONT_BOLD, n->result == 1 ? 0xFFB0402Au : COL_TEXT, ALIGN_CENTER, "%s", l1);
    if (l2[0]) { ly += 24; ui_text(u, x + wd / 2, ly, 16, FONT_BOLD, n->result == 1 ? 0xFFB0402Au : COL_TEXT, ALIGN_CENTER, "%s", l2); }
    if (n->result == 2 && n->kind == 2) {
        char t[200]; ly += 30;
        lang_line(g, t, sizeof t, 546, p->neg_mec, 0); ui_text(u, x + wd / 2, ly, 14, FONT_REGULAR, COL_TEXT, ALIGN_CENTER, "%s", t); ly += 20;
        lang_line(g, t, sizeof t, 547, p->neg_cln, 0); ui_text(u, x + wd / 2, ly, 14, FONT_REGULAR, COL_TEXT, ALIGN_CENTER, "%s", t); ly += 20;
        lang_line(g, t, sizeof t, 548, p->neg_min_art, 0); ui_text(u, x + wd / 2, ly, 14, FONT_REGULAR, COL_TEXT, ALIGN_CENTER, "%s", t);
    }
    if (ui_button(u, x + wd - 160, y + h - 52, 130, 36, T("Continuer"), 16, 1) || close) { negot_close(s); NG_on = 0; if (g->music) music_tempo(g->music, 100); }
}

/* Nom d'un parc (0x4C50B) : le parc du joueur, sinon le nom LANG (groupe 1, J+1) de la fiche */
static const char *rival_name(Game *g, int k, char *buf, size_t n)
{
    if (k == 0) { snprintf(buf, n, "%s", g->w.park.park_name[0] ? g->w.park.park_name : T("Votre parc")); return buf; }
    if (k > 0 && k < NPLAYERS) nice_name(buf, n, lang_group(&g->lang, 1, g->w.riv.J[k][1]));
    else snprintf(buf, n, T("Parc %d"), k);
    return buf;
}

static int32_t rget32(const uint8_t *b, int o) { int32_t v; memcpy(&v, b + o, 4); return v; }
static int16_t rget16(const uint8_t *b, int o) { int16_t v; memcpy(&v, b + o, 2); return v; }

/* Bourse : l'écran 0x4B56C, données et règles 1 pour 1, présentation du thème OpenTP.
   - Ligne du joueur (0x4BDD6) : rang « %02d » (J+0x95), nom (0x4C50B), solde J+10 − J+0xE, actions disponibles de
     son parc (K+0x60, « %03d »), cours « %5d » (K+0x66). Valeur globale (LANG 6:71) = Σ J0+0xA3+2k × cours de la
     fiche k (K de J+2).
   - Liste de droite (0x4C167, LANG 6:66) : chaque fiche active (K de même numéro), cours, icônes de tendance (675 / 677
     hausse / baisse contre K+0x6A quand K+0x72 < capitalisation < K+0x6E, 678 si K+0x72 ≥ capitalisation, 676 si
     capitalisation ≥ K+0x6E ; capitalisation = K+0x62 / 10 × cours) et d'actions (682 : il en reste à vendre,
     679 : il a des actions du joueur, 680 : le joueur a des siennes). Choix d'une fiche seulement en simulation
     globale (0xD66F1 = 2) ; le choix 0xB93B9 est gardé d'une ouverture à l'autre (STK_sel).
   - Fiche choisie : ses actionnaires (J+0xA3 + 2 × fiche, au-dessus, LANG 6:69), sa ligne (actions disponibles
     K+0x60), ce qu'elle possède (LANG 6:70, en dessous).
   - Acheter : K+0x60 = 0 → LANG 6:76 ; cours < solde → son 0x1E et ordre 0x2E (0x4A571) ; sinon LANG 6:75.
     Vendre : aucune action → LANG 6:74 ; sinon son 0x1A et ordre 0x30 (0x4AAF1). Refus : son 0x1F, message
     pendant 200 images (0x7C16C). Hors simulation globale : LANG 6:58 en permanence. Sortie : son 0x19. */
static int STK_img[8] = { -2, -2, -2, -2, -2, -2, -2, -2 };
static int stk_icon(Game *g, int a)                               /* 675..682 → image */
{
    int k = a - 675; if (k < 0 || k > 7) return -1;
    if (STK_img[k] == -2) { ImageRGBA im; STK_img[k] = anim_to_rgba(&im, &g->spr, &g->anim, &g->pal, anim_first(&g->anim, a)) == 0 ? ui_add_image(&g->ui, im) : -1; }
    return STK_img[k];
}
static void stk_draw_icon(Game *g, int a, int x, int y)
{
    int im = stk_icon(g, a); if (im < 0) return;
    ui_image(&g->ui, im, x, y, g->ui.images[im].w * 2, g->ui.images[im].h * 2);
}
static const char *stk_name(Game *g, int k, char *b, size_t n) { return rival_name(g, k, b, n); }
static void stk_row(Game *g, int x, int y, int w, int k, int shares, uint32_t col, int bold)   /* 0x4BDD6 */
{
    Ui *u = &g->ui; const Rivals *R = &g->w.riv; char t[64], nm[64];
    ui_text(u, x, y, 14, FONT_REGULAR, col, ALIGN_LEFT, "%02d", (uint16_t)rget16(R->J[k], 0x95));
    ui_text(u, x + 44, y, 14, bold ? FONT_BOLD : FONT_REGULAR, col, ALIGN_LEFT, "%s", stk_name(g, k, nm, sizeof nm));
    fmt_money(t, sizeof t, rget32(R->J[k], 10) - rget32(R->J[k], 0xE)); ui_text(u, x + w - 170, y, 14, FONT_REGULAR, col, ALIGN_RIGHT, "%s", t);
    ui_text(u, x + w - 100, y, 14, FONT_REGULAR, col, ALIGN_RIGHT, "%03d", (uint16_t)shares);
    fmt_money(t, sizeof t, rget32(R->K[k], 0x66)); ui_text(u, x + w, y, 14, FONT_BOLD, col, ALIGN_RIGHT, "%s", t);
}
static void ui_stock_window(Game *g)
{
    Sim *s = &g->sim; World *w = &g->w; Rivals *R = &w->riv; Ui *u = &g->ui;
    int full = w->park.mode == 2;                                 /* 0xD66F1 == 2 */
    char t[200], nm[64], v[48];
    rivals_sync_in(s);
    if (STK_sel == -2) STK_sel = (int8_t)g->rules.tab[0xB93B9 - 0xB0000];
    if (STK_sel != -1 && (STK_sel < 0 || STK_sel >= NPLAYERS || !R->J[STK_sel][0])) STK_sel = -1;
    int rows = 0; for (int k = 0; k < NPLAYERS; k++) if (R->J[k][0]) rows++;
    int wd = 980, lw = 560, h = 120 + (rows > 16 ? rows : 16) * 24 + 90, x = (UI_W - wd) / 2, y = 52, close = 0;
    if (h > UI_H - 60) h = UI_H - 60;
    ui_window(g, 10, &x, &y, wd, h, T("Bourse"), &close);
    if (close) { g->window = WIN_NONE; if (g->music) music_sfx(g->music, 0x19, 1); return; }
    if (g->winshade[10]) return;
    g->click_snd = 0x19;
    int lx = x + 20, ly = y + 48, rx = x + 20 + lw + 30, rw = wd - lw - 70;
    /* --- à gauche : en-têtes, le joueur, puis la fiche choisie --- */
    nice_name(t, sizeof t, lang_group(&g->lang, 6, 67)); ui_text(u, lx, ly, 12, FONT_BOLD, COL_MUTED, ALIGN_LEFT, "%s", t);
    ui_text(u, lx + 44, ly, 12, FONT_BOLD, COL_MUTED, ALIGN_LEFT, "%s", T("Parc"));
    nice_name(t, sizeof t, lang_group(&g->lang, 6, 68)); ui_text(u, lx + lw - 170, ly, 12, FONT_BOLD, COL_MUTED, ALIGN_RIGHT, "%s", t);
    ui_text(u, lx + lw - 100, ly, 12, FONT_BOLD, COL_MUTED, ALIGN_RIGHT, "%s", T("Actions"));
    ui_text(u, lx + lw, ly, 12, FONT_BOLD, COL_MUTED, ALIGN_RIGHT, "%s", T("Cours"));
    ly += 20; ui_etched_line(u, lx, ly - 4, lw);
    int hp = (uint16_t)rget16(R->J[0], 2) % NPLAYERS;
    stk_row(g, lx, ly, lw, 0, rget16(R->K[hp], 0x60), 0xFF2F5FBFu, 1);
    ly += 34;
    if (STK_sel != -1) {
        int sel = STK_sel, n = 0;
        for (int j = 0; j < NPLAYERS; j++) {                       /* ses actionnaires (au-dessus de sa ligne) */
            if (!R->J[j][0]) continue;
            int q = rget16(R->J[j], 0xA3 + sel * 2);
            if (!q) continue;
            stk_row(g, lx, ly, lw, j, q, COL_TEXT, 0); ly += 22; n++;
            if (n >= 8) break;
        }
        nice_name(t, sizeof t, lang_group(&g->lang, 6, 69));
        ui_text(u, lx, ly + 2, 13, FONT_BOLD, 0xFF5A6E0Cu, ALIGN_LEFT, "%s %s", t, stk_name(g, sel, nm, sizeof nm));
        ly += 26;
        ui_rect(u, lx - 6, ly - 4, lw + 12, 24, 0, 0x30F0C040u);
        stk_row(g, lx, ly, lw, sel, rget16(R->K[sel], 0x60), COL_TEXT, 1);
        ly += 28;
        nice_name(t, sizeof t, lang_group(&g->lang, 6, 70));
        ui_text(u, lx, ly, 13, FONT_BOLD, 0xFFA03C3Cu, ALIGN_LEFT, "%s %s", stk_name(g, sel, nm, sizeof nm), t);
        ly += 24; n = 0;
        for (int j = 0; j < NPLAYERS; j++) {                       /* ce qu'elle possède (en dessous) */
            if (!R->J[j][0]) continue;
            int q = rget16(R->J[sel], 0xA3 + j * 2);
            if (!q) continue;
            stk_row(g, lx, ly, lw, j, q, COL_TEXT, 0); ly += 22; n++;
            if (n >= 8) break;
        }
        if (full) {                                                /* acheter / vendre (0x4B56C) */
            int by = y + h - 92, msg = 0;
            if (ui_button(u, lx, by, 160, 34, T("Acheter"), 15, 1)) {
                u->clicks = 0;
                if (rget16(R->K[sel], 0x60) == 0) msg = 0x4C;
                else if (rget32(R->K[sel], 0x66) < rget32(R->J[0], 10) - rget32(R->J[0], 0xE)) { if (g->music) music_sfx(g->music, 0x1E, 1); rivals_share_cmd(s, sel, 1); }
                else msg = 0x4B;
            }
            if (ui_button(u, lx + 176, by, 160, 34, T("Vendre"), 15, 0)) {
                u->clicks = 0;
                if (rget16(R->J[0], 0xA3 + sel * 2) == 0) msg = 0x4A;
                else { if (g->music) music_sfx(g->music, 0x1A, 1); rivals_share_cmd(s, sel, 0); }
            }
            if (msg) { STK_msg = msg; STK_cnt = 200; if (g->music) music_sfx(g->music, 0x1F, 1); }
        }
    } else ui_text(u, lx, ly, 13, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s", full ? T("Choisissez un parc dans la liste de droite.") : "");
    /* --- à droite : la liste des parcs (0x4C167) --- */
    nice_name(t, sizeof t, lang_group(&g->lang, 6, 66));
    ui_text(u, rx, y + 48, 12, FONT_BOLD, COL_MUTED, ALIGN_LEFT, "%s", t);
    long total = 0;
    for (int k = 0; k < NPLAYERS; k++)
        if (rget16(R->J[0], 0xA3 + k * 2) != 0 && R->J[k][0])
            total += (long)(uint16_t)rget16(R->J[0], 0xA3 + k * 2) * rget32(R->K[(uint16_t)rget16(R->J[k], 2) % NPLAYERS], 0x66);
    nice_name(t, sizeof t, lang_group(&g->lang, 6, 71)); fmt_money(v, sizeof v, total);
    ui_text(u, rx, y + 68, 13, FONT_REGULAR, COL_TEXT, ALIGN_LEFT, "%s :", t);
    ui_text(u, rx + rw, y + 68, 14, FONT_BOLD, COL_GOLD, ALIGN_RIGHT, "%s", v);
    int ry = y + 96; ui_etched_line(u, rx, ry - 6, rw);
    for (int k = 0; k < NPLAYERS && ry < y + h - 60; k++) {
        if (!R->J[k][0]) continue;
        const uint8_t *K = R->K[k];
        int hov = full && ui_hover(u, rx - 6, ry - 3, rw + 12, 24);
        if (hov && u->pressed) { STK_sel = k; u->clicks++; u->pressed = 0; }
        if (STK_sel == k) ui_rect(u, rx - 6, ry - 3, rw + 12, 24, 0, 0x30F0C040u);
        else if (hov) ui_rect(u, rx - 6, ry - 3, rw + 12, 24, 0, 0x14000000u);
        uint32_t col = STK_sel == k ? 0xFF000000u : k == 0 ? 0xFF2F5FBFu : COL_TEXT;
        ui_text(u, rx, ry, 14, STK_sel == k ? FONT_BOLD : FONT_REGULAR, col, ALIGN_LEFT, "%s", stk_name(g, k, nm, sizeof nm));
        int32_t price = rget32(K, 0x66), cap = ((uint16_t)rget16(K, 0x62) / 10) * price;
        int a = -1;
        if (cap < rget32(K, 0x6E)) { if (rget32(K, 0x72) < cap) { if (rget32(K, 0x6A) < price) a = 675; else if (price < rget32(K, 0x6A)) a = 677; } else a = 678; }
        else a = 676;
        int ix = rx + rw - 150;
        if (a >= 0) stk_draw_icon(g, a, ix, ry - 2);
        int his = rget16(R->J[k], 0xA3) != 0, mine = rget16(R->J[0], 0xA3 + k * 2) != 0;
        if (rget16(K, 0x60) != 0) stk_draw_icon(g, 682, ix + 34, ry - 2);
        if (his) stk_draw_icon(g, 679, ix + 52, ry - 2);
        if (mine) stk_draw_icon(g, 680, ix + 70, ry - 2);
        fmt_money(v, sizeof v, price); ui_text(u, rx + rw, ry, 14, FONT_BOLD, col, ALIGN_RIGHT, "%s", v);
        ry += 24;
    }
    /* --- bandeau des messages (0x7C16C) --- */
    const char *m = STK_msg ? lang_group(&g->lang, 6, STK_msg) : !full ? lang_group(&g->lang, 6, 58) : NULL;
    if (m) {
        nice_name(t, sizeof t, m);
        ui_rect(u, x + 12, y + h - 46, wd - 24, 30, 0, 0xFF000000u);
        ui_text(u, x + 22, y + h - 39, 14, FONT_BOLD, 0xFFFFFFFFu, ALIGN_LEFT, "%s", t);
    }
    if (STK_msg && --STK_cnt <= 0) STK_msg = 0;
}

/* Récompenses de fin d'année (écran 0x77A55 refait) : textes LANG 694..725 */
static void lang_sentence(Game *g, char *dst, size_t n, int id)
{
    snprintf(dst, n, "%s", lang(g, id)); sentence_case(dst);
}

/* Enchère 0x7B73E : 1 860 images ; premier joueur assez riche (0x73EE8) qui enchérit : prix payé = prix courant,
   prix courant + 10 % (0x7C128) ; 186 images sans offre → « une fois », un autre peut surenchérir ; 372 → adjugé. */
static void auction_step(Game *g)
{
    Sim *s = &g->sim;
    if (g->auc_done || !g->auc_left) { g->auc_done = 1; return; }
    if (g->auc_bidder < 0) {
        int b = rivals_next_bidder(s, (int32_t)g->auc_price, g->auc_bidder);
        if (b >= 0) { g->auc_bidder = b; g->auc_paid = g->auc_price; g->auc_last = g->auc_left; g->auc_price += g->auc_price / 10; }
    } else {
        int ph = (g->auc_last - g->auc_left) / 0xBA;
        if (ph == 1) {
            int b = rivals_next_bidder(s, (int32_t)g->auc_price, g->auc_bidder);
            if (b >= 0 && 8 < g->auc_left) { g->auc_bidder = b; g->auc_paid = g->auc_price; g->auc_last = g->auc_left; g->auc_price += g->auc_price / 10; }
        } else if (ph >= 2) { g->auc_done = 1; return; }
    }
    if (--g->auc_left == 0) g->auc_done = 1;
}

/* 0x7401C, au début : après 12 ans (horloge > 0x2327F), si le terrain n'est pas racheté (J+0x221), « VOULEZ-VOUS
   RACHETER VOTRE TERRAIN POUR %d » (LANG 601), prix = impôt du pays (0xB7B47, gonflé par 0x51111) × 4 096 / 50 ; oui :
   J+0x221 = 1, payé en catégorie 0x19, puis « %s ACHETE SON TERRAIN AU PAYS SUIVANT: %s » (LANG 602). Plus d'impôts
   locaux ensuite (0x51111). Le remake pose la question juste avant le tic de fin d'année, la simulation arrêtée. */
static int land_price(Game *g)
{
    econ_world_init(&g->sim);
    int c = g->w.park.country; if (c < 0 || c >= 32) c = 0;
    return (int)((uint32_t)(uint16_t)g->w.c_tax[c] * 0x1000 / 0x32);
}
static int land_due(Game *g)
{
    uint32_t nc = g->w.clock + 1;
    return g->screen == SCREEN_GAME && nc % YEAR == 0 && nc > 0x2327F && !g->w.riv.J[0][0x221] && g->land_asked != (int)(nc / YEAR);
}
static void land_answer(Game *g, int yes)
{
    g->land_ask = 0; g->land_asked = (int)((g->w.clock + 1) / YEAR);
    if (!yes) return;
    int pr = land_price(g);
    g->w.riv.J[0][0x221] = 1;
    ledger(&g->sim, 0x19, -pr);
    char nm[64], cn[64] = "", t[200];
    lg_pname(g, 0, nm, sizeof nm);
    if (g->w.park.country >= 0 && g->w.park.country < g->rules.ncountry) snprintf(cn, sizeof cn, "%s", lang_group(&g->lang, 21, g->rules.country[g->w.park.country].name));
    snprintf(t, sizeof t, lang(g, 602), nm, cn); sentence_case(t);
    toast(g, t);
}
/* 0x1803C (vue, état 0) : double-clic sur une case → l'outil de ce qui y est. Base du modèle = type − forme (0xB44DC).
   Arrêt de bus (case 0x88) → écran 0x54 ; haie (0xB44D9 & 1) : décor d'outil 1 de même base ; lac (& 0x800) : outil
   0xC ; puis, sans sens unique sur la case (ou outil sens unique déjà pris) : allée (& 2, sauf outil sens unique),
   file (& 8), petit décor posé sur la case (outil 7) ; case à sens unique : l'outil sens unique. */
static void dbl_click(Game *g, int x, int y)
{
    const Rules *R = &g->rules; Tile *t = tile_at(&g->sim, x, y);
    if (!t) return;
    int type = t->type, pr = R->props[type], base = type - R->shape[type], def = -1;
    int cur_ow = g->tool == TOOL_ITEM && g->tool_def >= 0 && g->defs[g->tool_def].kind == ITEM_ONEWAY;
    if (type == 0x88) g->bus_ask = 1;
    if (pr & 1) for (int m = 0; m < R->ndecor; m++) if (R->decor[m].tool == 1 && (R->decor[m].id & 255) == base) def = game_find_def(g, ITEM_FENCE, m);
    if (pr & 0x800) for (int m = 0; m < R->ndecor; m++) if (R->decor[m].tool == 0xC && (R->decor[m].id & 255) == base) def = game_find_def(g, ITEM_LAKE, m);
    if (!(t->flags & TF_ONEWAY) || cur_ow) {
        if ((pr & 2) && !cur_ow) def = game_find_def(g, ITEM_PATH, 0);
        if (pr & 8) def = game_find_def(g, ITEM_QUEUE, 0);
        if (t->dmodel) { int d = game_find_def(g, ITEM_TREE, t->dmodel - 1); if (d >= 0) def = d; }
    } else def = game_find_def(g, ITEM_ONEWAY, 0);
    if (def >= 0) { pince_release(g, 1); g->lg_tool = 0; select_tool(g, TOOL_ITEM, def); g->cat = g->defs[def].cat; }
}
/* 0x78CEF (écran 0x54) : si une amélioration est trouvée (K+0x49 + 1 < K+0x4A), LANG 301 (places, prix 0xB78CC /
   0xB787C) ; oui → bus suivant (K+0x48 / 0x49), payé en catégorie 0x14 ; sinon rien. */
static void bus_box(Game *g)
{
    Park *p = &g->w.park; int l = p->bus_level + 1;
    if (!(l < p->up_level) || l > 19) { g->bus_ask = 0; return; }
    char t[200]; snprintf(t, sizeof t, lang(g, 301), g->rules.bus_cap[l], (int)g->rules.bus_price[l]);
    int r = 0;
    if (g->legacy) {
        lf_geom(g);
        lmx = (int)((g->ui.mx - LFX) / LFS); lmy = (int)((g->ui.my - LFY) / LFS); lmpress = g->land_press;
        r = lf_yesno(g, "", t); lmpress = 0;
    } else {
        Ui *u = &g->ui; u->pressed = g->land_press;
        ui_block(u, 0, 0, UI_W, UI_H); ui_rect(u, 0, 0, UI_W, UI_H, 0, 0x50000000u);
        int wd = 520, h = 180, x = (UI_W - wd) / 2, y = (UI_H - h) / 2, close = 0;
        ui_window(g, 9, &x, &y, wd, h, T("Bus"), &close);
        sentence_case(t); text_wrap(u, x + 28, y + 56, wd - 56, 16, FONT_BOLD, COL_TEXT, t);
        if (ui_button(u, x + wd - 260, y + h - 56, 110, 36, T("Oui"), 16, 1)) r = 1;
        else if (ui_button(u, x + wd - 140, y + h - 56, 110, 36, T("Non"), 16, 0) || close) r = -1;
    }
    if (!r) return;
    g->bus_ask = 0;
    if (r == 1) { p->bus_level = (int16_t)l; p->bus_cap = g->rules.bus_cap[l]; ledger(&g->sim, 0x14, -g->rules.bus_price[l]); }
}
/* ordre 0x3A (0x50CCD cas 6, « RECOMMENCER ») : le menu met la graine du moment dans l'ordre (0xD4420 / 0xD4422), l'exécuteur
   (0x2DD42) la remet dans 0xD3AF4 puis appelle 0x19EEE : monde à zéro, le joueur garde son pays (0xB7B52) ; argent = 0xD6718
   (0x1A2CA : solde au départ du parc, terrain déjà payé), prêt de la moitié en Globale si aucun parc vendu (0xD671C) ;
   B+0x3E = 0x468 + (2 − éco) × 500 (pas la formule de l'achat 0x32186). Ici l'ordre s'exécute aussitôt : le hasard
   continue donc de la même valeur. Bug d'origine corrigé : 0x19EEE remet aussi Globale (0xD66F1 = 2), 25 concurrents
   (0xD66F0 = 0xB7F8B) et le niveau Moyen (0xD66F5 = 1) ; on garde les réglages du parc en cours. */
static long restart_bal(Game *g)                                /* 0xD6718 recalculé (sauvegardes d'avant la v43) */
{
    const Park *p = &g->w.park; const Rules *r = &g->rules;
    long m = r->start_money[p->difficulty < 0 || p->difficulty > 2 ? 1 : p->difficulty];
    if (p->country >= 0 && p->country < r->ncountry) m -= (long)r->country[p->country].land * 100000;
    return m;
}
/* réglages et noms du formulaire (0xD66F0.., 0xD6690, 0xD66D0) repris du parc en cours : après un chargement, les champs
   new_* / np_* de Game ne sont pas ceux de la partie */
static void keep_settings(Game *g)
{
    const Park *p = &g->w.park;
    g->new_mode = p->mode; g->new_diff = p->difficulty; g->new_vis = p->visitors; g->new_rivals = p->rivals; g->new_force = p->rival_force;
    g->form_init = 1;
    snprintf(g->np_park, sizeof g->np_park, "%s", p->park_name); snprintf(g->np_name, sizeof g->np_name, "%s", p->owner);
    snprintf(g->np_nick, sizeof g->np_nick, "%s", p->nick);
}
static void restart_park(Game *g)
{
    const Park *p = &g->w.park;
    keep_settings(g);
    g->sel_country = p->country; g->carry = -1;
    memcpy(g->owned, p->owned, sizeof g->owned); g->nparks = p->nparks;
    g->restart = 1;
    game_new(g);
}
static void quit_box(Game *g)                                    /* 0x142B6 : LANG 593, oui → menu principal ; 2 : LANG 631 (recommencer) */
{
    int r = 0, rs = g->quit_ask == 2;
    if (g->legacy) {
        lf_geom(g);
        lmx = (int)((g->ui.mx - LFX) / LFS); lmy = (int)((g->ui.my - LFY) / LFS); lmpress = g->land_press;
        r = lf_yesno(g, "", lang(g, rs ? 631 : 593)); lmpress = 0;
    } else {
        Ui *u = &g->ui; u->pressed = g->land_press;
        ui_block(u, 0, 0, UI_W, UI_H); ui_rect(u, 0, 0, UI_W, UI_H, 0, 0x50000000u);
        int wd = 480, h = 160, x = (UI_W - wd) / 2, y = (UI_H - h) / 2, close = 0; char t[160];
        ui_window(g, 9, &x, &y, wd, h, rs ? T("Recommencer") : T("Quitter"), &close);
        snprintf(t, sizeof t, "%s", lang(g, rs ? 631 : 593)); sentence_case(t);
        text_wrap(u, x + 28, y + 56, wd - 56, 16, FONT_BOLD, COL_TEXT, t);
        if (ui_button(u, x + wd - 260, y + h - 56, 110, 36, T("Oui"), 16, 1)) r = 1;
        else if (ui_button(u, x + wd - 140, y + h - 56, 110, 36, T("Non"), 16, 0) || close) r = -1;
    }
    if (r) g->quit_ask = 0;
    if (r == 1 && rs) restart_park(g);
    else if (r == 1) { g->screen = SCREEN_MENU; g->ui.focus = 0; }
}
static void mbox_box(Game *g)                                    /* écran 0x56 : 0x78F89(B+0x1B1, 0) */
{
    lf_geom(g);
    lmx = (int)((g->ui.mx - LFX) / LFS); lmy = (int)((g->ui.my - LFY) / LFS); lmpress = g->land_press;
    if (lf_yesno(g, g->mbox, "")) g->mbox[0] = 0;
    lmpress = 0;
}
static void lg_land(Game *g)                                    /* Legacy : la boîte 0x78F89 sur le parc */
{
    lf_geom(g);
    lmx = (int)((g->ui.mx - LFX) / LFS); lmy = (int)((g->ui.my - LFY) / LFS); lmpress = g->land_press;
    char t[160]; snprintf(t, sizeof t, lang(g, 601), land_price(g));
    int r = lf_yesno(g, "", t);
    lmpress = 0;
    if (r) land_answer(g, r == 1);
}
static void ui_land_window(Game *g)                             /* thème OpenTP */
{
    Ui *u = &g->ui; u->pressed = g->land_press;
    ui_block(u, 0, 0, UI_W, UI_H);
    ui_rect(u, 0, 0, UI_W, UI_H, 0, 0x50000000u);
    int wd = 520, h = 190, x = (UI_W - wd) / 2, y = (UI_H - h) / 2, close = 0;
    ui_window(g, 9, &x, &y, wd, h, T("Terrain"), &close);
    char t[160]; snprintf(t, sizeof t, lang(g, 601), land_price(g)); sentence_case(t);
    text_wrap(u, x + 28, y + 56, wd - 56, 16, FONT_BOLD, COL_TEXT, t);
    ui_text(u, x + 28, y + 100, 13, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s", T("Un terrain racheté ne paie plus d'impôts locaux."));
    if (ui_button(u, x + wd - 260, y + h - 56, 110, 36, T("Oui"), 16, 1)) land_answer(g, 1);
    else if (ui_button(u, x + wd - 140, y + h - 56, 110, 36, T("Non"), 16, 0) || close) land_answer(g, 0);
}

/* fin de l'enchère (0x7B73E → 0x7C36D) : règlement, puis parc suivant ou victoire */
static void auction_finish(Game *g)
{
    g->auc_on = 0; AU_on = 0;
    if (g->auc_bidder < 0) return;
    Park *p = &g->w.park;
    keep_settings(g);                                     /* le parc suivant garde noms et réglages (0x1A2CA : 0xD6690 / 0xD66D0) */
    g->carry = rivals_settle_sale(&g->sim, g->auc_bidder, (int32_t)g->auc_paid);
    memcpy(g->owned, p->owned, sizeof g->owned); g->nparks = p->nparks;
    int c = p->country;
    if (c >= 0 && c < 32) { if (!g->owned[c]) g->nparks++; if (g->owned[c] < 255) g->owned[c]++; }
    g->aw_seen = p->aw_year;
    int all = 1; for (int i = 0; i < g->rules.ncountry; i++) if (!g->owned[i]) all = 0;
    if (all) {                                            /* 0x5C04F(1) : tous les pays possédés */
        if (!movie_start(g, 1, 0, 0)) {
            g->carry = -1; memset(g->owned, 0, sizeof g->owned); g->nparks = 0;
            g->screen = SCREEN_MENU; toast(g, T("Victoire : vous avez eu un parc dans chaque pays du monde !"));
        }
        return;
    }
    g->sel_country = -1;
    for (int i = 0; i < g->rules.ncountry; i++) if (!g->owned[i] && (long)g->rules.country[i].land * 100000 <= g->carry) { g->sel_country = i; break; }
    if (g->sel_country < 0) for (int i = 0; i < g->rules.ncountry; i++) if (!g->owned[i]) { g->sel_country = i; break; }
    g->screen = SCREEN_WORLD; g->hover_country = -1;
}

/* thème OpenTP : la scène d'origine (au_scene) en tête de la fenêtre, les commandes du remake dessous */
/* thème OpenTP : la carte du monde d'origine (wm_scene) dans une fenêtre */
static void ui_worldmap_window(Game *g)
{
    Ui *u = &g->ui;
    ui_block(u, 0, 0, UI_W, UI_H);
    ui_rect(u, 0, 0, UI_W, UI_H, 0, 0x50000000u);
    double sc = (UI_H - TOP_H - 8 - 62) / 400.0; if (sc > 1.6) sc = 1.6; if (sc < 0.5) sc = 0.5;
    if (640 * sc > UI_W - 60) sc = (UI_W - 60) / 640.0;
    int sw = (int)(640 * sc), sh = (int)(400 * sc), wd = sw + 28, h = sh + 62, x = (UI_W - wd) / 2, y = (UI_H - h) / 2, close = 0;
    if (y < 4) y = 4;
    ui_window(g, 9, &x, &y, wd, h, T("Carte du monde"), &close);
    lf_begin(g); lf_scene_mouse(g, x + 14, y + 48, sw, sh);
    if (wm_scene(g) || close) g->wm_on = 0;
    lf_scene_show(g, &WMPAL, x + 14, y + 48, sw, sh);
    lmpress = 0;
}
static void ui_auction_window(Game *g)
{
    g->click_snd = 0x25;   /* 0x7B73E : BUTTON6 à chaque clic */
    Ui *u = &g->ui;
    ui_block(u, 0, 0, UI_W, UI_H);
    ui_rect(u, 0, 0, UI_W, UI_H, 0, 0x50000000u);
    int scene = au_load(g);
    double sc = (UI_H - TOP_H - 8 - 44 - 14 - 176) / 400.0; if (sc > 0.9) sc = 0.9; if (sc < 0.5) sc = 0.5;
    int sw = scene ? (int)(640 * sc) : 0, sh = scene ? (int)(400 * sc) : 0;
    int wd = sw + 56 > 620 ? sw + 56 : 620, h = 44 + (scene ? sh + 14 : 0) + 176, x = (UI_W - wd) / 2, y = (UI_H - h) / 2, close = 0;
    if (y < 4) y = 4;
    char t[160], m[48];
    lang_sentence(g, t, sizeof t, 162);
    ui_window(g, 9, &x, &y, wd, h, t, &close);
    int adv = 0;
    if (!g->auc_done) { auction_step(g); adv = 1; }
    int lx = x + 28, ly = y + 48;
    if (scene) {
        int ix = x + (wd - sw) / 2;
        lf_begin(g); lf_scene_mouse(g, ix, ly, sw, sh);
        if (lmpress || lmrpress) {                                /* 0x7B73E : BUTTON6 à chaque clic, case d'arrêt */
            if (g->music) music_sfx(g->music, 0x25, 0);
            if (!g->auc_done && lmx > 0x22B && lmx < 0x268 && lmy > 0x163 && lmy < 0x182) g->auc_done = 1;
            lmpress = lmrpress = 0;
        }
        au_scene(g, adv); lf_scene_show(g, &g->pal, ix, ly, sw, sh);
        ly += sh + 14;
    }
    fmt_money(m, sizeof m, g->auc_bidder >= 0 ? g->auc_paid : g->auc_price);
    ui_text(u, lx, ly, 14, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s", g->auc_bidder >= 0 ? T("Dernière offre") : T("Mise à prix"));
    ui_text(u, lx, ly + 18, 24, FONT_BOLD, COL_GOLD, ALIGN_LEFT, "%s", m);
    if (g->auc_bidder >= 0) {
        char nm[64]; lg_pname(g, g->auc_bidder, nm, sizeof nm);   /* 0x4C50B : nom du joueur */
        ui_text(u, lx + 260, ly, 14, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s", T("Enchérisseur"));
        ui_text(u, lx + 260, ly + 20, 16, FONT_BOLD, COL_TEXT, ALIGN_LEFT, "%s", nm);
    } else ui_text(u, lx + 260, ly + 20, 15, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s", g->auc_done ? T("Aucun acheteur.") : T("En attente d'un acheteur…"));
    ly += 56;
    if (g->auc_bidder >= 0) {
        int ph = (g->auc_last - g->auc_left) / 0xBA;
        if (g->auc_done) { snprintf(t, sizeof t, lang(g, 586), (int)g->auc_paid); sentence_case(t); }
        else lang_sentence(g, t, sizeof t, ph >= 1 ? 585 : 584);
        ui_text(u, x + wd / 2, ly, 20, FONT_BOLD, g->auc_done ? COL_GOOD : COL_BAD, ALIGN_CENTER, "%s", t);
    }
    ly += 30;
    ui_progress(u, lx, ly, wd - 56, 12, g->auc_left * 100 / 0x744, 0xFF6FB36Fu);
    if (!g->auc_done) {
        if (ui_button(u, x + wd - 180, y + h - 52, 150, 36, T("Arrêter"), 15, 0)) g->auc_done = 1;   /* 0x7B73E : clic → fin */
        return;
    }
    if (ui_button(u, x + wd - 180, y + h - 52, 150, 36, T("Continuer"), 16, 1) || close) auction_finish(g);
}

static void ui_awards_sell(Game *g, int x, int y, int wd, int h, int lx);
static void ui_awards_window(Game *g)
{
    g->click_snd = 0x1A;   /* 0x7401C : BUTTON3 */
    Park *p = &g->w.park; Ui *u = &g->ui;
    ui_block(u, 0, 0, UI_W, UI_H);
    ui_rect(u, 0, 0, UI_W, UI_H, 0, 0x50000000u);
    char title[64]; snprintf(title, sizeof title, T("Récompenses de l'année %d"), p->aw_year);
    int close = 0;
    if (aw_load(g)) {                                             /* la scène d'origine (0x7401C) en tête de la fenêtre */
        aw_open(g);
        double sc = (UI_H - TOP_H - 8 - 44 - 14 - 130 - 86) / 400.0; if (sc > 0.9) sc = 0.9; if (sc < 0.45) sc = 0.45;
        int sw = (int)(640 * sc), sh = (int)(400 * sc), wd = sw + 56 > 760 ? sw + 56 : 760, h = 44 + sh + 14 + 130 + 86, x = (UI_W - wd) / 2, y = (UI_H - h) / 2;
        if (y < 4) y = 4;
        ui_window(g, 11, &x, &y, wd, h, title, &close);
        int ix = x + (wd - sw) / 2, iy = y + 48;
        lf_begin(g); lf_scene_mouse(g, ix, iy, sw, sh);
        /* OpenTP : les deux boutons de la scène (page, fin : 0x238..0x268, 0x148..0x186) sont remplacés par ceux
           de la fenêtre ; leur clic est ignoré et leur dessin recouvert par le pilier juste au-dessus */
        if (lmpress && lmx >= 0x234 && lmx <= 0x26C && lmy >= 0x144 && lmy <= 0x18A) lmpress = 0;
        if (aw_scene(g, 1) && !g->auc_confirm && !g->auc_on) g->aw_seen = p->aw_year;
        {   /* le pilier descend jusqu'au sol : cannelures répétées, puis son pied (0x12C..0x142) posé en bas */
            int oy = LF_c400 ? 40 : 0, x0 = 0x232, x1 = 0x26E, n = x1 - x0;
            int f0 = 0x104 + oy, f1 = 0x12C + oy, l0 = 0x12C + oy, lh = 0x16, end = 0x18C + oy;
            static uint8_t foot[0x16][0x3C];
            for (int r = 0; r < lh; r++) memcpy(foot[r], &LF.px[(l0 + r) * 640 + x0], (size_t)n);
            for (int yy = l0; yy < end - lh && yy < 480; yy++) memcpy(&LF.px[yy * 640 + x0], &LF.px[(f0 + (yy - l0) % (f1 - f0)) * 640 + x0], (size_t)n);
            for (int r = 0; r < lh && end - lh + r < 480; r++) memcpy(&LF.px[(end - lh + r) * 640 + x0], foot[r], (size_t)n);
        }
        lf_scene_show(g, &AWPAL, ix, iy, sw, sh);
        {   /* détails de fin d'année (0x7C36D) : deux colonnes de cinq lignes, cette année / l'an dernier */
            int ty = iy + sh + 14, cw = (wd - 56 - 24) / 2;
            for (int c = 0; c < 2; c++) {
                int cx = x + 28 + c * (cw + 24);
                ui_text(u, cx + cw - 110, ty, 12, FONT_BOLD, COL_MUTED, ALIGN_RIGHT, "%s", T("Cette année"));
                ui_text(u, cx + cw, ty, 12, FONT_BOLD, COL_MUTED, ALIGN_RIGHT, "%s", T("L'an dernier"));
                for (int r = 0; r < 5; r++) {
                    int k = c * 5 + r, ry = ty + 20 + r * 21; char lb[80], a[40], b[40];
                    nice_name(lb, sizeof lb, lang(g, 529 + 80 + k));
                    fmt_money(a, sizeof a, g->w.ye_now[k]); fmt_money(b, sizeof b, g->w.ye_last[k]);
                    if (r) ui_rect(u, cx, ry - 3, cw, 1, 0, 0x20000000u);
                    ui_text(u, cx, ry, 13, FONT_REGULAR, COL_TEXT, ALIGN_LEFT, "%s", lb);
                    ui_text(u, cx + cw - 110, ry, 13, FONT_BOLD, COL_TEXT, ALIGN_RIGHT, "%s", a);
                    ui_text(u, cx + cw, ry, 13, FONT_REGULAR, COL_MUTED, ALIGN_RIGHT, "%s", b);
                }
            }
        }
        char m[48]; fmt_money(m, sizeof m, p->aw_prize);
        ui_text(u, x + 28, y + h - 60, 17, FONT_BOLD, COL_GOLD, ALIGN_LEFT, T("Prime totale : %s"), m);
        {   /* remplace le bouton « page » de la scène : classement ⇄ coupes */
            const char *lb = AW_page ? T("Classements par catégorie") : T("Voir les coupes");
            int bw = ui_text_width(u, lb, 13, FONT_BOLD) + 28;
            if (ui_button(u, x + 28, y + h - 32, bw, 24, lb, 13, 0)) { AW_page = AW_page ? 0 : 0xE; AW_pop = 0; if (g->music) music_sfx(g->music, 0x1A, 0); }
            if (AW_page) ui_text(u, x + 28 + bw + 12, y + h - 26, 12, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s", T("Cliquez sur une coupe pour lire son diplôme."));
        }
        ui_awards_sell(g, x, y, wd, h, x + 28);
        if (!g->auc_confirm && (ui_button(u, x + wd - 160, y + h - 60, 130, 36, T("Continuer"), 16, 1) || close)) g->aw_seen = p->aw_year;
        return;
    }
    int wd = 760, h = 440, x = (UI_W - wd) / 2, y = (UI_H - h) / 2;
    ui_window(g, 11, &x, &y, wd, h, title, &close);
    int lx = x + 28, ly = y + 56;
    static const int TXT[5] = { 694, 695, 707, 696, 697 };      /* sécurité, popularité, technologie, mise en place, ambiance */
    char a[200], b[200];
    for (int k = 0; k < 5; k++) {
        lang_sentence(g, a, sizeof a, TXT[k]);
        int gr = p->aw[k];
        if (gr) { lang_sentence(g, b, sizeof b, 720 + gr); }
        else snprintf(b, sizeof b, "—");
        ui_text(u, lx, ly, 15, FONT_REGULAR, COL_TEXT, ALIGN_LEFT, "%s", a);
        ui_text(u, x + wd - 28, ly, 15, FONT_BOLD, gr == 1 ? COL_GOOD : gr >= 4 ? COL_BAD : COL_TEXT, ALIGN_RIGHT, "%s", gr ? b : "—");
        ly += 34;
    }
    ui_etched_line(u, lx, ly, wd - 56); ly += 16;
    int any = 0;
    if (p->aw[6]) {                                               /* montagnes russes : 698 + 700 / 701 / 703 (702 « et ») + 699 */
        char t[300]; int n = snprintf(t, sizeof t, "%s", lang(g, 698)), first = 1;
        static const int CT[3] = { 700, 701, 703 };
        int bits[3] = { p->aw[6] & 1, p->aw[6] & 2, p->aw[6] & 4 }, cnt = !!bits[0] + !!bits[1] + !!bits[2], done = 0;
        for (int k = 0; k < 3; k++) if (bits[k]) {
            done++;
            n += snprintf(t + n, sizeof t - (size_t)n, "%s%s", first ? " " : done == cnt ? T(" ET ") : ", ", lang(g, CT[k]));
            first = 0;
        }
        snprintf(t + n, sizeof t - (size_t)n, " %s", lang(g, 699)); sentence_case(t);
        ui_text(u, lx, ly, 15, FONT_BOLD, COL_GOOD, ALIGN_LEFT, "%s", t); ly += 28; any = 1;
    }
    static const int FL[3][2] = { { 7, 711 }, { 8, 715 }, { 5, 716 } };
    for (int k = 0; k < 3; k++) if (p->aw[FL[k][0]]) { lang_sentence(g, a, sizeof a, FL[k][1]); ui_text(u, lx, ly, 15, FONT_BOLD, COL_GOOD, ALIGN_LEFT, "%s", a); ly += 28; any = 1; }
    if (!any) { ui_text(u, lx, ly, 14, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, T("Aucun record mondial cette année.")); ly += 28; }
    char m[48]; fmt_money(m, sizeof m, p->aw_prize);
    ui_text(u, lx, y + h - 50, 17, FONT_BOLD, COL_GOLD, ALIGN_LEFT, T("Prime totale : %s"), m);
    ui_awards_sell(g, x, y, wd, h, lx);
    if (!g->auc_confirm && (ui_button(u, x + wd - 160, y + h - 60, 130, 36, T("Continuer"), 16, 1) || close)) g->aw_seen = p->aw_year;
}
static void ui_awards_sell(Game *g, int x, int y, int wd, int h, int lx)
{
    Ui *u = &g->ui;
    if (!g->auc_on && rivals_can_sell(&g->sim)) {                 /* 0x7C36D : « cliquez ici pour vendre le parc » */
        char pr[48], lb[96]; fmt_money(pr, sizeof pr, rivals_sale_price(&g->sim));
        snprintf(lb, sizeof lb, T("Vendre le parc (mise à prix %s)"), pr);
        if (g->auc_confirm) {
            char q[160]; lang_sentence(g, q, sizeof q, 627);
            ui_text(u, lx, y + h - 100, 14, FONT_BOLD, COL_BAD, ALIGN_LEFT, "%s", q);
            if (ui_button(u, x + wd - 420, y + h - 60, 110, 36, T("Oui"), 16, 0)) {
                g->auc_on = 1; AU_on = 0; g->auc_confirm = 0; g->auc_done = 0; g->auc_bidder = -1; g->auc_left = 0x744; g->auc_last = 0;
                g->auc_price = rivals_sale_price(&g->sim); g->auc_paid = 0;
            }
            if (ui_button(u, x + wd - 300, y + h - 60, 110, 36, T("Non"), 16, 0)) g->auc_confirm = 0;
        } else if (ui_button(u, x + wd - 440, y + h - 60, 260, 36, lb, 14, 0)) g->auc_confirm = 1;
    }
}

/* Graphiques (écran des graphiques d'origine refait, onglet de la fenêtre Finances) : historique P->hist sur
   12 mois / 12 ans / 48 ans. Plusieurs séries peuvent être superposées : courbes ; une seule : barres.
   Les visiteurs ont leur propre échelle (à droite) quand ils sont superposés à des montants. */
static void draw_graphs(Game *g, int x, int y, int wd, int h)
{
    Park *p = &g->w.park; Ui *u = &g->ui;
    static const char *K[7] = { "Recettes", "Dépenses", "Entrées", "Boutiques", "Salaires", "Argent", "Visiteurs" };
    static const uint32_t KC[7] = { 0xFF2E8B57u, 0xFFC0392Bu, 0xFF2F6FBFu, 0xFFB8860Bu, 0xFF8E44ADu, 0xFF1A5276u, 0xFFD35400u };
    static const char *SC[3] = { "12 mois", "12 ans", "48 ans" };
    if (!g->graph_mask) g->graph_mask = 1;
    int lx = x, ly = y, bw = (wd - 6 * 4) / 7;
    for (int k = 0; k < 7; k++) {                       /* séries : boutons à bascule avec pastille de couleur */
        int on = g->graph_mask >> k & 1, bx = lx + k * (bw + 4);
        if (ui_bevel_button(u, bx, ly, bw, 26, "", 12, on)) {
            g->graph_mask ^= 1 << k;
            if (!g->graph_mask) g->graph_mask = 1 << k;
        }
        ui_rect(u, bx + 6, ly + 9, 9, 9, 4, on ? KC[k] : 0xFFBBBBBBu);
        ui_text(u, bx + 20, ly + 6, 12, FONT_BOLD, on ? COL_TEXT : COL_MUTED, ALIGN_LEFT, "%s", K[k]);
    }
    ly += 32;
    for (int k = 0; k < 3; k++) if (ui_bevel_button(u, lx + k * 84, ly, 80, 24, SC[k], 13, g->graph_scale == k)) g->graph_scale = k;
    int nsel = 0, money = 0, vis = g->graph_mask >> 6 & 1;
    for (int k = 0; k < 7; k++) if (g->graph_mask >> k & 1) { nsel++; if (k < 6) money = 1; }
    ui_text(u, lx + wd, ly + 5, 12, FONT_REGULAR, COL_MUTED, ALIGN_RIGHT, "%s", nsel > 1 ? T("Courbes superposées") : T("Cliquez plusieurs séries pour comparer"));
    ly += 34;
    int dual = money && vis;                            /* visiteurs sur l'axe de droite */
    int gx = lx + 66, gy = ly, gw = wd - 66 - (dual ? 50 : 0), gh = h - (ly - y) - 22;
    ui_frame(u, gx, gy, gw, gh, 1, 0xFFFFFFFFu);
    int32_t lo[2] = { 0, 0 }, hi[2] = { 1, 1 };
    for (int k = 0; k < 7; k++) {
        if (!(g->graph_mask >> k & 1)) continue;
        int ax = dual && k == 6;
        for (int i = 0; i < 12; i++) { int32_t v = p->hist[k][g->graph_scale][i]; if (v > hi[ax]) hi[ax] = v; if (v < lo[ax]) lo[ax] = v; }
    }
    for (int a = 0; a < 2; a++) {                       /* bornes rondes */
        int32_t span = hi[a] - lo[a], step = 1; while (step * 10 < span) step *= 10;
        if (step > 1) { hi[a] = (hi[a] + step - 1) / step * step; lo[a] = lo[a] < 0 ? -((-lo[a] + step - 1) / step * step) : 0; }
    }
    #define GY(a, v) (gy + 4 + (int)((int64_t)(gh - 8) * (hi[a] - (v)) / (hi[a] - lo[a] ? hi[a] - lo[a] : 1)))
    for (int k = 0; k <= 4; k++) {                      /* graduations */
        int yy = gy + 4 + (gh - 8) * k / 4;
        ui_rect(u, gx + 2, yy, gw - 4, 1, 0, 0xFFE8E8E8u);
        char m[32]; int32_t val = hi[0] - (int32_t)((int64_t)(hi[0] - lo[0]) * k / 4);
        if (!money) snprintf(m, sizeof m, "%d", val); else fmt_money(m, sizeof m, val);
        ui_text(u, gx - 6, yy - 7, 11, FONT_REGULAR, COL_MUTED, ALIGN_RIGHT, "%s", m);
        if (dual) { int32_t v2 = hi[1] - (int32_t)((int64_t)(hi[1] - lo[1]) * k / 4); ui_text(u, gx + gw + 6, yy - 7, 11, FONT_REGULAR, KC[6], ALIGN_LEFT, "%d", v2); }
    }
    if (lo[0] < 0) ui_rect(u, gx + 2, GY(0, 0), gw - 4, 1, 0, 0xFF888888u);
    int cw = (gw - 16) / 12;
    for (int k = 0; k < 7; k++) {
        if (!(g->graph_mask >> k & 1)) continue;
        int ax = dual && k == 6;
        const int32_t *v = p->hist[k][g->graph_scale];
        if (nsel == 1) {                                /* une série : barres en relief */
            int zero = GY(ax, 0);
            for (int i = 0; i < 12; i++) {
                int bx = gx + 8 + i * cw + 3, bwid = cw - 6, top = GY(ax, v[i]);
                int y0 = v[i] >= 0 ? top : zero, y1 = v[i] >= 0 ? zero : top;
                if (y1 - y0 < 1) continue;
                ui_rect(u, bx, y0, bwid, y1 - y0, 2, v[i] < 0 ? 0xFFC0392Bu : KC[k]);
                ui_rect(u, bx + 1, y0 + 1, 3, y1 - y0 - 2 > 0 ? y1 - y0 - 2 : 0, 1, 0x50FFFFFFu);
            }
        } else {                                        /* plusieurs : courbes avec points */
            for (int i = 0; i < 12; i++) {
                int px = gx + 8 + i * cw + cw / 2, py = GY(ax, v[i]);
                if (i) { int qx = gx + 8 + (i - 1) * cw + cw / 2, qy = GY(ax, v[i - 1]); ic_line(u, qx, qy, px, py, 3, KC[k]); }
            }
            for (int i = 0; i < 12; i++) { int px = gx + 8 + i * cw + cw / 2, py = GY(ax, v[i]); ic_dot(u, px, py, 7, 0xFF222222u); ic_dot(u, px, py, 5, KC[k]); }
        }
    }
    #undef GY
    for (int k = 0; k < 12; k++) {                      /* abscisses */
        char lb[16];
        if (g->graph_scale == 0) { static const char *MS[12] = { "Jan", "Fév", "Mar", "Avr", "Mai", "Juin", "Juil", "Août", "Sep", "Oct", "Nov", "Déc" };
            int day, month, year; day_month_year(&g->sim, &day, &month, &year); snprintf(lb, sizeof lb, "%s", T(MS[(month + k + 1) % 12])); }
        else snprintf(lb, sizeof lb, "%d", k - 11);
        ui_text(u, gx + 8 + k * cw + cw / 2, gy + gh + 4, 11, FONT_REGULAR, COL_MUTED, ALIGN_CENTER, "%s", lb);
    }
}

static void ui_graph_window(Game *g)                    /* ancienne fenêtre : ouvre l'onglet Graphiques des Finances */
{
    g->fin_tab = 1; g->window = WIN_NONE;
}

/* Commandes de stock (écran 0x79A04 refait) : entrepôt (taille, niveau, agrandissement), puis une ligne par
   marchandise : jauge, quantité réglable, coût à la livraison, livraison en cours */
static void ui_orders_window(Game *g)
{
    Sim *s = &g->sim; Park *p = &g->w.park; Ui *u = &g->ui;
    int rows = 0; for (int n = 0; n < NSTOCK; n++) if (g->rules.stock_lang[n]) rows++;
    int wd = 720, rh = 56, h = UI_TITLE_H + 108 + rows * rh + 34, x = UI_W / 2 - wd / 2, y = 90, close = 0;
    ui_window(g, 13, &x, &y, wd, h, T("Commandes de stock"), &close);
    if (close) { g->window = WIN_NONE; return; }
    if (g->winshade[13]) return;
    int lx = x + 16, iw = wd - 32, ly = y + UI_TITLE_H + 10, cap = (int)p->warehouse_cap;
    char m[48], m2[48];
    {   /* entrepôt : niveau, capacité, agrandissement */
        ui_frame(u, lx, ly, iw, 72, 1, 0xFFF4F4F4u);
        int bh = 52, bx = lx + 12, by = ly + 10;                /* petit bâtiment dessiné, plus haut à chaque niveau */
        int lvl = p->warehouse_level, tall = 18 + lvl * 2;
        ui_rect(u, bx, by + bh - tall, 44, tall, 2, 0xFF9C6B3Eu);
        ui_rect(u, bx - 3, by + bh - tall - 6, 50, 8, 2, 0xFF6E4A2Au);
        ui_rect(u, bx + 15, by + bh - 16, 14, 16, 1, 0xFF4A3220u);
        ui_text(u, bx + 62, ly + 10, 16, FONT_BOLD, COL_TEXT, ALIGN_LEFT, T("Entrepôt — niveau %d"), lvl + 1);
        ui_text(u, bx + 62, ly + 34, 13, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, T("Capacité : %d par marchandise"), cap);
        if (p->warehouse_level < p->warehouse_max && p->warehouse_level < 19) {
            int nl = p->warehouse_level + 1;
            fmt_money(m, sizeof m, g->rules.ware_price[nl]);
            ui_text(u, bx + 62, ly + 52, 12, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, T("Niveau suivant : %d par marchandise"), g->rules.ware_cap[nl]);
            char lb[64]; snprintf(lb, sizeof lb, T("Agrandir (%s)"), m);
            int bw = 210, ok = p->money >= g->rules.ware_price[nl];
            if (ui_button(u, lx + iw - bw - 12, ly + (72 - 36) / 2, bw, 36, lb, 14, ok)) {
                int r = econ_grow_warehouse(s);
                toast(g, r > 0 ? T("Entrepôt agrandi") : r < 0 ? T("Pas assez d'argent") : T("Agrandissement impossible"));
            }
        } else
            ui_text(u, lx + iw - 12, ly + 28, 12, FONT_REGULAR, COL_MUTED, ALIGN_RIGHT, "%s",
                    p->warehouse_level >= 19 ? T("Taille maximale atteinte") : T("Agrandissements suivants : par la recherche (améliorations)"));
        ly += 82;
    }
    if (p->fail_s) { ui_text(u, x + wd / 2, ly, 13, FONT_BOLD, COL_BAD, ALIGN_CENTER, T("Commandes bloquées : pas d'accord avec les fournisseurs")); }
    ly += 18;
    /* colonnes : nom (150) | jauge (220) | quantité (126) | total + bouton (reste) */
    int c1 = lx + 12, c2 = lx + 150, gw = 160, c3 = c2 + gw + 18, c4 = c3 + 178, c4w = lx + iw - 12 - c4;
    for (int n = 0; n < NSTOCK; n++) {
        if (!g->rules.stock_lang[n]) continue;
        Stock *st = &p->stock[n];
        char nm[40]; nice_name(nm, sizeof nm, lang(g, g->rules.stock_lang[n]));
        ui_frame(u, lx, ly, iw, rh - 6, 1, 0xFFF4F4F4u);
        int mid = ly + (rh - 6) / 2;
        ui_text(u, c1, mid - 17, 15, FONT_BOLD, COL_TEXT, ALIGN_LEFT, "%s", nm);
        fmt_money(m, sizeof m, st->cost);
        ui_text(u, c1, mid + 3, 12, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, T("%s l'unité"), m);
        int pq = cap ? st->qty * 100 / cap : 0, po = cap ? (st->qty + st->ordered) * 100 / cap : 0;
        if (po > 100) po = 100;
        if (pq > 100) pq = 100;
        ui_frame(u, c2, mid - 15, gw, 16, 1, 0xFFFFFFFFu);
        if (st->ordered) ui_rect(u, c2 + 2, mid - 13, (gw - 4) * po / 100, 12, 2, 0xFFB7D7F0u);
        ui_rect(u, c2 + 2, mid - 13, (gw - 4) * pq / 100, 12, 2, pq < 10 ? 0xFFD04040u : pq < 30 ? 0xFFE0A030u : 0xFF5FAF5Fu);
        ui_text(u, c2 + gw / 2, mid + 4, 12, FONT_REGULAR, COL_TEXT, ALIGN_CENTER, st->ordered ? T("%d / %d, +%d en route") : "%d / %d", st->qty, cap, st->ordered);
        if (st->ordered) {                                /* livraison en cours */
            int pct = st->delay ? st->elapsed * 100 / st->delay : 0;
            ui_text(u, c3, mid - 16, 13, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, T("Livraison en cours"));
            ui_progress(u, c3, mid + 2, lx + iw - 12 - c3, 12, pct > 100 ? 100 : pct, 0xFF6F9FCFu);
        } else {
            int *q = &g->order_q[n];
            int room = cap - st->qty; if (room < 0) room = 0;
            static int qset[NSTOCK];                      /* quantité proposée : de quoi remplir l'entrepôt */
            if (!qset[n] || *q > room || *q < 0) { *q = room; qset[n] = 1; }
            ui_slider(u, 200 + n, c3, mid - 16, 170, 20, q, 0, room, 10, 0xFF5FAF5Fu);   /* quantité : curseur, pas de 10 */
            ui_text(u, c3 + 85, mid + 6, 12, FONT_BOLD, COL_TEXT, ALIGN_CENTER, T("%d unités"), *q);
            fmt_money(m2, sizeof m2, (long)*q * st->cost);
            int bw = 110;
            ui_text(u, c4 + c4w - bw - 10, mid - 7, 13, FONT_BOLD, COL_GOLD, ALIGN_RIGHT, "%s", m2);
            if (ui_button(u, c4 + c4w - bw, mid - 15, bw, 30, T("Commander"), 13, *q > 0 && !p->fail_s) && *q > 0 && !p->fail_s)
                { econ_order_stock(s, n, *q); *q = 0; qset[n] = 0; }
        }
        ly += rh;
    }
    ui_text(u, x + wd / 2, y + h - 24, 12, FONT_REGULAR, COL_MUTED, ALIGN_CENTER, T("La marchandise est payée à la livraison ; ce qui dépasse la capacité est perdu."));
}

static void ui_park_window(Game *g)
{
    World *w = &g->w; Park *p = &w->park;
    int wd = 380, h = 470, x = UI_W - wd - 14, y = TOP_H + 14, close = 0, lw = wd - 36;
    ui_window(g, 1, &x, &y, wd, h, T("Votre parc"), &close);
    Ui *u = &g->ui;
    char v[64]; int ly = y + 60;
    snprintf(v, sizeof v, "%d", p->nrides); stat_line(g, x + 18, ly, lw, T("Attractions"), v, COL_TEXT); ly += 26;
    snprintf(v, sizeof v, "%d", p->present); stat_line(g, x + 18, ly, lw, T("Visiteurs présents (max 800)"), v, COL_TEXT); ly += 26;
    snprintf(v, sizeof v, "%ld", (long)p->year_visitors); stat_line(g, x + 18, ly, lw, T("Entrées cette année"), v, COL_TEXT); ly += 26;
    snprintf(v, sizeof v, "%d / %d", p->last_bus, p->bus_cap); stat_line(g, x + 18, ly, lw, T("Dernier bus (passagers / places)"), v, COL_TEXT); ly += 26;
    snprintf(v, sizeof v, "%d / %d / %d", p->n_happy, p->n_meh, p->n_unhappy); stat_line(g, x + 18, ly, lw, T("Contents / moyens / mécontents"), v, COL_TEXT); ly += 26;
    snprintf(v, sizeof v, "%ld", (long)p->dirt); stat_line(g, x + 18, ly, lw, T("Saletés dans les allées"), v, p->dirt > 20 ? COL_BAD : COL_TEXT); ly += 26;
    snprintf(v, sizeof v, "%d", p->intruders); stat_line(g, x + 18, ly, lw, T("Voyous dans le parc"), v, p->intruders ? COL_BAD : COL_TEXT); ly += 36;
    snprintf(v, sizeof v, "%d", p->entry_price);
    int k = stepper(g, x + 18, ly, lw, T("Prix d'entrée"), v);
    if (k) { p->entry_price += (int16_t)(2 * k); if (p->entry_price < 0) p->entry_price = 0; if (p->entry_price > 2000) p->entry_price = 2000; }
    ly += 44;
    if (ui_button(u, x + 18, ly, lw, 36, p->open ? T("Fermer le parc") : T("Ouvrir le parc"), 15, p->open ? 0 : 1)) park_toggle_key(g);
    ly += 44;
    if (ui_button(u, x + 18, ly, lw, 36, T("Panneau vers la sortie"), 15, 0)) {
        for (int i = 1; i < MAX_OBJ; i++) if (g->w.o[i].cls == CL_GATE) { g->sign_target = (int16_t)i; break; }
        g->tool = TOOL_SIGN; g->window = WIN_NONE; toast(g, T("Cliquez une allée ; recliquez pour tourner la flèche"));
    }
    if (close) g->window = WIN_NONE;
}

static void ui_fin_window(Game *g)
{
    Sim *s = &g->sim; World *w = &g->w; Park *p = &w->park;
    int gr = g->fin_tab >= 1;
    int wd = gr ? 780 : 460, h = gr ? 500 : 600, x = UI_W - wd - 14, y = TOP_H + 14, close = 0, lw = wd - 36;
    if (h > UI_H - TOP_H - 4) h = UI_H - TOP_H - 4;            /* interface agrandie : la fenêtre tient en hauteur */
    ui_window(g, 2, &x, &y, wd, h, T("Finances"), &close);
    Ui *u = &g->ui;
    {   /* onglets : comptes / graphiques (/ historique : amélioration) */
        static const char *FT[3] = { "Comptes", "Graphiques", "Historique" };
        int nt = game_enh(g, E_GRAPHS) ? 3 : 2, tw = 130, tx = x + wd / 2 - tw * nt / 2;
        if (nt == 2 && g->fin_tab == 2) g->fin_tab = 1;
        for (int k = 0; k < nt; k++) if (ui_bevel_button(u, tx + k * tw, y + UI_TITLE_H + 8, tw, 26, T(FT[k]), 14, g->fin_tab == k)) g->fin_tab = k;
    }
    if (g->fin_tab == 2) {                               /* historique mensuel : présents, bonheur, saleté, argent */
        static const char *HN[4] = { "Visiteurs présents", "Bonheur moyen (%)", "Saleté", "Argent" };
        static const uint32_t HC[4] = { 0xFFD35400u, 0xFF2E8B57u, 0xFF8E6E3Au, 0xFF1A5276u };
        int gx = x + 18, gy = y + UI_TITLE_H + 44, gw = wd - 36, gh = (h - UI_TITLE_H - 60) / 4 - 8;
        for (int k = 0; k < 4; k++, gy += gh + 8) {
            ui_frame(u, gx, gy, gw, gh, 1, 0xFFF4F4F4u);
            ui_text(u, gx + 8, gy + 4, 12, FONT_BOLD, HC[k], ALIGN_LEFT, "%s", T(HN[k]));
            int n = g->hist_n; if (n < 2) { ui_text(u, gx + gw / 2, gy + gh / 2 - 6, 12, FONT_REGULAR, COL_MUTED, ALIGN_CENTER, "%s", T("Pas encore assez de mois")); continue; }
            int32_t mn = g->hist[k][0], mx = mn;
            for (int i = 0; i < n; i++) { if (g->hist[k][i] < mn) mn = g->hist[k][i]; if (g->hist[k][i] > mx) mx = g->hist[k][i]; }
            if (mx == mn) mx = mn + 1;
            ui_text(u, gx + gw - 8, gy + 4, 12, FONT_REGULAR, COL_MUTED, ALIGN_RIGHT, "%ld", (long)g->hist[k][n - 1]);
            int px0 = gx + 8, pw = gw - 16, py0 = gy + 22, ph = gh - 30, prx = -1, pry = 0;
            for (int i = 0; i < n; i++) {
                int px = px0 + i * pw / (n - 1), py = py0 + ph - (int)((long long)(g->hist[k][i] - mn) * ph / (mx - mn));
                if (prx >= 0) {                              /* segment : petits carrés le long de la ligne */
                    int steps = abs(px - prx) > abs(py - pry) ? abs(px - prx) : abs(py - pry); if (steps < 1) steps = 1;
                    for (int t = 0; t <= steps; t += 2) ui_rect(u, prx + (px - prx) * t / steps - 1, pry + (py - pry) * t / steps - 1, 3, 3, 0, HC[k]);
                }
                prx = px; pry = py;
            }
        }
        ui_text(u, x + 18, y + h - 18, 11, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s", T("Un point par mois, depuis le lancement de la partie (10 ans au plus)."));
        if (close) g->window = WIN_NONE;
        return;
    }
    if (gr) { draw_graphs(g, x + 18, y + UI_TITLE_H + 44, wd - 36, h - UI_TITLE_H - 56); if (close) g->window = WIN_NONE; return; }
    char v[64]; int ly = y + 56 + 30;
    fmt_money(v, sizeof v, p->money); stat_line(g, x + 18, ly, lw, T("Argent"), v, COL_GOLD); ly += 24;
    fmt_money(v, sizeof v, p->committed); stat_line(g, x + 18, ly, lw, T("Chantiers engagés (non payés)"), v, COL_TEXT); ly += 24;
    fmt_money(v, sizeof v, p->m_income); stat_line(g, x + 18, ly, lw, T("Recettes du mois (comptabilisées)"), v, COL_GOOD); ly += 24;
    fmt_money(v, sizeof v, p->m_entries + p->m_shops); stat_line(g, x + 18, ly, lw, T("Entrées et boutiques du mois"), v, COL_GOOD); ly += 24;
    fmt_money(v, sizeof v, p->m_expense); stat_line(g, x + 18, ly, lw, T("Dépenses du mois"), v, COL_BAD); ly += 24;
    fmt_money(v, sizeof v, p->profit); stat_line(g, x + 18, ly, lw, T("Bénéfice du mois dernier"), v, p->profit >= 0 ? COL_GOOD : COL_BAD); ly += 30;
    fmt_money(v, sizeof v, p->loan); stat_line(g, x + 18, ly, lw, T("Prêt"), v, COL_TEXT); ly += 24;
    const Country *c = g->rules.ncountry ? &g->rules.country[p->country] : NULL;
    snprintf(v, sizeof v, T("%d,%02d %% par an"), c ? c->interest / 100 : 0, c ? c->interest % 100 : 0); stat_line(g, x + 18, ly, lw, T("Taux d'intérêt"), v, COL_TEXT); ly += 28;
    if (ui_button(u, x + 18, ly, lw / 2 - 4, 30, T("Emprunter 50 000"), 14, 0) && !econ_borrow(s)) toast(g, T("Prêt maximum atteint"));
    if (ui_button(u, x + 18 + lw / 2 + 4, ly, lw / 2 - 4, 30, T("Rembourser 50 000"), 14, 0) && !econ_repay(s)) toast(g, T("Rien à rembourser"));
    ly += 38;
    fmt_money(v, sizeof v, p->share_price); stat_line(g, x + 18, ly, lw, T("Cours de l'action"), v, COL_TEXT); ly += 30;
    ui_text(u, x + 18, ly, 15, FONT_BOLD, COL_TEXT, ALIGN_LEFT, T("Dernières opérations")); ly += 24;
    for (int k = p->nledger - 1; k >= 0 && ly < y + h - 24; k--) {
        const LedgerLine *l = &p->ledger[k];
        char nm[48]; nice_name(nm, sizeof nm, lang(g, 726 + l->cat));
        ui_text(u, x + 18, ly, 13, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%d %s", l->day, T(MONTHS[l->month % 12]));
        ui_text(u, x + 120, ly, 13, FONT_REGULAR, COL_TEXT, ALIGN_LEFT, "%s", nm);
        fmt_money(v, sizeof v, l->amount);
        ui_text(u, x + wd - 18, ly, 13, FONT_BOLD, l->amount >= 0 ? COL_GOOD : COL_BAD, ALIGN_RIGHT, "%s", v);
        ly += 20;
    }
    if (close) g->window = WIN_NONE;
}

/* Un tube à essai (dessin du remake) : verre, liquide jusqu'à pct %, bulles qui montent, rebord en haut */
static void test_tube(Game *g, int x, int y, int w, int h, int pct, uint32_t liq, int done, int seed, int hov)
{
    Ui *u = &g->ui;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    uint32_t ink = 0xFF0C2C65u, glass = 0xFFEAF6FFu;
    int r = w / 2;
    ui_rect(u, x + 3, y + 5, w, h, r, 0x40000000u);                              /* ombre */
    ui_rect(u, x, y, w, h, r, ink);                                              /* verre : fond arrondi, haut droit */
    ui_rect(u, x, y, w, r + 2, 0, ink);
    ui_rect(u, x + 2, y + 2, w - 4, h - 4, r - 2, glass);
    ui_rect(u, x + 2, y + 2, w - 4, r, 0, glass);
    int ix = x + 4, iw = w - 8, ib = y + h - 4, ih = h - 18;                     /* intérieur utile */
    int lh = ih * pct / 100;
    if (lh > 0) {
        int ri = iw / 2, top = ib - lh;
        uint32_t lt = 0xFF000000u, dk = 0xFF000000u;
        for (int k = 0; k < 24; k += 8) { int c = (liq >> k) & 255; lt |= (uint32_t)(c + (255 - c) / 2) << k; dk |= (uint32_t)(c * 3 / 4) << k; }
        ui_rect(u, ix, top, iw, lh, ri, liq);
        if (lh > 2 * ri) ui_rect(u, ix, top, iw, ri, 0, liq);                    /* surface plate */
        if (lh > 2 * ri) ui_rect(u, ix + iw - 4, top + 2, 4, lh - ri - 2, 0, dk); /* côté ombré */
        ui_rect(u, ix, top, iw, 2, 1, lt);                                       /* surface */
        if (!done && lh > 10 && !g->paused && seed >= 0) {                     /* bulles : la recherche avance */
            for (int b = 0; b < 3; b++) {
                int span = lh - 6, ph = (int)((g->frame_count / 2 + b * 23 + seed * 11) % (span > 1 ? span : 1));
                int bx = ix + 3 + (b * 7 + seed * 5) % (iw - 6 > 1 ? iw - 6 : 1), by = ib - 4 - ph, br = 2 + (b == 1);
                ui_rect(u, bx, by, br * 2, br * 2, br, lt);
            }
        }
    }
    ui_rect(u, x + 5, y + 10, 3, h - 22, 1, 0xB0FFFFFFu);                        /* reflet du verre */
    if (!done) for (int k = 1; k < 6; k++)                                       /* graduations */
        ui_rect(u, x + w - 10, y + h - 4 - (h - 18) * k / 6, k == 3 ? 7 : 4, 1, 0, 0x900C2C65u);
    if (hov) { ui_rect(u, x - 1, y - 1, w + 2, 2, 1, 0xFFFFFFFFu); }
    ui_rect(u, x - 4, y - 3, w + 8, 7, 0, ink);                                  /* rebord, droit */
    ui_rect(u, x - 2, y - 1, w + 4, 3, 0, glass);
}

static void ui_research_window(Game *g)
{
    Park *p = &g->w.park;
    int wd = 540, h = 438, x = UI_W - wd - 14, y = TOP_H + 14, close = 0, lw = wd - 36;
    ui_window(g, 3, &x, &y, wd, h, T("Recherche"), &close);
    Ui *u = &g->ui;
    int ly = y + 56;
    ui_text(u, x + 18, ly, 13, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, T("Budget mensuel par domaine (payé chaque mois)")); ly += 34;
    /* un tube à essai par domaine : le liquide monte avec l'avancée de la recherche ; dessous, le budget et son curseur */
    static const uint32_t LIQ[6] = { 0xFFD8403Au, 0xFF3B7DD8u, 0xFF3FA45Au, 0xFFEF8641u, 0xFF9B59D0u, 0xFF2BB5B5u };
    static int tube_drag = -1;                               /* le tube que l'on fait glisser */
    enum { TUBE_MAX = 3000 };                                /* un tube plein = 3 000 par mois (au-delà : molette) */
    int colw = lw / 6, th = 160;
    if (!(u->down & 1)) tube_drag = -1;
    for (int i = 0; i < 6; i++) {
        int cx = x + 18 + i * colw, mid = cx + colw / 2, tx = mid - 18, tw = 36;
        int pct = p->res_cost[i] ? (int)((long long)p->res_spent[i] * 100 / p->res_cost[i]) : 100;
        if (pct > 100 || p->res_done[i]) pct = 100;
        int old = p->res_budget[i], nb = old, live = !p->res_done[i] && p->mode != 0;   /* 0x51780 : pas de réglage en Simple */
        int hi = p->mode == 0 ? old : old + p->res_free + (9999 - p->res_total);
        int hov = live && ui_hover(u, tx - 6, ly - 6, tw + 12, th + 12);
        if (hov && u->pressed) { tube_drag = i; ui_take(u); }
        if (tube_drag == i && live) {                        /* le tube est le curseur : on monte ou descend le liquide */
            int in_top = ly + 14, in_h = th - 18;
            int nv = (int)((long long)(in_top + in_h - u->my) * TUBE_MAX / in_h);
            nv = (nv + 50) / 100 * 100;
            nb = nv < 0 ? 0 : nv > hi ? hi : nv;
        } else if (hov && u->wheel) {
            nb += u->wheel > 0 ? 100 : -100; u->wheel = 0;
            nb = nb < 0 ? 0 : nb > hi ? hi : nb;
        }
        if (nb != old) {   /* même modèle que l'écran d'origine (0x51780) : budgets + points libres (K+0x110) = budget total (K+0x112) */
            if (nb > old) {
                int d = nb - old, ff = d < p->res_free ? d : p->res_free, rest = d - ff;
                if (p->res_total + rest > 9999) rest = 9999 - p->res_total;
                p->res_free = (int16_t)(p->res_free - ff); p->res_total = (int16_t)(p->res_total + rest); nb = old + ff + rest;
            } else p->res_free = (int16_t)(p->res_free + (old - nb));
            p->res_budget[i] = (int16_t)nb;
        }
        int lvl = p->res_done[i] ? 100 : (int)((long long)p->res_budget[i] * 100 / TUBE_MAX);
        test_tube(g, tx, ly, tw, th, lvl, p->res_done[i] ? 0xFFFFC34Du : LIQ[i], p->res_done[i] != 0,
                  p->res_budget[i] > 0 ? i : -1, hov || tube_drag == i);
        char t[48]; int yy = ly + th + 8;
        if (p->res_done[i]) snprintf(t, sizeof t, "%s", T("terminé"));
        else snprintf(t, sizeof t, "%d", p->res_budget[i]);
        ui_text(u, mid, yy, 14, FONT_BOLD, p->res_done[i] ? COL_GOOD : COL_GOLD, ALIGN_CENTER, "%s", t); yy += 20;
        char nm[64]; nice_name(nm, sizeof nm, lang(g, 760 + i));
        {   /* nom du domaine : mots répartis sur 3 lignes au plus, police réduite jusqu'à ce que chaque ligne tienne */
            char ln[3][128]; int nl = 0, fs = 11;
            for (; fs >= 7; fs--) {
                char tmp[64]; snprintf(tmp, sizeof tmp, "%s", nm); nl = 0; ln[0][0] = 0;
                int fit = 1;
                for (char *wd2 = strtok(tmp, " "); wd2; wd2 = strtok(NULL, " ")) {
                    char cand[128]; snprintf(cand, sizeof cand, "%s%s%s", ln[nl], ln[nl][0] ? " " : "", wd2);
                    if (!ln[nl][0] || ui_text_width(u, cand, fs, FONT_REGULAR) <= colw - 4) snprintf(ln[nl], sizeof ln[nl], "%s", cand);
                    else if (nl < 2) { nl++; snprintf(ln[nl], sizeof ln[nl], "%s", wd2); }
                    else { fit = 0; break; }
                }
                for (int q = 0; q <= nl && fit; q++) if (ui_text_width(u, ln[q], fs, FONT_REGULAR) > colw - 4) fit = 0;
                if (fit) break;
            }
            int lh2 = fs + 2, y0 = yy + (3 - (nl + 1)) * lh2 / 2 - 2;
            for (int q = 0; q <= nl; q++) ui_text(u, mid, y0 + q * lh2, fs, FONT_REGULAR, COL_TEXT, ALIGN_CENTER, "%s", ln[q]);
        }
        yy += 36;
        if (!p->res_done[i]) {                               /* avancée de la recherche */
            ui_rect(u, cx + 8, yy + 2, colw - 16, 6, 3, 0x40000000u);
            if (pct > 0) ui_rect(u, cx + 8, yy + 2, (colw - 16) * pct / 100, 6, 3, LIQ[i]);
            snprintf(t, sizeof t, "%d %%", pct);
            ui_text(u, mid, yy + 11, 11, FONT_REGULAR, COL_MUTED, ALIGN_CENTER, "%s", t);
        }
    }
    ly += th + 8 + 20 + 36 + 26 + 6;
    ui_text(u, x + 18, ly, 11, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s", T("Glissez dans un tube pour régler son budget ; la barre dessous : l'avancée.")); ly += 20;
    char v[32]; snprintf(v, sizeof v, "%d", p->res_total);
    stat_line(g, x + 18, ly + 4, lw, T("Budget total"), v, COL_TEXT);
    snprintf(v, sizeof v, "%d", p->res_free);
    stat_line(g, x + 18, ly + 30, lw, T("Non attribué"), v, COL_MUTED);
    /* le bus s'améliore tout seul (0x54A61), comme dans le jeu d'origine : rien à régler ici (Maj+B, 0xD7763, reste au clavier) */
    if (close) g->window = WIN_NONE;
}

/* --------------------------------------------------- listes (équivalent des écrans 0xE / 0xF / 0x10 d'origine) */
static void center_on(Game *g, int i)                       /* vue centrée sur l'objet (thème OpenTP) */
{
    const Obj *o = &g->w.o[i];
    int tx = o->x >> 8, ty = o->y >> 8;
    if (o->cls == CL_RIDE || o->cls == CL_SHOP || o->cls == CL_TOILET) { tx = o->ax; ty = o->ay; }
    g->w.camx = (int16_t)(tx * 24 + ty * 8 + 12 - WORLD_W / 2); g->w.camy = (int16_t)(ty * 16 + 8 - WORLD_H / 2);
}
typedef struct { int obj; char name[48]; long v[4]; char s[4][24]; } ListRow;
static int LS_tab, LS_col = 1, LS_desc = 1;
static int lrow_cmp(const void *a, const void *b)
{
    const ListRow *x = a, *y = b; int c;
    if (LS_col == 0) c = strcmp(x->name, y->name);
    else { long d = x->v[LS_col - 1] - y->v[LS_col - 1]; c = d < 0 ? -1 : d > 0; }
    if (!c) c = x->obj - y->obj;
    return LS_desc ? -c : c;
}
static void ui_lists_window(Game *g)
{
    World *w = &g->w; Ui *u = &g->ui; const Rules *r = &g->rules;
    static ListRow rows[MAX_OBJ]; static int top;
    int wd = 700, h = 560, x = 30, y = TOP_H + 14, close = 0;
    if (h > UI_H - TOP_H - 4) h = UI_H - TOP_H - 4;
    ui_window(g, 14, &x, &y, wd, h, T("Listes"), &close);
    if (close) { g->window = WIN_NONE; return; }
    static const char *TABS[3] = { "Attractions", "Boutiques", "Personnel" };
    static const char *HD[3][5] = { { "Attraction", "Passagers", "File", "Usure", "État" },
                                    { "Boutique", "Ventes", "Prix", "Marge", "Stock" },
                                    { "Employé", "Ancienneté", "Salaire", "Travaux", "État" } };
    /* onglets : posés plus bas, sur la liste (voir plus loin) */
    int n = 0;
    for (int i = 1; i < MAX_OBJ; i++) {
        const Obj *o = &w->o[i]; ListRow *L = &rows[n];
        memset(L, 0, sizeof *L); L->obj = i;
        if (LS_tab == 0 && o->cls == CL_RIDE) {
            nice_name(L->name, sizeof L->name, mdl_name(g, 0, o->model));
            int rel2 = 2 * w->r_rel[o->model], wp = rel2 ? o->wear * 100 / rel2 : 0; if (wp > 100) wp = 100;
            L->v[0] = o->carried; L->v[1] = o->waiting; L->v[2] = wp; L->v[3] = o->open == 0xFF ? 2 : o->open == 1 ? 0 : 1;
            snprintf(L->s[0], 24, "%ld", L->v[0]); snprintf(L->s[1], 24, "%ld", L->v[1]); snprintf(L->s[2], 24, "%d %%", wp);
            snprintf(L->s[3], 24, "%s", o->open == 0xFF ? T("En panne") : o->open == 1 ? T("Ouverte") : T("Fermée"));
        } else if (LS_tab == 1 && o->cls == CL_SHOP) {
            const ShopModel *sm = &r->shop[o->model];
            nice_name(L->name, sizeof L->name, mdl_name(g, 1, o->model));
            int cost = sm->stock >= 0 && sm->stock < NSTOCK ? w->park.stock[sm->stock].cost : 0;
            L->v[0] = o->served; L->v[1] = w->s_price[o->model]; L->v[2] = w->s_price[o->model] - cost;
            L->v[3] = sm->stock >= 0 && sm->stock < NSTOCK ? w->park.stock[sm->stock].qty : -1;
            snprintf(L->s[0], 24, "%ld", L->v[0]); fmt_money(L->s[1], 24, L->v[1]); fmt_money(L->s[2], 24, L->v[2]);
            if (L->v[3] >= 0) snprintf(L->s[3], 24, "%ld", L->v[3]); else snprintf(L->s[3], 24, "—");
        } else if (LS_tab == 2 && o->cls == CL_STAFF) {
            nice_name(L->name, sizeof L->name, mdl_name(g, 2, o->type));
            L->v[0] = (w->clock - o->built) / MONTH; L->v[1] = o->salary; L->v[2] = o->count_b;
            int st = o->state;
            L->v[3] = st == S_STRIKE_GO || st == S_STRIKE || st == S_STRIKE_BACK ? 2 : st == S_HELD ? 3 : (st >= 10 && st <= 20) ? 1 : 0;
            snprintf(L->s[0], 24, T("%ld mois"), L->v[0]); fmt_money(L->s[1], 24, L->v[1]); snprintf(L->s[2], 24, "%ld", L->v[2]);
            snprintf(L->s[3], 24, "%s", L->v[3] == 2 ? T("En grève") : L->v[3] == 3 ? T("Déplacé") : L->v[3] == 1 ? T("Occupé") : T("Disponible"));
        } else continue;
        n++;
    }
    qsort(rows, (size_t)n, sizeof rows[0], lrow_cmp);
    static const int CX0[5] = { 0, 220, 320, 410, 500 }, CXS[5] = { 0, 140, 220, 280, 352 };
    const int *CX = LS_tab == 2 ? CXS : CX0;
    int lx = x + 16, ly = y + 86, lw = wd - 32, rh = 30, vis = (h - 150) / rh;
    int actw = LS_tab == 2 ? 236 : 70;                            /* personnel : Voir, Prendre, Congédier (+ Envoyer) */
    ui_frame(u, lx, ly, lw, 30 + vis * rh + 4, 1, 0xFFFFFFFFu);
    ui_tab_face = 0xFFFFFFFFu;                                    /* onglets posés sur la liste (dessinée avant) */
    for (int k = 0; k < 3; k++) if (ui_tab(u, x + 16 + k * 140, y + 58, 134, 28, TABS[k], 14, LS_tab == k) && LS_tab != k) { LS_tab = k; top = 0; LS_col = 1; LS_desc = 1; }
    ui_tab_face = 0;
    for (int c = 0; c < 5; c++) {                                 /* en-têtes : clic = tri (recliquer inverse) */
        int cx = lx + 8 + CX[c], cw = (c < 4 ? CX[c + 1] - CX[c] : lw - 8 - CX[c] - actw);
        const char *hd = T(HD[LS_tab][c]);
        if (ui_hover(u, cx, ly + 4, cw, 24) && u->pressed) { if (LS_col == c) LS_desc = !LS_desc; else { LS_col = c; LS_desc = c != 0; } u->pressed = 0; }
        int on = LS_col == c, room = cw - 6 - (on ? 12 : 0), fs = 13;   /* le titre et la flèche tiennent dans la colonne */
        while (fs > 10 && ui_text_width(u, hd, fs, FONT_BOLD) > room) fs--;
        uint32_t hc = on ? COL_ACCENT2 : COL_TEXT;
        ui_text(u, cx, ly + 8 + (13 - fs) / 2, fs, FONT_BOLD, hc, ALIGN_LEFT, "%s", hd);
        if (on) {                                                 /* flèche de tri : triangle de 7 × 4 points */
            int ax = cx + ui_text_width(u, hd, fs, FONT_BOLD) + 5, ay = ly + 13;
            for (int r = 0; r < 4; r++) { int k = LS_desc ? r : 3 - r; ui_rect(u, ax + k, ay + r, 7 - 2 * k, 1, 0, hc); }
        }
    }
    if (ui_hover(u, lx, ly + 30, lw, vis * rh) && u->wheel) { top -= u->wheel * 3; u->wheel = 0; }
    if (top > n - vis) top = n - vis;
    if (top < 0) top = 0;
    for (int k = 0; k < vis && top + k < n; k++) {
        const ListRow *L = &rows[top + k]; int ry = ly + 30 + k * rh;
        int hov = ui_hover(u, lx + 2, ry, lw - actw - 10, rh), sel = g->selected == L->obj;
        if (sel || hov) ui_rect(u, lx + 2, ry, lw - 4, rh, 0, sel ? 0x3355AAFFu : 0x18000000u);
        ui_text(u, lx + 8 + CX[0], ry + 7, 14, FONT_BOLD, COL_TEXT, ALIGN_LEFT, "%s", L->name);
        for (int c = 1; c < 5; c++) {
            uint32_t col = COL_TEXT;
            if (c == 4 && LS_tab != 1) col = L->v[3] == 0 ? COL_GOOD : L->v[3] == 1 ? COL_MUTED : COL_BAD;
            if (c == 3 && LS_tab == 0 && L->v[2] > 70) col = COL_BAD;
            if (c == 3 && LS_tab == 1 && L->v[2] < 0) col = COL_BAD;
            ui_text(u, lx + 8 + CX[c], ry + 7, 14, FONT_REGULAR, col, ALIGN_LEFT, "%s", L->s[c - 1]);
        }
        if (hov && u->pressed) { g->selected = L->obj; u->pressed = 0; }            /* la fiche de l'objet */
        if (LS_tab == 2) {
            const Obj *o = &w->o[L->obj];
            int busy = o->state >= 10 && o->state <= 16, bx = lx + lw - actw;
            if (ui_button(u, bx, ry + 3, 52, rh - 6, T("Voir"), 12, 0)) center_on(g, L->obj);
            if (ui_button(u, bx + 56, ry + 3, 70, rh - 6, T("Prendre"), 12, 0)) {   /* la pince, comme depuis la fiche */
                if (busy) toast(g, T("Il répare une attraction : impossible de le déplacer maintenant"));
                else if (pince_take(g, L->obj)) { g->tool = TOOL_NONE; g->window = WIN_NONE; win_close_all(g); toast(g, T("Cliquez où le poser (allée ou herbe libre) · clic droit ou Échap pour annuler")); return; }
            }
            if (ui_button(u, bx + 130, ry + 3, 98, rh - 6, T("Congédier"), 12, 1)) {
                if (g->selected == L->obj) g->selected = 0;
                g->w.route_edit = 0; fire_staff(&g->sim, L->obj);
                toast(g, T("Employé congédié"));
                return;
            }
        } else if (ui_button(u, lx + lw - 70, ry + 3, 62, rh - 6, T("Voir"), 12, 0)) center_on(g, L->obj);
    }
    if (!n) ui_text(u, lx + lw / 2, ly + 60, 15, FONT_REGULAR, COL_MUTED, ALIGN_CENTER, LS_tab == 0 ? T("Aucune attraction") : LS_tab == 1 ? T("Aucune boutique") : T("Aucun employé"));
    ui_text(u, x + 16, y + h - 34, 13, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, T("%d %s - clic : fiche - Voir : aller à l'objet - en-tête : trier - molette : défiler"), n,
            LS_tab == 0 ? T("attraction(s)") : LS_tab == 1 ? T("boutique(s)") : T("employé(s)"));
}

/* --------------------------------------------------- carte (équivalent de l'écran 0x40641 / 0x3F975 d'origine) */
static void map_line(Ui *u, int x0, int y0, int x1, int y1, uint32_t c)
{
    int n = abs(x1 - x0) > abs(y1 - y0) ? abs(x1 - x0) : abs(y1 - y0); if (n < 1) n = 1;
    for (int k = 0; k <= n; k += 2) ui_rect(u, x0 + (x1 - x0) * k / n - 1, y0 + (y1 - y0) * k / n - 1, 2, 2, 0, c);
}
static void ui_map_window(Game *g)
{
    World *w = &g->w; Ui *u = &g->ui;
    static int img = -1; static long last = -100;
    enum { TW = 4, TH = 2, IW = 64 * TW, IH = 64 * TH, Z = 3 };
    int wd = IW * Z + 40, h = IH * Z + 120, x = (UI_W - wd) / 2, y = TOP_H + 20, close = 0;
    ui_window(g, 16, &x, &y, wd, h, w->park.park_name[0] ? w->park.park_name : T("Carte du parc"), &close);
    if (close) { g->window = WIN_NONE; return; }
    if (img < 0) { ImageRGBA im = { IW, IH, calloc((size_t)IW * IH, 4) }; img = ui_add_image(u, im); last = -100; }
    if (img < 0) return;
    if (g->frame_count - last >= 8 || g->frame_count < last) {   /* même palette de cases que la carte d'origine (0xB44DB) */
        last = (long)g->frame_count;
        uint32_t *px = u->images[img].px;
        for (int ty = 0; ty < 64; ty++) for (int tx = 0; tx < 64; tx++) {
            const Tile *t = &w->map[ty][tx];
            uint32_t c = pal32(g, g->rules.tab[0xB44DB - 0xB0000 + t->type * 4]);
            if (t->dmodel) c = 0xFF2E6B2Eu;                                          /* arbres et décor */
            if (t->bld > 0) { int cl = w->o[t->bld].cls; c = cl == CL_RIDE ? 0xFFD94040u : cl == CL_SHOP ? 0xFFF0B020u : cl == CL_TOILET ? 0xFF3FA0E0u : c; }
            for (int j = 0; j < TH; j++) for (int i = 0; i < TW; i++) px[(ty * TH + j) * IW + tx * TW + i] = c;
        }
        for (int i = 1; i < MAX_OBJ; i++) {                                         /* visiteurs et personnel */
            const Obj *o = &w->o[i];
            if ((o->cls != CL_PEEP || !o->in_park) && o->cls != CL_STAFF) continue;
            int tx = o->x >> 8, ty = o->y >> 8; if (tx < 0 || ty < 0 || tx > 63 || ty > 63) continue;
            px[(ty * TH) * IW + tx * TW + 1] = o->cls == CL_STAFF ? 0xFF2050FFu : 0xFFFFFFFFu;
        }
        u->img_rev[img]++;
    }
    int ix = x + 20, iy = y + 56;
    ui_frame(u, ix - 2, iy - 2, IW * Z + 4, IH * Z + 4, 1, 0xFF000000u);
    ui_image(u, img, ix, iy, IW * Z, IH * Z);
    int cx[4], cy[4], CXs[4] = { 0, WORLD_W, WORLD_W, 0 }, CYs[4] = { 0, 0, WORLD_H, WORLD_H };   /* la vue actuelle */
    for (int k = 0; k < 4; k++) {
        int tx, ty; screen_to_tile(g, CXs[k], CYs[k], &tx, &ty);
        tx = tx < 0 ? 0 : tx > 64 ? 64 : tx; ty = ty < 0 ? 0 : ty > 64 ? 64 : ty;
        cx[k] = ix + tx * TW * Z; cy[k] = iy + ty * TH * Z;
    }
    for (int k = 0; k < 4; k++) map_line(u, cx[k], cy[k], cx[(k + 1) & 3], cy[(k + 1) & 3], 0xFFFFFFFFu);
    if (ui_hover(u, ix, iy, IW * Z, IH * Z) && (u->down & 1)) {                    /* clic ou glisser : la vue suit */
        int tx = (u->mx - ix) / (TW * Z), ty = (u->my - iy) / (TH * Z);
        g->w.camx = (int16_t)(tx * 24 + ty * 8 + 12 - WORLD_W / 2); g->w.camy = (int16_t)(ty * 16 + 8 - WORLD_H / 2);
        u->pressed = 0;
    }
    ui_block(u, ix, iy, IW * Z, IH * Z);
    int lx = x + 20, ly = y + h - 40;
    static const struct { uint32_t c; const char *t; } LG[5] = { { 0xFFD94040u, "Attractions" }, { 0xFFF0B020u, "Boutiques" }, { 0xFF3FA0E0u, "Toilettes" },
                                                               { 0xFF2050FFu, "Personnel" }, { 0xFFFFFFFFu, "Visiteurs" } };
    for (int k = 0; k < 5; k++) {
        ui_rect(u, lx - 1, ly + 2, 14, 14, 2, 0xFF000000u); ui_rect(u, lx, ly + 3, 12, 12, 2, LG[k].c);
        ui_text(u, lx + 18, ly, 13, FONT_REGULAR, COL_TEXT, ALIGN_LEFT, "%s", LG[k].t);
        lx += ui_text_width(u, LG[k].t, 13, FONT_REGULAR) + 40;
    }
    ui_text(u, x + wd - 20, ly, 13, FONT_REGULAR, COL_MUTED, ALIGN_RIGHT, T("Clic : centrer la vue"));
}

static void build_demo(Game *g);

/* Réglages : un fichier « reglages.cfg » à côté de la sauvegarde */
static void settings_path(const Game *g, char *p, size_t n)
{
    snprintf(p, n, "%s", g->save_path);
    char *s = strrchr(p, '/'), *b = strrchr(p, '\\');            /* Windows : SDL_GetPrefPath rend des antislashs */
    if (b && (!s || b > s)) s = b;
    if (s) snprintf(s + 1, n - (size_t)(s + 1 - p), "reglages.cfg"); else snprintf(p, n, "reglages.cfg");
}
static void apply_theme(Game *g) { ui_theme = g->legacy ? THEME_ORIGINAL : (g->theme >= 0 && g->theme < THEME__COUNT ? g->theme : 0); }

static void settings_save(const Game *g)
{
    char p[600]; settings_path(g, p, sizeof p);
    FILE *f = fopen(p, "w");
    if (f) {
        fprintf(f, "musique=%d\nbruitages=%d\nannonces=%d\ninterface=%d\ntheme=%d\ntheme_v=3\nclic_droit=%d\ntaille_interface=%d\nlangue=%d\nsvga=%d\nbus_manuel=%d\nvol_bruitages=%d\n", g->music ? music_mode(g->music) : 0,
                g->music ? music_sfx_enabled(g->music) : 1, !g->no_news_popup, g->legacy, g->theme, g->rclick_destroy, g->ui_zoom, g->lang_id, g->lg_svga, g->bus_manual, g->music ? music_sfx_gain(g->music) : 100);
        fprintf(f, "ameliorations=%u\nsauvegarde_auto_mois=%d\nconstruction_repliee=%d\n", g->enh, g->enh_save_months, g->build_min);
        if (g->music)
            fprintf(f, "vol_musique=%d\nvol_musique_attractions=%d\nvol_musique_evenements=%d\nvol_ambiance=%d\nvol_interface=%d\n",
                    music_volume(g->music), music_cat_gain(g->music, MUSIC_CAT_RIDE), music_cat_gain(g->music, MUSIC_CAT_EVENT),
                    music_cat_gain(g->music, MUSIC_CAT_AMB), music_cat_gain(g->music, MUSIC_CAT_UI));
        if (g->datadir && g->datadir[0]) fprintf(f, "donnees=%s\n", g->data_forget ? "" : g->datadir);   /* dossier du jeu ; vide : redemandé */
        fclose(f);
    }
}
void game_settings_load(Game *g)
{
    char p[600]; settings_path(g, p, sizeof p);
    FILE *f = fopen(p, "r");
    int mo = MUSIC_FM, fx = 1, an = 1, lg = 0, th = THEME_ORIGINAL, rc = 0, thv = 0, uz = 100, ln = tr_lang, sg = 100;
    int mv = 127, gr = 100, ge = 100, ga = 100, gu = 100;   /* volumes : musique (0x800AB, 0..127), familles en % */   /* 1er lancement : OpenTP, langue du système */
    if (f) {                                          /* clé=valeur, une par ligne, dans n'importe quel ordre */
        char line[128];
        while (fgets(line, sizeof line, f)) {
            int v; char k[32];
            if (sscanf(line, "%31[^=]=%d", k, &v) != 2) continue;
            if (!strcmp(k, "musique")) mo = v; else if (!strcmp(k, "bruitages")) fx = v; else if (!strcmp(k, "annonces")) an = v;
            else if (!strcmp(k, "interface")) lg = v; else if (!strcmp(k, "theme")) th = v; else if (!strcmp(k, "theme_v")) thv = v; else if (!strcmp(k, "clic_droit")) rc = v;
            else if (!strcmp(k, "taille_interface")) uz = v; else if (!strcmp(k, "langue")) ln = v; else if (!strcmp(k, "svga")) g->lg_svga = v == 1; else if (!strcmp(k, "bus_manuel")) g->bus_manual = v == 1; else if (!strcmp(k, "vol_bruitages")) sg = v;
            else if (!strcmp(k, "vol_musique")) mv = v; else if (!strcmp(k, "vol_musique_attractions")) gr = v; else if (!strcmp(k, "vol_musique_evenements")) ge = v;
            else if (!strcmp(k, "vol_ambiance")) ga = v; else if (!strcmp(k, "vol_interface")) gu = v;
            else if (!strcmp(k, "ameliorations")) g->enh = (uint32_t)v & E_ALL; else if (!strcmp(k, "sauvegarde_auto_mois")) g->enh_save_months = v; else if (!strcmp(k, "construction_repliee")) g->build_min = v != 0;
        }
        fclose(f);
    }
    (void)rc; g->no_news_popup = !an; g->rclick_destroy = !(g->enh & E_RCLICK); g->ui_zoom = uz; game_set_lang(g, ln); g->legacy = lg == 1; g->theme = th >= 0 && th < THEME__COUNT ? th : THEME_ORIGINAL;
    if (thv < 3) g->theme = THEME_ORIGINAL;           /* réglages d'avant le thème Origine refait : on passe au nouveau défaut une fois */
    apply_theme(g);
    if (g->music) {
        music_set_mode(g->music, mo); music_sfx_enable(g->music, fx); music_sfx_set_gain(g->music, sg);
        music_set_volume(g->music, mv); music_set_cat_gain(g->music, MUSIC_CAT_RIDE, gr); music_set_cat_gain(g->music, MUSIC_CAT_EVENT, ge);
        music_set_cat_gain(g->music, MUSIC_CAT_AMB, ga); music_set_cat_gain(g->music, MUSIC_CAT_UI, gu);
    }
}

/* aperçu miniature d'un thème (barre de titre, face, bouton) dessiné avec ses propres couleurs */
static void theme_swatch(Ui *u, int x, int y, int w, int h, int th)
{
    int keep = ui_theme; ui_theme = th;
    if (th == THEME_PIXEL) {
        ui_px_box(u, x, y, w, h, 3, ui_tc(TC_BLACK));
        ui_px_box(u, x + 3, y + 3, w - 6, h - 6, 3, ui_tc(TC_FACE));
        ui_px_box(u, x + 3, y + 3, w - 6, 14, 3, ui_tc(TC_TITLE));
        ui_rect(u, x + 3, y + 17, w - 6, 3, 0, ui_tc(TC_BLACK));
        ui_px_box(u, x + w / 2 - 24, y + h - 24, 48, 18, 2, ui_tc(TC_BLACK));
        ui_px_box(u, x + w / 2 - 22, y + h - 22, 44, 12, 2, 0xFFD8403Au);
        ui_theme = keep;
        return;
    }
    ui_rect(u, x, y, w, h, th == THEME_WIN31 ? 0 : 4, ui_tc(TC_BLACK));
    ui_rect(u, x + 1, y + 1, w - 2, h - 2, th == THEME_WIN31 ? 0 : 3, ui_tc(TC_FACE));
    if (th == THEME_PLATINUM) for (int k = 0; k < 10; k += 2) { ui_rect(u, x + 4, y + 4 + k, w - 8, 1, 0, 0xFFFFFFFFu); ui_rect(u, x + 4, y + 5 + k, w - 8, 1, 0, 0xFFA5A5A5u); }
    else ui_rect(u, x + 3, y + 3, w - 6, 11, th == THEME_ORIGINAL ? 3 : 0, ui_tc(TC_TITLE));
    ui_rect(u, x + w / 2 - 22, y + h - 20, 44, 14, th == THEME_WIN31 ? 0 : 4, ui_tc(TC_BLACK));
    ui_rect(u, x + w / 2 - 21, y + h - 19, 42, 12, th == THEME_WIN31 ? 0 : 3, th == THEME_ORIGINAL ? ui_tc(TC_PRESSED) : ui_tc(TC_FACE));
    ui_theme = keep;
}

/* Options : interface (OpenTP et son thème, ou Legacy), son, annonces ; enregistrées dans reglages.cfg */
static void ui_options_window(Game *g)
{
    ui_layer(&g->ui);
    Ui *u = &g->ui;
    ui_block(u, 0, 0, UI_W, UI_H);
    ui_rect(u, 0, 0, UI_W, UI_H, 0, 0x50000000u);
    static int OP_tab = 0;                            /* onglets : la fenêtre tient dans 600 points de haut (interface agrandie) */
    int w = 700, h = 520, x = (UI_W - w) / 2, y = (UI_H - h) / 2, close = 0, changed = 0;
    if (h > UI_H - 20) { h = UI_H - 20; y = 10; }
    ui_window(g, 15, &x, &y, w, h, T("Options"), &close);
    static const char *OT[5] = { "Affichage", "Commandes", "Son", "Partie", "Améliorations" };
    ui_frame(u, x + 14, y + 72, w - 28, h - 72 - 62, 0, ui_tc(TC_FACE));   /* panneau de l'onglet, sous les onglets */
    if (OP_tab == 1) OP_tab = 0;                      /* plus d'onglet Commandes : le clic est dans Améliorations (Clic moderne) */
    {
        static const int TK[4] = { 0, 2, 3, 4 };
        for (int j = 0; j < 4; j++) { int k = TK[j]; if (ui_tab(u, x + 20 + j * 165, y + 46, 160, 26, T(OT[k]), 13, OP_tab == k) && OP_tab != k) OP_tab = k; }
    }
    int lx = x + 30, cx = x + 210, ly = y + 70;       /* libellés à gauche, choix à droite (colonne cx) */
#define OPT_ROW(label) ui_text(u, lx, ly + 7, 15, FONT_BOLD, COL_TEXT, ALIGN_LEFT, "%s", label)
#define OPT_NOTE(t) do { ly += text_wrap(u, cx, ly, x + w - 40 - cx, 13, FONT_REGULAR, COL_MUTED, t) + 4; } while (0)
    int gy;                                           /* haut du groupe en cours ; son cadre est tracé à la fin, à la bonne hauteur */
#define OPT_GROUP(title) do { gy = ly; ly += 24; (void)title; } while (0)
#define OPT_END(title) do { (void)gy; (void)title; } while (0)   /* l'onglet tient lieu de cadre */

    /* --- Affichage --- */
    if (OP_tab == 0) {
    OPT_GROUP(T("Affichage"));
    OPT_ROW(T("Langue"));
    for (int k = 0; k < TR__COUNT; k++) {
        int sel = g->lang_id == k;
        if (ui_button(u, cx + k * 92, ly, 86, 32, tr_lang_name(k), 13, sel ? 3 : 0) && !sel) { game_set_lang(g, k); changed = 1; }
    }
    ly += 46;
    OPT_ROW(T("Interface"));
    if (ui_button(u, cx, ly, 210, 32, T("OpenTP"), 15, g->legacy ? 0 : 3) && g->legacy) { g->legacy = 0; changed = 1; }
    if (ui_button(u, cx + 220, ly, 210, 32, T("Legacy (1994)"), 15, g->legacy ? 3 : 0) && !g->legacy) { g->legacy = 1; changed = 1; }
    ly += 40;
    OPT_NOTE(g->legacy ? T("Écrans, panneau d'icônes et commandes du jeu d'origine, à l'identique.")
                             : T("Fenêtres déplaçables, onglets, listes triables, zoom à la molette."));
    ly += 6;
    OPT_ROW(T("Thème"));
    if (g->legacy) {
        ui_text(u, cx, ly + 7, 14, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s", T("Sans objet en Legacy : l'apparence d'origine est imposée."));
        ly += 32;
    } else {
        static const char *TN[THEME__COUNT] = { "Platinum", "Windows 3.1", "Style d'origine", "Pixel" };
        static const int ORD[THEME__COUNT] = { THEME_ORIGINAL, THEME_PIXEL, THEME_WIN31, THEME_PLATINUM };   /* ordre affiché */
        for (int j = 0; j < THEME__COUNT; j++) {
            int t = ORD[j], tx = cx + j * 114, sel = g->theme == t;
            if (sel) ui_rect(u, tx - 4, ly - 4, 112, 124, 6, ui_tc(TC_HILITE));
            theme_swatch(u, tx, ly, 104, 80, t);
            if ((ui_button(u, tx, ly + 86, 104, 28, TN[t], 12, sel ? 3 : 0) || (ui_hover(u, tx, ly, 104, 80) && u->pressed)) && !sel) {
                g->theme = t; changed = 1;
            }
        }
        ly += 128;
        OPT_ROW(T("Taille"));
        static const int UZ[5] = { 100, 125, 150, 175, 200 };
        for (int k = 0; k < 5; k++) {
            char t[8]; snprintf(t, sizeof t, "%d %%", UZ[k]);
            int sel = game_ui_zoom(g) == UZ[k];
            if (ui_button(u, cx + k * 88, ly, 82, 32, t, 14, sel ? 3 : 0) && !sel) { g->ui_zoom = UZ[k]; changed = 1; }
        }
        ly += 40;
        OPT_NOTE(T("Agrandit les fenêtres, boutons et textes (la vue du parc garde son zoom). L'interface ne descend pas sous 960 × 600 points."));
    }
    OPT_END(T("Affichage"));
    }

    /* --- Commandes --- */
    /* --- Son --- */
    if (OP_tab == 2) {
    OPT_GROUP(T("Son"));
    if (g->music) {
        int mo = music_mode(g->music);
        OPT_ROW(T("Musique"));
        static const char *MN[3] = { "FM (AdLib)", "MIDI", "Coupée" };
        int cur = mo == MUSIC_FM ? 0 : mo == MUSIC_MIDI ? 1 : 2;
        for (int k = 0, bx = cx; k < 3; k++) {
            if (k == 1 && !music_has_midi(g->music)) continue;
            if (ui_button(u, bx, ly, 140, 32, MN[k], 14, cur == k ? 3 : 0) && cur != k) {
                music_set_mode(g->music, k == 0 ? MUSIC_FM : k == 1 ? MUSIC_MIDI : MUSIC_OFF); g->music_state = 0; changed = 1;
            }
            bx += 150;
        }
        ly += 42;
        OPT_ROW(T("Bruitages"));
        int fx = music_sfx_enabled(g->music);
        if (ui_button(u, cx, ly, 140, 32, T("Oui"), 14, fx ? 3 : 0) && !fx) { music_sfx_enable(g->music, 1); changed = 1; }
        if (ui_button(u, cx + 150, ly, 140, 32, T("Non"), 14, fx ? 0 : 3) && fx) { music_sfx_enable(g->music, 0); g->atmos_vol = 0; changed = 1; }
        ly += 40;
        {   /* volumes : la musique générale (0x800AB, touches [ et ]) puis chaque famille de sons, en % du niveau d'origine */
            static const char *VL[6] = { "Musique (général)", "Musique des attractions", "Autres musiques", "Bruitages du parc",
                                         "Ambiance (foule)", "Interface (clics)" };
            static const int CAT[6] = { -1, MUSIC_CAT_RIDE, MUSIC_CAT_EVENT, MUSIC_CAT_SFX, MUSIC_CAT_AMB, MUSIC_CAT_UI };
            for (int k = 0; k < 6; k++) {
                OPT_ROW(T(VL[k]));
                int v = CAT[k] < 0 ? music_volume(g->music) * 100 / 127 : music_cat_gain(g->music, CAT[k]), old = v;
                int hi = CAT[k] < 0 ? 100 : 150;
                ui_slider(u, 9100 + k, cx, ly + 4, 300, 24, &v, 0, hi, 5, 0xFFE39A2Au);
                ui_text(u, cx + 316, ly + 7, 14, FONT_REGULAR, COL_TEXT, ALIGN_LEFT, "%d %%", v);
                if (v != old) {
                    if (CAT[k] < 0) music_set_volume(g->music, v * 127 / 100); else music_set_cat_gain(g->music, CAT[k], v);
                    changed = 1;
                }
                ly += 36;
            }
            OPT_NOTE(T("100 % : le niveau d'origine. Les musiques des attractions sont celles qu'on entend en regardant une attraction ; les autres : ouverture du parc, négociations, films, fin d'année."));
        }
    } else { ui_text(u, lx, ly + 7, 14, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s", T("Son indisponible sur cette machine.")); ly += 32; }
    OPT_END(T("Son"));
    }

    /* --- Partie --- */
    if (OP_tab == 3) {
    OPT_GROUP(T("Partie"));
    OPT_ROW(T("Nouveautés"));
    if (ui_button(u, cx, ly, 210, 32, T("Fenêtre d'annonce"), 14, g->no_news_popup ? 0 : 3) && g->no_news_popup) { g->no_news_popup = 0; changed = 1; }
    if (ui_button(u, cx + 220, ly, 210, 32, T("Icône seule (1994)"), 14, g->no_news_popup ? 3 : 0) && !g->no_news_popup) { g->no_news_popup = 1; changed = 1; }
    ly += 40;
    OPT_NOTE(g->no_news_popup ? T("Comme en 1994 : seule l'icône Recherche clignote.") : T("Une fenêtre présente chaque attraction, boutique ou équipement découvert."));
    ly += 10;
    OPT_ROW(T("Dossier du jeu"));
    {   /* le dossier choisi au premier lancement ; « changer » : l'écran de choix revient au prochain lancement */
        const char *d = g->datadir ? g->datadir : "";
        while (strlen(d) > 8 && ui_text_width(u, d, 12, FONT_REGULAR) > x + w - 40 - cx) d++;
        ui_text(u, cx, ly + 2, 12, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s%s", d != g->datadir ? "…" : "", d);
        ly += 22;
        if (ui_button(u, cx, ly, 430, 32, T("Changer de dossier du jeu au prochain lancement"), 13, g->data_forget ? 3 : 0)) { g->data_forget = !g->data_forget; changed = 1; }
        ly += 40;
    }
    OPT_END(T("Partie"));
    }
    /* --- Améliorations (remake) : tout est désactivé par défaut ; rien ne s'applique en Legacy --- */
    if (OP_tab == 4) {
        static const struct { uint32_t bit; const char *lab, *note; } EN[] = {
            { 0, "Confort", NULL },
            { E_FAST, "Vitesse × 8", "Ajoute une vitesse × 8 à la commande de vitesse (touches + et −)." },
            { E_AUTOSAVE, "Sauvegarde automatique", "Sauvegarde sur l'emplacement JEU 09 à intervalle régulier (réglable ci-dessous)." },
            { E_RCLICK, "Clic moderne", "Le clic droit annule l'outil ou fait glisser la vue ; pour démolir, la gomme remplace le « ? » (un clic gauche sans outil montre déjà l'objet)." },
            { 0, "Informations", NULL },
            { E_HEAT, "Menu Vues", "Menu Vues dans la barre du haut : une statistique coloriée sur le parc (bonheur, faim, soif, affluence, saleté, files, usure). Touche H : vue suivante." },
            { E_QUEUETIME, "Attente aux files", "Une horloge au-dessus du guichet des attractions : attente estimée (minutes:secondes en vitesse normale)." },
            { E_PEEPINFO, "Fiche visiteur détaillée", "Ce qu'il fait et ce qui le gêne." },
            { E_GRAPHS, "Historique", "Finances → Historique : visiteurs, bonheur, saleté, argent, mois par mois." },
            { 0, "Jeu", NULL },
            { E_TRAINGO, "Trains sans attendre", "Montagnes russes et trains : s'il n'arrive plus personne, le train part sans être plein (l'original attend qu'il soit plein)." },
            { E_REBUILD, "Reconstruire à neuf", "Fiche d'une attraction : payer son prix d'achat actuel pour la remettre à neuf (usure et compteur de tours à zéro), sans la démolir ni la reposer." },
            { 0, "Son", NULL },
            { E_PANSND, "Son positionnel (stéréo)", "Les bruitages suivent la position à l'écran : gauche / droite, plus bas hors de l'écran." },
        };
        int col = 0, cy2 = ly + 4; const char *hov_note = NULL;
        for (size_t k = 0; k < sizeof EN / sizeof EN[0]; k++) {
            if (!EN[k].bit) {
                if (k && col == 1) { cy2 += 30; col = 0; }
                ui_text(u, x + 30, cy2 + 4, 14, FONT_BOLD, COL_TEXT, ALIGN_LEFT, "%s", T(EN[k].lab)); cy2 += 24; col = 0; continue;
            }
            int bx = x + 30 + col * 322, on = (g->enh & EN[k].bit) != 0;
            if (ui_button(u, bx, cy2, 312, 26, T(EN[k].lab), 13, on ? 3 : 0)) { g->enh ^= EN[k].bit; g->rclick_destroy = !(g->enh & E_RCLICK); changed = 1; }
            if (ui_hover(u, bx, cy2, 312, 26)) hov_note = EN[k].note;
            if (++col == 2) { col = 0; cy2 += 30; }
        }
        if (col) cy2 += 30;
        if (g->enh & E_AUTOSAVE) {
            int mo = g->enh_save_months < 1 ? 3 : g->enh_save_months, old = mo;
            ui_text(u, x + 30, cy2 + 8, 13, FONT_BOLD, COL_TEXT, ALIGN_LEFT, T("Sauvegarde auto : tous les %d mois"), mo);
            ui_slider(u, 9200, x + 352, cy2 + 6, 300, 22, &mo, 1, 12, 1, 0xFFE39A2Au);
            if (mo != old) { g->enh_save_months = mo; changed = 1; }
            cy2 += 36;
        }
        cy2 += 8;
        if (hov_note) text_wrap(u, x + 30, cy2, w - 90, 13, FONT_REGULAR, COL_MUTED, T(hov_note));
        else text_wrap(u, x + 30, cy2, w - 90, 13, FONT_REGULAR, COL_MUTED, g->legacy ? T("Mode Legacy : ces options sont ignorées, le jeu reste celui de 1994.")
                                                                                 : T("Tout est désactivé par défaut : sans rien cocher, le jeu reste celui de 1994. Survolez une option pour son détail."));
    }
#undef OPT_ROW
#undef OPT_GROUP
#undef OPT_END
#undef OPT_NOTE
    ui_text(u, x + 24, y + h - 36, 12, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s", "Réglages enregistrés aussitôt (reglages.cfg).");
    if (ui_button(u, x + w - 150, y + h - 50, 126, 34, T("Fermer"), 15, 1) || close) g->opt_open = 0;
    if (changed) { apply_theme(g); settings_save(g); }
}

static void ui_pause_menu(Game *g)
{
    ui_layer(&g->ui);
    Ui *u = &g->ui;
    ui_block(u, 0, 0, UI_W, UI_H);
    enum { BH = 46, ST = 54, GAP = 18 };                  /* groupes : jouer · partie · affichage · sortir */
    int w = 360, h = 7 * ST + 3 * GAP + 66, x = (UI_W - w) / 2, y = (UI_H - h) / 2, close = 0;
    ui_window(g, 6, &x, &y, w, h, T("Pause"), &close);
    if (close) g->menu_open = 0;
    int bx = x + 40, bw = w - 80, by = y + 54;
    if (ui_button(u, bx, by, bw, BH, T("Reprendre"), 18, 1)) g->menu_open = 0;
    by += ST + GAP;
    if (ui_button(u, bx, by, bw, BH, T("Sauvegarder…"), 18, 0)) g->slots_mode = 1;
    by += ST;
    if (ui_button(u, bx, by, bw, BH, T("Charger…"), 18, 0)) g->slots_mode = 2;
    by += ST + GAP;
    if (ui_button(u, bx, by, bw, BH, T("Options…"), 18, 0)) g->opt_open = 1;
    by += ST;
    if (ui_button(u, bx, by, bw, BH, T("Ranger les fenêtres"), 18, 0)) {   /* positions d'origine, toutes dépliées */
        for (int k = 0; k < 20; k++) { if (k != 6) g->winset[k] = 0; g->winshade[k] = 0; }
        g->menu_open = 0;
    }
    by += ST + GAP;
    if (ui_button(u, bx, by, bw, BH, T("Menu principal"), 18, 0)) { g->menu_open = 0; g->screen = SCREEN_MENU; build_demo(g); }
    by += ST;
    if (ui_button(u, bx, by, bw, BH, T("Quitter le jeu"), 18, 0)) g->quit = 1;
}

/* Parc de démonstration pour l'arrière-plan du menu : construit au lancement avec les données du jeu
   (deux avenues reliées au portail, attractions avec entrée et sortie sur l'allée, boutiques, lac, fontaines,
   arbres et massifs, personnel), puis la simulation tourne pour que le parc soit déjà vivant. */
static int demo_near_path(Sim *s, int x, int y, int d)          /* une allée à exactement d cases (4 directions) */
{
    for (int k = 0; k < 4; k++) if (in_map(x + DX[k] * d, y + DY[k] * d) && (props_at(s, x + DX[k] * d, y + DY[k] * d) & TP_PATH)) return 1;
    return 0;
}
/* Parc de démonstration du jeu d'origine : SAVE/DEMO.GY (chargé par 0x10977 pour la démo, écrit par 0x2DF12).
   Le fichier est la suite des blocs de la table 0xB1515 : 0x3552 octets (0xD3B00), carte 64 × 64 × 4 (lien i16,
   type, drapeaux ; lien < 0 = décor posé, 0x40DA6), puis 1200 objets de 200 octets. On reconstruit le parc avec
   les fonctions de pose du remake : attractions (+0x16 = modèle × 200, ancrage = case − 0xCCEFA), entrées
   (objet 6, +0x16 = attraction), boutiques (+0x16 = modèle × 107), toilettes et fontaines (classe 0x18),
   pièces de voie (classe 0x12 : +0x0C forme, +0x44 forme dessinée, +0x79 hauteur, +0x85 attraction),
   personnel (+0x59 type) ; puis la carte d'origine est recopiée telle quelle. Les visiteurs arrivent par le bus. */
static int build_demo_orig(Game *g)
{
    Sim *s = &g->sim; const Rules *r = &g->rules; World *w = &g->w;
    char path[1024];
    snprintf(path, sizeof path, "%s/../SAVE/DEMO.GY", g->datadir ? g->datadir : ".");
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    static uint8_t d[304668];
    size_t n = fread(d, 1, sizeof d, f); fclose(f);
    if (n != sizeof d) return 0;
    const uint8_t *M = d + 0x3552, *O = M + 0x4000;
#define DT(x, y) M[((y) * 64 + (x)) * 4 + 2]
#define DF(x, y) M[((y) * 64 + (x)) * 4 + 3]
#define DL(x, y) ((int16_t)(M[((y) * 64 + (x)) * 4] | M[((y) * 64 + (x)) * 4 + 1] << 8))
#define Q(i) (O + (i) * 200)
#define Q16(i, o) ((int16_t)(Q(i)[o] | Q(i)[(o) + 1] << 8))
    world_new(s, 0x7FBE5, 0, 1);                       /* 0x12452 : graine du lancement */
    w->park.open = 1;
    w->park.money = 50000000; w->park.prev_money = w->park.money;
    for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) {
        Tile *t = &w->map[y][x];
        t->type = DT(x, y); t->flags = DF(x, y) & (uint8_t)~TF_SIGN; t->decor = 0; t->dmodel = 0;
    }
    static int16_t nw[1200];
    memset(nw, 0, sizeof nw);
    #define CLR(x, y) do { Tile *t_ = tile_at(s, (x), (y)); if (t_ && in_map((x), (y))) { t_->type = 0; t_->flags = 0; } } while (0)
    /* 1. attractions */
    for (int i = 1; i < 1200; i++) {
        if (Q(i)[4] != 4) continue;
        int m = Q16(i, 0x16) / 200;
        if (m < 0 || m >= r->nride) continue;
        const RideModel *rm = &r->ride[m];
        int ax = Q(i)[7], ay = Q(i)[9];
        { int idx = ay * 64 + ax - rm->obj_off; ax = idx & 63; ay = idx >> 6; }
        int track = rm->mode == 4 || rm->mode == 6 || rm->mode == 28, ri = 0;
        for (int k = 0; k < rm->ntiles; k++) CLR(ax + rm->tdx[k], ay + rm->tdy[k]);
        if (!track) ri = place_ride(s, m, ax, ay);
        else for (int o = 0; o < 4 && ri <= 0; o++) {      /* orientation : la sortie (0xB7A45) est sur une case 0xAB */
            int ex = r->st_exit[o] == -1 ? -1 : r->st_exit[o] == 1 ? 1 : 0, ey = r->st_exit[o] == 64 ? 1 : r->st_exit[o] == -64 ? -1 : 0;
            if (!in_map(ax + ex, ay + ey) || DT(ax + ex, ay + ey) != 0xAB) continue;
            CLR(ax + ex, ay + ey);
            if (rm->mode == 6) for (int k = 0; k < 5; k++) CLR(ax + r->st_px[o][k], ay + r->st_py[o][k]);
            w->track_orient = (int16_t)((o + 2) & 3);
            ri = place_ride(s, m, ax, ay);
            if (ri <= 0) {
                Tile *t = tile_at(s, ax + ex, ay + ey); if (t) t->type = DT(ax + ex, ay + ey);
            }
        }
        if (ri <= 0) { fprintf(stderr, "demo: attraction %d (modèle %d) non posée\n", i, m); continue; }
        nw[i] = (int16_t)ri;
        if (w->placing == ri) {                         /* entrée (objet 6) puis sortie (escalier 0x9F + côté) */
            for (int j = 1; j < 1200; j++)
                if (Q(j)[4] == 6 && Q16(j, 0x16) == i) { CLR(Q(j)[7], Q(j)[9]); place_door(s, ri, Q(j)[7], Q(j)[9]); nw[j] = w->o[ri].door; break; }
            {   /* sortie : case +0x73 de la fiche (x = % 64, y = / 64), escalier 0x9F + côté */
                int e = Q16(i, 0x73), x = e % 64, y = e / 64;
                if (e && w->placing == ri && DT(x, y) >= 159 && DT(x, y) <= 162) { place_door(s, ri, x, y); w->o[ri].bdir = (int16_t)(DT(x, y) - 159); }
            }
            for (int k = 0; k < rm->ntiles && w->placing == ri; k++) {
                int x = ax + rm->tdx[k], y = ay + rm->tdy[k];
                if (DT(x, y) >= 159 && DT(x, y) <= 162) { place_door(s, ri, x, y); w->o[ri].bdir = (int16_t)(DT(x, y) - 159); }
            }
            if (w->placing == ri) { w->placing = 0; w->place_step = 0; }
        } else if (w->o[ri].door) {
            for (int j = 1; j < 1200; j++) if (Q(j)[4] == 6 && Q16(j, 0x16) == i) { nw[j] = w->o[ri].door; break; }
        }
        w->o[ri].open = 1;
    }
    /* 2. pièces de voie des montagnes russes */
    for (int i = 1; i < 1200; i++) {
        if (Q(i)[4] != 18) continue;
        int x = Q(i)[7], y = Q(i)[9], lk = Q16(i, 0x85);
        int ri = lk > 0 && lk < 1200 ? nw[lk] : 0;
        if (!ri || w->o[ri].cls != CL_RIDE) continue;
        int k = track_at(s, x, y);
        if (!k) { k = obj_new(s, CL_TRACK); if (!k) break; w->o[k].x = x * 256 + 128; w->o[k].y = y * 256 + 128; obj_place(s, k); }
        nw[i] = (int16_t)k;
        Obj *o = &w->o[k];
        o->type = (int16_t)(r->ride[w->o[ri].model].track & 3); o->link = (int16_t)ri;
        o->state = Q(i)[0x0C]; o->height = Q(i)[0x79]; o->variant = (int16_t)(Q(i)[5] & 4);
        o->shape2 = Q(i)[0x44];
        if (o->shape2 < 22) obj_set_anim(s, o, r->trk_base[o->type & 3] + o->shape2);
    }
    for (int i = 1; i < 1200; i++) {                   /* loopings et tire-bouchons (0x29E03) */
        if (Q(i)[4] != 18 || !nw[i] || (Q(i)[0x0C] != 0x13 && Q(i)[0x0C] != 0x15)) continue;
        int ew = Q(i)[0x0C] == 0x13, lm = -1;
        for (int m = 0; m < r->nride && lm < 0; m++)
            if (r->ride[m].loop_frames && (r->ride[m].lang == 0xAF || r->ride[m].lang == 0x108) == ew) lm = m;
        if (lm < 0) continue;
        const RideModel *m = &r->ride[lm];
        int hx = Q(i)[7], hy = Q(i)[9];
        for (int q = 0; q < (ew ? 3 : 4); q++) {
            int k = track_at(s, hx + (ew ? q : 0), hy - (ew ? 0 : q));
            if (!k) continue;
            Obj *o = &w->o[k];
            if (q == 0) { obj_set_anim(s, o, m->an_idle); o->lp_anim = (int16_t)m->an_run; o->lp_list = 0; o->model = (int16_t)lm; }
            else o->frame = 0;
            o->lp_frames = (int16_t)m->loop_frames; o->lp_head = nw[i]; o->shape2 = o->state;
        }
        w->r_count[lm]++;
    }
    for (int i = 1; i < 1200; i++)
        if (nw[i] && Q(i)[4] == 4 && r->ride[w->o[nw[i]].model].mode == 6) coaster_open(s, nw[i]);
    /* 3. boutiques, toilettes et fontaines */
    for (int i = 1; i < 1200; i++) {
        if (Q(i)[4] == 10) {
            int m = Q16(i, 0x16) / 107, x = Q(i)[7], y = Q(i)[9];
            if (m < 0 || m >= r->nshop) continue;
            for (int k = 0; k < r->shop[m].ntiles; k++) CLR(x + r->shop[m].tdx[k], y + r->shop[m].tdy[k]);
            int b = place_shop(s, m, x, y);
            if (b > 0) nw[i] = (int16_t)b; else fprintf(stderr, "demo: boutique %d (modèle %d) non posée\n", i, m);
        } else if (Q(i)[4] == 24) {
            int x = Q(i)[7], y = Q(i)[9], kind = Q(i)[0x0C], best = -1;
            for (int m = 0; m < r->ndecor && best < 0; m++) if (m == Q16(i, 0x16) && r->decor[m].kind == kind) best = m;
            for (int m = 0; m < r->ndecor && best < 0; m++) if (r->decor[m].kind == kind) best = m;
            if (best < 0) continue;
            CLR(x, y);
            if (kind == 4) for (int k = 0; k < 6; k++) CLR(x + r->fount_dx[k], y + r->fount_dy[k]);
            int b = place_toilet(s, best, x, y);
            if (b > 0) nw[i] = (int16_t)b; else fprintf(stderr, "demo: décor %d non posé\n", i);
        }
    }
    /* 4. la carte d'origine telle quelle (sols, murets, escaliers de sortie, files, lacs) et le décor posé */
    for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) {
        Tile *t = &w->map[y][x];
        t->type = DT(x, y); t->flags = DF(x, y) & (uint8_t)~TF_SIGN; t->decor = 0; t->dmodel = 0;
        int l = DL(x, y);
        if (l < 0) for (int m = 0; m < r->ndecor; m++) if (r->decor[m].id == l) { t->dmodel = (uint8_t)(m + 1); w->d_count[m]++; w->park.ndecor++; break; }
    }
    /* guichets : sens d'origine (+0x12), posés avant les files de la carte, ils ne s'étaient pas tournés vers elles */
    for (int j = 1; j < 1200; j++)
        if (Q(j)[4] == 6 && nw[j] > 0 && w->o[nw[j]].cls == CL_DOOR) door_face(s, nw[j], Q(j)[0x12]);
    /* 5. personnel, à sa place */
    for (int i = 1; i < 1200; i++) {
        if (Q(i)[4] != 8) continue;
        int ty = Q(i)[0x59], x = Q(i)[7], y = Q(i)[9];
        if (ty < 0 || ty >= r->nstaff) continue;
        int ok = 0;
        for (int rr = 0; rr < 3 && !ok; rr++) for (int dy = -rr; dy <= rr && !ok; dy++) for (int dx = -rr; dx <= rr && !ok; dx++)
            ok = hire_staff(s, ty, x + dx, y + dy) > 0;
    }
#undef DT
#undef DF
#undef DL
#undef Q
#undef Q16
#undef CLR
    w->park.money = 50000000; w->park.committed = 0;
    for (int k = 0; k < 3000; k++) world_tick(s);
    g->toast_timer = 0; g->w.msg_new = 0;
    return 1;
}

/* Parc de démonstration du jeu d'origine chargé tel quel : SAVE/DEMO.GY a le format des sauvegardes (lu par
   l'importeur des sauvegardes DOS, comme 0x10977 le charge pour la démo). Rien n'est recopié dans le projet :
   le fichier est lu dans le dossier du joueur. */
static int load_demo_dos(Game *g)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/../SAVE/DEMO.GY", g->datadir ? g->datadir : ".");
    DosSave ds;
    if (dos_load(&ds, path)) return 0;
    int n = dos_import(&g->sim, &ds, 4, NULL);
    dos_free(&ds);
    if (n <= 0) return 0;
    g->toast_timer = 0; g->w.msg_new = 0; g->w.nnews = 0;
    return 1;
}

static void build_demo_proc(Game *g);
static void build_demo(Game *g)
{
    if (!load_demo_dos(g) && !build_demo_orig(g)) build_demo_proc(g);
}

/* Parc reconstruit par le remake (sans DEMO.GY tel quel) : base fixe du test de non-régression (src/regress.c) */
void game_demo_rebuilt(Game *g) { if (!build_demo_orig(g)) build_demo_proc(g); }

/* Œuf de Pâques : taper « demo » au menu d'accueil ouvre le parc de démonstration d'origine comme une partie */
static int play_demo_park(Game *g)
{
    if (!load_demo_dos(g)) return 0;
    g->w.start_bal = (int32_t)restart_bal(g);
    econ_world_init(&g->sim);
    g->pince = 0; g->lg_tool = 0; g->demo_on = 0; g->demo_t = 0;
    g->aw_seen = g->w.park.aw_year; g->tut = -1;
    memcpy(g->owned, g->w.park.owned, sizeof g->owned); g->nparks = g->w.park.nparks; g->carry = -1;
    g->selected = 0; g->tool = TOOL_NONE; g->window = WIN_NONE; win_close_all(g);
    g->screen = SCREEN_GAME; g->paused = 0; g->menu_open = 0;
    toast(g, T("Parc de démonstration"));
    return 1;
}

static void build_demo_proc(Game *g)
{
    Sim *s = &g->sim; const Rules *r = &g->rules; World *w = &g->w;
    world_new(s, 0x7FBE5, 0, 1);                     /* 0x12452 : graine du lancement */
    w->park.open = 1;
    w->park.money = 50000000; w->park.prev_money = w->park.money;
    /* allées : avenue du bas (y 47), avenue du haut (y 38), trois rues, et le chemin du portail */
    int gx = 32, gy = 58;
    for (int y = 63; y >= 48; y--) for (int x = 18; x < 46; x++) if (props_at(s, x, y) & TP_PATH) { gx = x; gy = y; }
    for (int y = gy; y >= 47; y--) place_path(s, gx, y);
    for (int x = 12; x <= 52; x++) { place_path(s, x, 47); place_path(s, x, 38); }
    for (int y = 38; y <= 47; y++) { place_path(s, 12, y); place_path(s, 32, y); place_path(s, 52, y); }
    for (int y = 47; y <= 55; y++) { place_path(s, 20, y); place_path(s, 44, y); }
    for (int x = 20; x <= 44; x++) place_path(s, x, 55);
    /* attractions « posées » (pas de voie) : la première place qui laisse une case entre l'attraction et l'allée */
    for (int pass = 0; pass < 2; pass++)
        for (int m = 0; m < r->nride; m++) {
            const RideModel *rm = &r->ride[m];
            if (rm->mode != 2 || !rm->ntiles || (pass && rm->ntiles > 4)) continue;
            int done = 0;
            for (int ay = 29; ay <= 57 && !done; ay++) for (int ax = 10; ax <= 54 && !done; ax++) {
                if (!ride_fits(s, m, ax, ay)) continue;
                int near = 0, hx = -1, hy = -1;
                for (int k = 0; k < rm->ntiles && !near; k++) {
                    int fx = ax + rm->tdx[k], fy = ay + rm->tdy[k];
                    for (int d = 0; d < 4 && !near; d++) {
                        int px = fx + DX[d] * 2, py = fy + DY[d] * 2;
                        if (in_map(px, py) && (props_at(s, px, py) & TP_PATH) && !props_at(s, fx + DX[d], fy + DY[d])) { near = 1; hx = px; hy = py; }
                    }
                }
                if (!near) continue;
                int i = place_ride(s, m, ax, ay);
                if (i <= 0) continue;
                place_door(s, i, hx, hy);                                   /* entrée, puis sortie à côté */
                for (int dx = 2; dx <= 6 && w->placing == i; dx++) { place_door(s, i, hx + dx, hy); if (w->placing == i) place_door(s, i, hx - dx, hy); }
                if (w->placing == i) { demolish(s, i); w->placing = 0; w->place_step = 0; continue; }
                w->o[i].open = 1; done = 1;
            }
        }
    /* boutiques : contre une allée */
    for (int m = 0; m < r->nshop; m++) {
        int done = 0;
        for (int ay = 30; ay <= 57 && !done; ay++) for (int ax = 11; ax <= 53 && !done; ax++)
            if (shop_fits(s, m, ax, ay) && demo_near_path(s, ax, ay, 1) && place_shop(s, m, ax, ay) > 0) done = 1;
    }
    /* lac, fontaines, toilettes */
    for (int m = 0; m < r->ndecor; m++) {
        const DecorModel *d = &r->decor[m];
        if (d->tool == 12) { int ok = 0; for (int y = 50; y <= 57 && !ok; y++) for (int x = 47; x <= 54 && !ok; x++) ok = place_lake(s, m, x, y, 0) > 0;
                             for (int y = 29; y <= 34 && !ok; y++) for (int x = 10; x <= 18 && !ok; x++) ok = place_lake(s, m, x, y, 0) > 0; }
        if (d->tool == 15 && (d->kind == 2 || d->kind == 4)) {
            int n = 0;
            for (int ay = 31; ay <= 57 && n < (d->kind == 4 ? 2 : 1); ay += 3) for (int ax = 13; ax <= 51 && n < (d->kind == 4 ? 2 : 1); ax += 2)
                if (demo_near_path(s, ax, ay, 1) && place_toilet(s, m, ax, ay) > 0) n++;
        }
    }
    /* arbres et massifs sur l'herbe libre, plus serrés loin des allées */
    int ntree = 0, tm[16];
    for (int m = 0; m < r->ndecor && ntree < 16; m++) if (r->decor[m].tool == 7) tm[ntree++] = m;
    for (int y = 27; y <= 59 && ntree; y++) for (int x = 8; x <= 56; x++) {
        if (props_at(s, x, y) || demo_near_path(s, x, y, 1)) continue;
        if (rnd(s, 100) < (demo_near_path(s, x, y, 2) ? 25 : 55)) place_tree(s, x, y, tm[rnd(s, ntree)]);
    }
    /* personnel : nettoyeurs, artistes, mécaniciens sur l'avenue */
    for (int t = 0; t < r->nstaff; t++) {
        int n = r->staff[t].init == 0x16 ? 3 : r->staff[t].init == 2 ? 2 : r->staff[t].init == 8 ? 2 : 0;
        for (int k = 0; k < n; k++) hire_staff(s, t, 16 + k * 9 + t, 47);
    }
    for (int k = 0; k < 3000; k++) world_tick(s);
    g->toast_timer = 0; g->w.msg_new = 0;
    g->w.camx = 32 * 24 + 44 * 8 - 320; g->w.camy = 44 * 16 - 230;
}

/* Texte d'origine (majuscules du DOS) en phrase : « NOM DU PARC » → « Nom du parc » */
static const char *lang_nice(Game *g, int group, int k)
{
    static char buf[8][320]; static int n;
    char *b = buf[n++ & 7];
    snprintf(b, 320, "%s", lang_group(&g->lang, group, k));
    sentence_case(b);
    return b;
}

/* Rangée de choix exclusifs (boutons Platinum, le choisi reste enfoncé) */
static int choice_row(Game *g, int x, int y, int w, int n, int first, int cur)
{
    int bw = (w - (n - 1) * 6) / n;
    for (int i = 0; i < n; i++)
        if (ui_button(&g->ui, x + i * (bw + 6), y, bw, 28, lang_nice(g, 22, first + i), 14, cur == i ? 3 : 0)) cur = i;
    return cur;
}

/* Nouvelle partie : le formulaire du joueur (0x576FE, libellés du groupe LANG 22), refait en fenêtre Platinum */
static void ui_setup_screen(Game *g)
{
    g->click_snd = 0x1A;   /* 0x576FE : BUTTON3 */
    Ui *u = &g->ui;
    int w = 640, h = 592, x = (UI_W - w) / 2, y = (UI_H - h) / 2;
    if (y < 10) y = 10;
    ui_window_platinum(u, x, y, w, h, lang_nice(g, 22, 0), NULL, NULL, 1);
    int lx = x + 28, fx = x + 220, fw = w - 248, ly = y + 52;
    ui_group(u, x + 16, ly, w - 32, 150, T("Propriétaire"));
    ly += 18;
    ui_text(u, lx, ly + 7, 15, FONT_BOLD, COL_TEXT, ALIGN_LEFT, "%s", lang_nice(g, 22, 1));
    ui_textfield(u, 1, fx, ly, fw, 30, g->np_name, sizeof g->np_name, g->frame_count); ly += 40;
    ui_text(u, lx, ly + 7, 15, FONT_BOLD, COL_TEXT, ALIGN_LEFT, "%s", lang_nice(g, 22, 2));
    ui_textfield(u, 2, fx, ly, fw, 30, g->np_nick, sizeof g->np_nick, g->frame_count); ly += 40;
    ui_text(u, lx, ly + 7, 15, FONT_BOLD, COL_TEXT, ALIGN_LEFT, "%s", lang_nice(g, 22, 5));
    ui_textfield(u, 3, fx, ly, fw, 30, g->np_park, sizeof g->np_park, g->frame_count); ly += 54;
    ui_group(u, x + 16, ly, w - 32, 250, T("Partie"));
    ly += 20;
    static const int LBL[6] = { 6, 7, 8, 9, 10, 11 }, NCH[6] = { 3, 3, 3, 4, 3, 2 }, FIRST[6] = { 14, 17, 20, 23, 27, 30 };
    int *val[6] = { &g->new_mode, &g->new_vis, &g->new_diff, &g->new_rivals, &g->new_force, &g->new_played };
    for (int k = 0; k < 6; k++) {
        ui_text(u, lx, ly + 6, 15, FONT_BOLD, COL_TEXT, ALIGN_LEFT, "%s", lang_nice(g, 22, LBL[k]));
        *val[k] = choice_row(g, fx, ly, fw, NCH[k], FIRST[k], *val[k]);
        ly += 38;
    }
    ui_text(u, x + 28, y + h - 92, 13, FONT_REGULAR, 0xFF666666u, ALIGN_LEFT,
            g->new_played ? T("« Non » : une visite guidée vous apprendra à construire un petit parc.") : T("Concurrents : seulement en simulation Globale."));
    if (ui_button(u, x + w - 330, y + h - 56, 130, 34, T("Annuler"), 15, 0)) { g->screen = SCREEN_MENU; u->focus = 0; }
    if (ui_button(u, x + w - 180, y + h - 56, 156, 34, T("Carte du monde"), 15, 1)) {
        if (!g->np_park[0]) { toast(g, T("Donnez un nom à votre parc")); u->focus = 3; }
        else { g->screen = SCREEN_WORLD; u->focus = 0; g->hover_country = -1; }
    }
}

static void country_line(Game *g, int x, int y, int w, const char *label, const char *val)
{
    Ui *u = &g->ui;
    ui_text(u, x, y, 13, FONT_BOLD, 0xFF444444u, ALIGN_LEFT, "%s", label);
    ui_text(u, x + w, y, 13, FONT_REGULAR, COL_TEXT, ALIGN_RIGHT, "%s", val);
}

/* Carte du monde (refaite) : on choisit le pays où construire le parc. Le terrain se paie sur l'argent de
   départ (0x32186) : au début, seul un terrain gratuit est à la portée du joueur, comme dans le jeu. */
static void ui_world_screen(Game *g)
{
    g->click_snd = 0x1A;   /* 0x560D2 / 0x576FE : BUTTON3 */
    Ui *u = &g->ui;
    const Rules *r = &g->rules;
    long money = g->carry >= 0 ? g->carry : r->start_money[g->new_diff < 0 || g->new_diff > 2 ? 1 : g->new_diff];
    int pw = 330, gap = 12;
    int mw = UI_W - pw - gap - 16 - 16 - 16, mh = mw * 420 / 960;   /* marges, bord de la fenêtre de carte */
    if (mh > UI_H - 60) { mh = UI_H - 60; mw = mh * 960 / 420; }
    int ph = mh + 44 < 590 ? 590 : mh + 44;               /* la fiche du pays garde sa hauteur */
    if (ph > UI_H - 16) ph = UI_H - 16;
    int wx = (UI_W - (mw + 16 + gap + pw)) / 2, wy = (UI_H - ph) / 2 + (ph - (mh + 44)) / 2;
    if (wx < 8) wx = 8;
    if (wy < 8) wy = 8;
    ui_window_platinum(u, wx, wy, mw + 16, mh + 44, T("Carte du monde"), NULL, NULL, 1);
    int ix = wx + 8, iy = wy + 36;
    if (g->map_img >= 0) ui_image(u, g->map_img, ix, iy, mw, mh);
    else ui_rect(u, ix, iy, mw, mh, 0, 0xFF2F78B8u);
    /* repères des pays */
    g->hover_country = -1;
    for (int i = 0; i < r->ncountry; i++) {
        double lon, lat, px, py;
        if (!worldmap_country_pos(r->country[i].name, &lon, &lat)) continue;
        worldmap_project(lon, lat, mw, mh, &px, &py);
        int cx = ix + (int)px, cy = iy + (int)py;
        if (ui_hover(u, cx - 10, cy - 10, 20, 20)) g->hover_country = i;
    }
    for (int i = 0; i < r->ncountry; i++) {
        double lon, lat, px, py;
        if (!worldmap_country_pos(r->country[i].name, &lon, &lat)) continue;
        worldmap_project(lon, lat, mw, mh, &px, &py);
        int cx = ix + (int)px, cy = iy + (int)py;
        int ok = (long)r->country[i].land * 100000 <= money;   /* 0x56532 cas 0x0E : seul le prix compte, même un pays déjà eu */
        int sel = i == g->sel_country, hov = i == g->hover_country;
        uint32_t fill = g->owned[i] ? 0xFF4F7FDFu : ok ? 0xFF3FBF4Fu : 0xFFD04040u;
        int rad = sel ? 8 : hov ? 7 : 6;
        if (sel) {                                        /* anneau qui pulse autour du pays choisi */
            int pr = 11 + (int)((g->frame_count / 4) % 6);
            ui_rect(u, cx - pr, cy - pr, pr * 2, pr * 2, pr, 0x50FFFFFFu);
        }
        ui_rect(u, cx - rad + 1, cy - rad + 2, rad * 2, rad * 2, rad, 0x60000000u);   /* ombre */
        ui_rect(u, cx - rad - 1, cy - rad - 1, rad * 2 + 2, rad * 2 + 2, rad + 1, 0xFF000000u);
        ui_rect(u, cx - rad, cy - rad, rad * 2, rad * 2, rad, fill);
        ui_rect(u, cx - rad / 2 - 1, cy - rad / 2 - 1, rad / 2 + 1, rad / 2 + 1, rad / 2, 0xB0FFFFFFu);   /* reflet */
        if (hov || sel) {
            const char *nm = lang_nice(g, 21, r->country[i].name);
            int tw = ui_text_width(u, nm, 13, FONT_BOLD) + 14;
            int bx = cx - tw / 2, by = cy - rad - 26;
            if (bx < ix + 2) bx = ix + 2;
            if (bx + tw > ix + mw - 2) bx = ix + mw - 2 - tw;
            if (by < iy + 2) by = cy + rad + 6;
            ui_rect(u, bx, by, tw, 20, 4, 0xFF000000u);
            ui_rect(u, bx + 1, by + 1, tw - 2, 18, 3, 0xFFFFFFCCu);
            ui_text(u, bx + tw / 2, by + 3, 13, FONT_BOLD, COL_TEXT, ALIGN_CENTER, "%s", nm);
        }
    }
    if (g->hover_country >= 0 && u->pressed) { g->sel_country = g->hover_country; u->clicks++; }
    ui_block(u, ix, iy, mw, mh);
    /* légende */
    int ly = iy + mh - 26;
    ui_rect(u, ix + 8, ly, g->nparks ? 360 : 250, 20, 4, 0xC0FFFFFFu);
    if (g->nparks) { ui_rect(u, ix + 246, ly + 5, 10, 10, 5, 0xFF4F7FDFu); ui_text(u, ix + 262, ly + 3, 12, FONT_REGULAR, COL_TEXT, ALIGN_LEFT, T("déjà à vous")); }
    ui_rect(u, ix + 16, ly + 5, 10, 10, 5, 0xFF3FBF4Fu); ui_text(u, ix + 32, ly + 3, 12, FONT_REGULAR, COL_TEXT, ALIGN_LEFT, T("à votre portée"));
    ui_rect(u, ix + 136, ly + 5, 10, 10, 5, 0xFFD04040u); ui_text(u, ix + 152, ly + 3, 12, FONT_REGULAR, COL_TEXT, ALIGN_LEFT, T("trop cher"));

    /* fiche du pays (rangées de 0xB9EE0, libellés du groupe LANG 21) */
    int px = wx + mw + 16 + gap, py = (UI_H - ph) / 2;
    const Country *c = r->ncountry ? &r->country[g->sel_country] : NULL;
    ui_window_platinum(u, px, py, pw, ph, c ? lang_nice(g, 21, c->name) : T("Pays"), NULL, NULL, 1);
    if (!c) return;
    int x = px + 18, w = pw - 36, y = py + 46, lh = 21;
    char v[96];
    long price = (long)c->land * 100000;
    if (!c->land) snprintf(v, sizeof v, "%s", lang_nice(g, 6, 92)); else fmt_money(v, sizeof v, price);
    country_line(g, x, y, w, lang_nice(g, 21, 17), v); y += lh;
    country_line(g, x, y, w, lang_nice(g, 21, 65), lang_nice(g, 6, 103 + (c->diff < 5 ? c->diff : 4))); y += lh + 4;
    ui_etched_line(u, x, y, w); y += 8;
    static const int PL[3] = { 5, 6, 7 };
    for (int k = 0; k < 3; k++) {
        char n[48]; fmt_money(n, sizeof n, (long)c->pop[k] * 100000);
        char *e = n; while (*e && (*e < '0' || *e > '9')) e++;    /* sans le symbole monétaire */
        country_line(g, x, y, w, lang_nice(g, 21, PL[k]), e); y += lh;
    }
    snprintf(v, sizeof v, "%d.%02d %%", c->inflation / 100, c->inflation % 100); country_line(g, x, y, w, lang_nice(g, 21, 8), v); y += lh;
    snprintf(v, sizeof v, "%d.%02d %%", c->interest / 100, c->interest % 100); country_line(g, x, y, w, lang_nice(g, 21, 9), v); y += lh;
    country_line(g, x, y, w, lang_nice(g, 21, 10), lang_nice(g, 21, 18 + (c->econ < 5 ? c->econ : 4))); y += lh;
    snprintf(v, sizeof v, "%d", c->taxfree); country_line(g, x, y, w, lang_nice(g, 21, 11), v); y += lh;
    snprintf(v, sizeof v, "%d.%02d", c->tax / 100, c->tax % 100); country_line(g, x, y, w, lang_nice(g, 21, 12), v); y += lh + 4;
    ui_etched_line(u, x, y, w); y += 8;
    for (int row = 0; row < 2; row++) {                  /* climat et terrain : un bit par particularité */
        int bits = row ? c->terrain : c->climate, base = row ? 29 : 24, none = row ? 28 : 23;
        char t[160] = "";
        for (int k = 0; k < 5; k++) if (bits & (1 << k)) {
            if (t[0]) strncat(t, ", ", sizeof t - strlen(t) - 1);
            strncat(t, lang_nice(g, 21, base + k), sizeof t - strlen(t) - 1);
        }
        if (!t[0]) snprintf(t, sizeof t, "%s", lang_nice(g, 21, none));
        ui_text(u, x, y, 13, FONT_BOLD, 0xFF444444u, ALIGN_LEFT, "%s", lang_nice(g, 21, row ? 14 : 13));
        y += 17;
        y += text_wrap(u, x + 10, y, w - 10, 13, FONT_REGULAR, COL_TEXT, t) + 2;
    }
    int ok = price <= money;                         /* 0x56532 cas 0x0E : un terrain déjà eu se rachète (0xD66F8 ne sert qu'au drapeau de la carte) */
    char m[48]; fmt_money(m, sizeof m, money);
    ui_text(u, x, py + ph - 108, 13, FONT_REGULAR, 0xFF444444u, ALIGN_LEFT, T("Votre capital : %s"), m);
    if (!ok) ui_text(u, x, py + ph - 88, 13, FONT_BOLD, COL_BAD, ALIGN_LEFT, "%s", T("Terrain trop cher pour vous"));
    else if (g->owned[g->sel_country]) ui_text(u, x, py + ph - 88, 13, FONT_REGULAR, 0xFF444444u, ALIGN_LEFT, "%s", T("Vous avez déjà eu un parc ici"));
    if (ui_button(u, x, py + ph - 56, 110, 34, g->carry >= 0 ? T("Menu") : T("Retour"), 15, 0)) { if (g->carry >= 0) { g->carry = -1; memset(g->owned, 0, sizeof g->owned); g->nparks = 0; g->screen = SCREEN_MENU; } else g->screen = SCREEN_SETUP; }
    if (ui_button(u, x + w - 170, py + ph - 56, 170, 34, ok ? T("Acheter le terrain") : T("Trop cher"), 15, ok ? 1 : 0) && ok) {
        g->click_snd = 0x19;                                   /* 0x56532 cas 0x0E : BUTTON2 */
        snprintf(g->toast, sizeof g->toast, "%s", "");
        game_new(g);
    }
}

/* Rectangle « pixel art » : coins en escalier de deux marches de p points */

/* Bouton coloré de l'écran d'accueil (indépendant du thème), façon pixel art */
/* Bouton du menu d'accueil, à la manière des boutons de 1994 (HPANEL-0) : contour noir arrondi, bleu ciel au grain
   d'origine, reflets clairs en haut à gauche, ombre bleu foncé ; survolé = sable (comme l'icône choisie du jeu).
   Sans les fichiers du jeu : couleur unie. `col` : pastille de couleur à gauche (repère de l'entrée). */
static int menu_btn_sz(Ui *u, int x, int y, int w, int h, const char *label, uint32_t col, int sz, int sel);
static int menu_btn(Ui *u, int x, int y, int w, int h, const char *label, uint32_t col) { return menu_btn_sz(u, x, y, w, h, label, col, 20, 0); }
/* bouton du menu d'accueil, façon 1994 : bleu granuleux, sable au survol (ou choisi) */
static int menu_btn_sz(Ui *u, int x, int y, int w, int h, const char *label, uint32_t col, int sz, int sel)
{
    int on = ui_hover(u, x, y, w, h), hov = on || sel, down = (u->down & 1) && on, dy = down ? 2 : 0, R = 10;
    uint32_t f = hov ? 0xFFFFDB86u : 0xFF6DC3FFu, lt = hov ? 0xFFFFF3B0u : 0xFF96EFFFu, dk = hov ? 0xFFEF8641u : 0xFF2859A6u;
    ui_rect(u, x + 4, y + 6, w, h, R, 0x70000000u);                        /* ombre */
    ui_rect(u, x, y + dy, w, h, R, hov ? 0xFF6B3410u : 0xFF0C2C65u);      /* liseré fin, marine (sable : brun) */
    ui_rect(u, x + 1, y + 1 + dy, w - 2, h - 2, R - 1, down ? lt : dk);
    ui_rect(u, x + 1, y + 1 + dy, w - 5, h - 5, R - 1, down ? dk : lt);
    ui_rect(u, x + 4, y + 4 + dy, w - 8, h - 8, R - 3, f);
    int tex = hov ? ui_tex_face : ui_tex_blue;
    if (tex >= 0) ui_tile(u, tex, x + 8, y + 7 + dy, w - 16, h - 14, hov ? 3 : 2);
    (void)col;                                                            /* plus de pastille de couleur */
    uint32_t ink = hov ? 0xFF753C14u : 0xFF0C2C65u, glow = hov ? 0x90FFF3B0u : 0x80BAFFFFu;
    ui_text(u, x + w / 2 + 1, y + dy + (h - sz) / 2 + 1, sz, FONT_BOLD, glow, ALIGN_CENTER, "%s", label);
    ui_text(u, x + w / 2, y + dy + (h - sz) / 2, sz, FONT_BOLD, ink, ALIGN_CENTER, "%s", label);
    ui_block(u, x, y, w, h + 6);
    if (ui_hover(u, x, y, w, h) && u->pressed) return ui_take(u);
    return 0;
}

/* Écran d'accueil : le parc de démonstration en fond plein écran, logo et menu centrés */
/* F9 (et Options > Affichage) : interface OpenTP ⇄ Legacy, à tout moment en jeu ou au menu */
static void interface_toggle(Game *g)
{
    if (g->lg_scr) { lf_leave(g); lg_shut(g, 0); }
    g->lg_scr = 0; g->menu_open = 0; g->legacy = !g->legacy;
    if (g->legacy) win_close_all(g);                 /* les fenêtres d'OpenTP restaient par-dessus l'écran d'origine */
    apply_theme(g); settings_save(g);
    toast(g, g->legacy ? T("Interface Legacy (1994) — F9 pour revenir") : T("Interface OpenTP — F9 pour Legacy"));
}

/* logo OpenTP, dessiné par le programme (logo.c), 640 pixels de large */
static int logo_img(Ui *u, int *h)
{
    static int id = -2, lh = 170;
    if (id == -2) { ImageRGBA im; id = otp_logo(&im, 640) == 0 ? (lh = im.h, ui_add_image(u, im)) : -1; }
    if (h) *h = lh;
    return id;
}

/* Nouvelle partie : deux cartes. OpenTP → formulaire moderne ; Legacy → formulaire et carte du monde de 1994. */
static void new_game_cards(Game *g)
{
    ui_layer(&g->ui);
    Ui *u = &g->ui;
    static int shot = -2;                                  /* écran de titre d'origine (MMENU-0, 320 × 200), lu chez le joueur */
    if (shot == -2) {
        shot = -1; size_t nb = 0, np = 0;
        uint8_t *bg = otp_load_file(g->datadir, "MMENU-0.DAT", &nb), *pl = otp_load_file(g->datadir, "MPALETTE.DAT", &np);
        if (bg && pl && nb >= 64000 && np >= 768) {
            ImageRGBA im = { 320, 200, malloc(320 * 200 * 4) };
            if (im.px) {
                for (int k = 0; k < 64000; k++) { const uint8_t *c = &pl[bg[k] * 3]; im.px[k] = 0xFF000000u | (uint32_t)(c[0] * 255 / 63) << 16 | (uint32_t)(c[1] * 255 / 63) << 8 | (uint32_t)(c[2] * 255 / 63); }
                shot = ui_add_image(u, im);
            }
        }
        free(bg); free(pl);
    }
    ui_rect(u, 0, 0, UI_W, UI_H, 0, 0xE8060A14u);
    ui_text(u, UI_W / 2, 90, 30, FONT_BOLD, 0xFFFFD34Du, ALIGN_CENTER, "%s", T("Nouvelle partie"));
    ui_text(u, UI_W / 2, 132, 15, FONT_REGULAR, 0xFFE6E9F0u, ALIGN_CENTER, "%s", T("Choisissez l'interface (F9 pour changer à tout moment)"));
    int cw = 360, ch = 400, gap = 50, cx = UI_W / 2 - cw - gap / 2, cy = 170, pick = 0;
    for (int k = 0; k < 2; k++) {
        int x = cx + k * (cw + gap), hov = ui_hover(u, x, cy, cw, ch);
        uint32_t acc = k == 0 ? 0xFFD8403Au : 0xFF4586E7u;
        ui_rect(u, x + 6, cy + 10, cw, ch, 14, 0x80000000u);
        ui_rect(u, x - (hov ? 3 : 0), cy - (hov ? 3 : 0), cw + (hov ? 6 : 0), ch + (hov ? 6 : 0), 14, hov ? 0xFFFFD34Du : 0xFF14161Cu);
        ui_rect(u, x + 3, cy + 3, cw - 6, ch - 6, 12, 0xFFF4EBD6u);
        ui_rect(u, x + 3, cy + 3, cw - 6, 56, 12, acc); ui_rect(u, x + 3, cy + 40, cw - 6, 19, 0, acc);
        ui_text(u, x + cw / 2, cy + 18, 22, FONT_BOLD, 0xFFFFFFFFu, ALIGN_CENTER, "%s", k == 0 ? T("OpenTP") : T("Legacy (1994)"));
        int px = x + 20, py = cy + 74, pw = cw - 40, ph = pw * 200 / 320;
        ui_rect(u, px - 2, py - 2, pw + 4, ph + 4, 4, 0xFF14161Cu);
        if (k == 1 && shot >= 0) ui_image(u, shot, px, py, pw, ph);      /* l'écran de titre de 1994 */
        else {                                                           /* le parc de démonstration, vu par le remake */
            static int live = -1;                                        /* copie de la vue du parc (rafraîchie 3 fois par seconde) */
            enum { VW = 480, VH = 300 };
            if (live < 0) { ImageRGBA im = { VW, VH, calloc(VW * VH, 4) }; if (im.px) live = ui_add_image(u, im); }
            if (live >= 0 && g->fb.px && g->fb.w >= VW && g->fb.h >= VH && (g->frame_count % 10 == 0 || u->img_rev[live] == 0)) {
                uint32_t *d = u->images[live].px; int ox = (g->fb.w - VW) / 2, oy = (g->fb.h - VH) / 2;
                for (int yy = 0; yy < VH; yy++) for (int xx = 0; xx < VW; xx++) {
                    uint8_t c = g->fb.px[(oy + yy) * g->fb.w + ox + xx];
                    d[yy * VW + xx] = 0xFF000000u | (uint32_t)g->vpal.rgb[c * 3] << 16 | (uint32_t)g->vpal.rgb[c * 3 + 1] << 8 | g->vpal.rgb[c * 3 + 2];
                }
                u->img_rev[live]++;
            }
            if (live >= 0) ui_image(u, live, px, py, pw, ph); else ui_rect(u, px, py, pw, ph, 0, 0xFF5C9A34u);
            int lgh, lg = logo_img(u, &lgh);                              /* le logo, en petit, sur l'aperçu */
            if (lg >= 0) ui_image(u, lg, px + 4, py + 4, 150, 150 * lgh / 640);
        }
        const char *d1 = k == 0 ? T("Fenêtres, onglets, listes, thèmes,") : T("L'interface d'origine, à l'identique :");
        const char *d2 = k == 0 ? T("améliorations facultatives.") : T("barre d'icônes, écrans plein écran.");
        ui_text(u, x + cw / 2, py + ph + 22, 14, FONT_REGULAR, 0xFF1E2230u, ALIGN_CENTER, "%s", d1);
        ui_text(u, x + cw / 2, py + ph + 42, 14, FONT_REGULAR, 0xFF1E2230u, ALIGN_CENTER, "%s", d2);
        ui_text(u, x + cw / 2, cy + ch - 44, 15, FONT_BOLD, acc, ALIGN_CENTER, "%s", (g->legacy == k) ? T("(interface actuelle)") : "");
        if (hov && u->pressed) { pick = k + 1; u->pressed = 0; }
    }
    if (menu_btn(u, UI_W / 2 - 90, cy + ch + 30, 180, 44, T("Retour"), 0xFF5A6070u)) g->ng_pick = 0;
    ui_block(u, 0, 0, UI_W, UI_H);
    if (!pick) return;
    u->clicks++; g->ng_pick = 0;
    if (g->legacy != (pick == 2)) { g->legacy = pick == 2; apply_theme(g); settings_save(g); }
    g->carry = -1; memset(g->owned, 0, sizeof g->owned); g->nparks = 0;
    if (!g->form_init) {                                /* valeurs au lancement du jeu d'origine (0x19EEE) */
        g->form_init = 1; g->new_mode = 2; g->new_diff = 1; g->new_vis = 0; g->new_rivals = 0; g->new_force = 0; g->new_played = 0;
    }
    g->screen = SCREEN_SETUP; g->ui.focus = 1;
    if (g->legacy) { g->ui.typed[0] = 0; g->ui.backspace = 0; FR_t = 1; FR_state = 1; g->boot_t = 1; music_floppy(g->music, 4600); }   /* formulaire d'origine (lg_form), précédé de l'écran DOS */
}

static void ui_main_menu(Game *g)
{
    Ui *u = &g->ui;
    ui_grad(u, 0, 0, UI_W, UI_H / 2, 0, 0x70060A14u, 0xA8060A14u);    /* voile : plus sombre au centre et en bas */
    ui_grad(u, 0, UI_H / 2, UI_W, UI_H - UI_H / 2, 0, 0xA8060A14u, 0xD0060A14u);
    int logo_h, logo = logo_img(u, &logo_h), logo_w = 640;
    int lw = UI_W - 120 < 560 ? UI_W - 120 : 560, lh = lw * logo_h / logo_w;
    int bw = 340, bh = 54, gap = 18, nb = 4 + (g->has_save != 0) + (movie_exists(g, -3) != 0);
    /* petite fenêtre ou interface agrandie : on resserre les boutons, puis on réduit le logo, pour que tout tienne */
    int avail = UI_H - 40 - 34, full;
    #define MENU_H() (lh + 26 + 30 + nb * bh + (nb - 1) * gap + 30)
    while ((full = MENU_H()) > avail && (bh > 42 || gap > 10)) { if (gap > 10) gap--; else bh--; }
    if ((full = MENU_H()) > avail) { int lh2 = lh - (full - avail); if (lh2 < lh * 55 / 100) lh2 = lh * 55 / 100; lw = lw * lh2 / lh; lh = lh2; }
    int blockh = MENU_H() - 30;
    #undef MENU_H
    int ly = (UI_H - 34 - blockh) / 2 - 10; if (ly < 20) ly = 20;
    int lx = (UI_W - lw) / 2;
    if (logo >= 0) ui_image(u, logo, lx, ly, lw, lh);        /* l'ombre portée est dans l'image */
    else {
        int tsz = 56; while (tsz > 24 && ui_text_width(u, "OpenTP", tsz, FONT_BOLD) > lw) tsz -= 2;
        ui_text(u, UI_W / 2 + 3, ly + 4 + (lh - tsz) / 2, tsz, FONT_BOLD, 0x90000000u, ALIGN_CENTER, "OpenTP");
        ui_text(u, UI_W / 2, ly + (lh - tsz) / 2, tsz, FONT_BOLD, 0xFFFFD34Du, ALIGN_CENTER, "OpenTP");
    }
    int ty = ly + lh + (bh < 54 ? 14 : 26);
    int bx = (UI_W - bw) / 2, by = ty + 30;
    {   /* panneau des écrans de 1994 : sable granuleux, biseau orangé, coins ronds */
        int nbt = nb;
        int px0 = bx - 28, py0 = by - 24, pw0 = bw + 56, ph0 = nbt * (bh + gap) - gap + 48 + 6;
        ui_rect(u, px0 + 6, py0 + 8, pw0, ph0, 16, 0x80000000u);
        ui_rect(u, px0, py0, pw0, ph0, 16, 0xFF000000u);
        ui_rect(u, px0 + 2, py0 + 2, pw0 - 4, ph0 - 4, 14, 0xFFEF8641u);
        ui_rect(u, px0 + 2, py0 + 2, pw0 - 8, ph0 - 8, 14, 0xFFFFF3B0u);
        ui_rect(u, px0 + 6, py0 + 6, pw0 - 12, ph0 - 12, 11, 0xFFFFDB86u);
        if (ui_tex_face >= 0) ui_tile(u, ui_tex_face, px0 + 10, py0 + 10, pw0 - 20, ph0 - 20, 3);
    }
    if (menu_btn(u, bx, by, bw, bh, T("Nouvelle partie"), 0xFFD8403Au)) { g->ng_pick = 1; u->pressed = 0; }   /* choix OpenTP / Legacy ; le clic ne compte pas pour les cartes */
    by += bh + gap;
    if (g->has_save) {
        if (menu_btn(u, bx, by, bw, bh, T("Continuer"), 0xFF3FA45Au)) {
            if (game_load(g) == 0) { g->screen = SCREEN_GAME; g->paused = 0; } else toast(g, T("Sauvegarde illisible"));
        }
        by += bh + gap;
    }
    if (menu_btn(u, bx, by, bw, bh, T("Charger une partie"), 0xFF3A86D0u)) g->slots_mode = 2;
    by += bh + gap;
    if (movie_exists(g, -3) && menu_btn(u, bx, by, bw, bh, T("Introduction"), 0xFF8A5AC8u)) movie_start(g, 3, 0, 0);
    if (movie_exists(g, -3)) by += bh + gap;
    if (menu_btn(u, bx, by, bw, bh, T("Options"), 0xFFE39A2Au)) g->opt_open = 1;
    by += bh + gap;
    if (menu_btn(u, bx, by, bw, bh, T("Quitter"), 0xFF5A6070u)) g->quit = 1;
    ui_text(u, UI_W / 2, UI_H - 30, 13, FONT_REGULAR, 0xB0E6E9F0u, ALIGN_CENTER, "Arthurblême 2026 · Bullfrog 1994");
    if (g->ng_pick) new_game_cards(g);
    {   /* langue, en bas à gauche : la liste s'ouvre vers le haut */
        static int lopen = 0;
        int lw2 = 160, lh2 = 34, lx2 = 20, ly2 = UI_H - 20 - lh2;
        char lab[48]; snprintf(lab, sizeof lab, "%s %s", tr_lang_name(g->lang_id), lopen ? "v" : "^");
        if (menu_btn_sz(u, lx2, ly2, lw2, lh2, lab, 0, 14, lopen)) lopen = !lopen;
        else if (lopen) {
            int hit = 0;
            for (int k = 0; k < TR__COUNT; k++) {
                int yk = ly2 - (TR__COUNT - k) * (lh2 + 4) - 4;
                if (menu_btn_sz(u, lx2, yk, lw2, lh2, tr_lang_name(k), 0, 14, g->lang_id == k)) {
                    hit = 1; if (g->lang_id != k) { game_set_lang(g, k); settings_save(g); }
                }
            }
            if (hit || (u->pressed && !ui_hover(u, lx2, ly2 - TR__COUNT * (lh2 + 4) - 4, lw2, TR__COUNT * (lh2 + 4) + 4 + lh2))) lopen = 0;
        }
    }
}

static void ui_toast(Game *g)
{
    if (g->toast_timer <= 0 || g->screen == SCREEN_GAME) return;
    Ui *u = &g->ui;
    int tw = ui_text_width(u, g->toast, 15, FONT_REGULAR) + 36;
    int x = (UI_W - tw) / 2, y = TOP_H + 22;
    if (g->screen == SCREEN_MENU) y = UI_H - 90;
    ui_balloon(u, x, y, tw, 34, x + 30);                   /* bulle d'aide (Balloon Help) */
    ui_text(u, UI_W / 2, y + 9, 15, FONT_REGULAR, COL_TEXT, ALIGN_CENTER, "%s", g->toast);
}

/* Objet cliqué sur une case : construction, sinon un visiteur ou un employé */
static int pick(Game *g, int tx, int ty)
{
    if (!in_map(tx, ty)) return 0;
    const Tile *t = &g->w.map[ty][tx];
    if (t->bld && g->w.o[t->bld].cls != CL_GATE) return t->bld;
    for (int k = t->occ; k; k = g->w.o[k].tnext)
        if (g->w.o[k].cls == CL_STAFF || g->w.o[k].cls == CL_INTRUDER) return k;
    return t->occ;
}

/* ------------------------------------------------------- cycle */

/* taille de la vue du parc (Legacy : 320 × 218 points, affichés × 2 dans l'image 640 × 480 au-dessus du panneau) */
static void world_set_size(Game *g, int ww, int wh)
{
    if (ww == world_w && wh == world_h && g->fb.px) return;
    int cx = g->w.camx + world_w / 2, cy = g->w.camy + world_h / 2;
    world_w = ww; world_h = wh;
    surf_free(&g->fb); surf_alloc(&g->fb, world_w, world_h);
    g->w.camx = (int16_t)(cx - world_w / 2); g->w.camy = (int16_t)(cy - world_h / 2);
}
static int lg_view(const Game *g) { return g->legacy && g->screen == SCREEN_GAME; }
static int lg_vs(const Game *g) { return g->lg_svga ? 1 : 2; }       /* points d'écran (repère 640 × 480) par point du parc */
int game_world_scale(const Game *g) { return lg_view(g) ? lg_vs(g) : world_zoom; }   /* points d'écran par point du monde */
int game_ui_zoom(const Game *g) { int z = g->ui_zoom; return z == 125 || z == 150 || z == 175 || z == 200 ? z : 100; }

/* outil d'origine (0xD6670) correspondant à l'état du remake */
static int orig_tool(const Game *g)
{
    if (g->pince > 0 || g->lg_tool == 0x13) return 0x13;          /* la pince */
    if (g->w.route_edit) return 0x14;                             /* tracé de tournée */
    switch (g->tool) {
    case TOOL_NONE: return g->lg_tool == 0x15 ? 0x15 : g->lg_tool == 8 ? 8 : 0;
    case TOOL_ITEM: {
        int k = g->defs[g->tool_def].kind;
        return k == ITEM_FENCE ? 1 : k == ITEM_PATH ? 2 : k == ITEM_QUEUE ? 3 : k == ITEM_LAKE ? 4 : k == ITEM_TREE ? 9 : k == ITEM_ONEWAY ? 0xD : 5;
    }
    case TOOL_TRACK: { int md = g->rules.ride[g->track_model].mode; return md == 4 ? 4 : md == 28 ? 0x10 : 10; }
    case TOOL_DOOR: return 0x11;
    case TOOL_SIGN: return 0xE;
    default: return -1;                                           /* bulldozer : outil propre au remake */
    }
}

/* Pointeur de la souris (0x116E4, 0x7DDD7) : image MPOINTER 0xB52C1[outil 0xD6670] dans le parc, 0xB52C1[0] sur les
   écrans d'origine ; il est posé coin haut-gauche sur la souris (0x7D000), à la résolution de l'écran 640 × 480 */
int game_pointer(const Game *g)
{
    if (!g->pointer.count) return 0;
    if (g->ptr_force > 0 && g->ptr_force < g->pointer.count) return g->ptr_force;
    int t = g->screen == SCREEN_GAME && !g->lg_scr ? orig_tool(g) : 0;
    int i = t < 0 ? 4 : g->rules.tab[0x52C1 + t];                 /* bulldozer (remake) : image 4, inutilisée à l'origine */
    return i > 0 && i < g->pointer.count ? i : 0;
}

void game_resize(Game *g, int w, int h)
{
    if (w < 960) w = 960;
    if (h < 600) h = 600;
    if (w > 4096) w = 4096;
    if (h > 2560) h = 2560;
    if (w == ui_w && h == ui_h && g->fb.px) return;
    int cx = g->w.camx + world_w / 2, cy = g->w.camy + world_h / 2;   /* garde le même centre de vue */
    ui_w = w; ui_h = h;
    int z = lg_view(g) ? lg_vs(g) : world_zoom;
    world_w = (w + z - 1) / z; world_h = (h + z - 1) / z;
    if (lg_view(g)) { world_w = 640 / lg_vs(g); world_h = 436 / lg_vs(g); }
    surf_free(&g->fb);
    surf_alloc(&g->fb, world_w, world_h);
    g->w.camx = (int16_t)(cx - world_w / 2); g->w.camy = (int16_t)(cy - world_h / 2);
}

/* ===================================================== fin de partie (0x5C7D1) et alerte de faillite (état 100) */
#define CUT_EVERY 2   /* l'original enchaîne les images sans attente (vitesse du PC de l'époque) ; ici ≈ 15 images/s */

static void cut_start(Game *g, int kind)
{
    static const char *F[2][3] = { { "BUSTED.DAT", "BUSPAL.DAT", "BUSTED.ANM" }, { "TAKOVER.DAT", "TAKPAL.DAT", "TAKOVER.ANM" } };
    cutscene_free(&g->cut);
    g->cut_kind = kind; g->cut_wait = 0; g->cut_t = g->frame_count;
    g->music_state = 0;
    if (cutscene_load(&g->cut, g->datadir, F[kind - 1][0], F[kind - 1][1], F[kind - 1][2]) == 0) {
        if (g->cut_img < 0) {
            ImageRGBA im = { 320, 200, calloc(320 * 200, 4) };
            g->cut_img = im.px ? ui_add_image(&g->ui, im) : -1;
        }
        if (g->cut_img >= 0) { cutscene_rgba(&g->cut, g->ui.images[g->cut_img].px); g->ui.img_rev[g->cut_img]++; }
    }
    music_play(g->music, kind == 1 ? 0x16 : 0x14);
}

/* ============================================================== films FLC (0x5C04F → 0x60C44 / 0x5FC16)
   kind 1 : DATA/WINGAME.DAT (tous les pays possédés, 0x7C36D), script 0x5BF14 ;
   kind 2 : DATA/RIDEANI.nnn (code 14 de la fiche d'une attraction, 0x3C1CD), nnn = n° du modèle (16 → 9) :
   script 0x5BF45 (n° 6), 0x5BF99 (8), 0x5BFDF (9), sinon 0x5BF37 ; morceau 0xBA0FF[2n] (1re entrée du script,
   0x5BF37 / 0x5BF45), et le film se rejoue jusqu'à un clic si 0xBA100[2n] ≠ 0. Ordres : 'M' (0x4D) morceau
   (0x80A20), 'S' (0x53) bruitage 0x80C80 (0 : tous coupés). Avant : musique et bruitages coupés (0x80990,
   0x80DC0) ; après aussi, puis la foule si le parc est ouvert (0x80568). Cadence : 0x6123D attend
   0xBA7E8 = 2 centièmes de l'horloge DOS (pas de 5,5 centièmes) entre deux images → ~18 images/s.
   kind 3 : DATA/INTRO.DAT, l'intro (F4 du menu, qui lançait INTRO.EXE). Son lecteur (0x1064C) est le même que celui
   de MAIN.EXE ; script en 0x40710 de INTRO.EXE (7 octets : image, ordre, argument, fin à −1), lu au lancement.
   Ordres (0x10310) : 'B' musique data/music<n>-<v> (0x13A60), 'E' bruitages data/snds<n>-<q> (0x13B80), 'A' délai
   entre images (0x40A4C, 21 au départ), 'M' morceau (0x14100), 'S' bruitage (0x14480, 0 : tous coupés), 'R' bruitage
   en boucle (0x142D0, −1), 'T' arrêt d'un bruitage (0x14620, 0 : tous). Les ordres de l'image n passent avant son
   affichage, ceux de l'image 0 à l'ouverture. Cadence : minuteur 120 Hz (0x10078, diviseur 0x26AF), l'image reste
   affichée délai + 1 tops (0x10C2B). Une touche ou un clic arrête (0x4C5CE / 0x4C560). */
static int movie_file(int kind, int idx, char *nm, size_t n)
{
    if (kind == 3) snprintf(nm, n, "INTRO.DAT");
    else if (kind == 1) snprintf(nm, n, "WINGAME.DAT"); else snprintf(nm, n, "RIDEANI.%03d", idx);
    return 0;
}
static int movie_exists(Game *g, int idx)                     /* fiche d'attraction : le bouton n'apparaît que s'il y a un film */
{
    static signed char known[64], intro;
    if (idx == -3) {                                          /* l'intro : INTRO.DAT et son script dans INTRO.EXE */
        if (!intro) {
            Movie *m = calloc(1, sizeof *m);
            intro = m && !movie_open(m, g->datadir, "INTRO.DAT") && intro_script(g) ? 1 : -1;
            if (m) { movie_close(m); free(m); }
        }
        return intro > 0;
    }
    if (idx == 0x10) idx = 9;
    if (idx < 0 || idx >= 64) return 0;
    if (!known[idx]) {
        char nm[32]; movie_file(2, idx, nm, sizeof nm);
        Movie *m = calloc(1, sizeof *m);
        known[idx] = m && !movie_open(m, g->datadir, nm) ? 1 : -1;
        if (m) { movie_close(m); free(m); }
    }
    return known[idx] > 0;
}
static int intro_script(Game *g)                              /* INTRO.EXE, 0x40710 */
{
    if (g->in_n) return g->in_n > 0;
    char p[1024]; snprintf(p, sizeof p, "%s/../INTRO.EXE", g->datadir ? g->datadir : ".");
    ExeObject o; g->in_n = -1;
    if (exe_load_object(&o, p, 0x40710)) return 0;
    int n = 0;
    for (uint32_t a = 0x40710; n < 256 && a + 7 <= o.base + o.size; a += 7) {
        int16_t fr = (int16_t)exe_u16(&o, a);
        if (fr == -1) break;
        g->in_fr[n] = fr; g->in_op[n] = exe_u8(&o, a + 2); g->in_arg[n] = (int32_t)exe_u32(&o, a + 3); n++;
    }
    exe_free(&o);
    if (n) g->in_n = n;
    return n > 0;
}
static void intro_orders(Game *g, int frame)                  /* 0x10310 */
{
    while (g->mv_si < g->in_n && g->in_fr[g->mv_si] == frame) {
        int op = g->in_op[g->mv_si], arg = g->in_arg[g->mv_si];
        Music *mu = g->music;
        switch (op) {
        case 'A': case 'a': g->in_wait = arg; break;
        case 'B': case 'b': case 'E': case 'e': if (mu) music_set_bank(mu, arg); break;   /* même n° pour les deux */
        case 'M': case 'm': case 'L': case 'l': if (mu) music_play(mu, (int16_t)arg); break;
        case 'S': case 's': if (mu) { if (arg) music_sfx(mu, (int16_t)arg, 0); else music_sfx_stop_all(mu); } break;
        case 'R': case 'r': if (mu) music_sfx_loop(mu, (int16_t)arg, 127); break;
        case 'T': case 't': if (mu) { if (arg) music_sfx_stop(mu, (int16_t)arg); else music_sfx_stop_all(mu); } break;
        }
        g->mv_si++;
    }
}
static int movie_start(Game *g, int kind, int idx, int ride)
{
    if (kind == 3 && !intro_script(g)) return 0;
    if (kind == 2 && idx == 0x10) idx = 9;
    char nm[32]; movie_file(kind, idx, nm, sizeof nm);
    if (!g->mv) g->mv = calloc(1, sizeof *g->mv);
    if (!g->mv || movie_open(g->mv, g->datadir, nm)) return 0;
    if (g->cut_img < 0) { ImageRGBA im = { 320, 200, calloc(320 * 200, 4) }; g->cut_img = im.px ? ui_add_image(&g->ui, im) : -1; }
    g->mv_kind = kind; g->mv_ride = ride; g->mv_si = 0; g->mv_acc = 0;
    const uint8_t *T8 = g->rules.tab;
    int song = kind == 2 ? T8[0xA0FF + 2 * idx] : 0;
    g->mv_loop = kind == 2 ? T8[0xA100 + 2 * idx] : 0;
    g->mv_scr = kind == 1 ? 0 : idx == 6 ? 2 : idx == 8 ? 3 : idx == 9 ? 4 : 1;
    g->mv_arg0 = (g->mv_scr == 1 || (g->mv_scr == 2 && !g->mv_loop)) ? song : g->rules.mv_arg[g->mv_scr][0];
    if (g->music) { music_stop(g->music); music_sfx_stop_all(g->music); }
    g->atmos_vol = -1; g->music_state = 0;
    if (kind == 3) { g->mv_loop = 0; g->in_wait = 21; intro_orders(g, 0); g->mv_acc = g->in_wait + 1; }
    return 1;
}
static void movie_end(Game *g)
{
    int kind = g->mv_kind, ride = g->mv_ride;
    g->mv_kind = 0;
    if (g->mv) movie_close(g->mv);
    if (g->music) {
        music_sfx_stop_all(g->music); music_stop(g->music); music_set_bank(g->music, 0);
        if (kind != 3 && g->w.park.open) music_sfx_loop_open(g->music, SFX_ATMOS, 0);
    }
    g->atmos_vol = -1;
    if (kind == 2 && ride > 0) lg_center(g, ride);           /* 0x3C223 : la vue se centre sur l'attraction */
    if (kind == 1) {
        g->carry = -1; memset(g->owned, 0, sizeof g->owned); g->nparks = 0;
        g->screen = SCREEN_MENU; toast(g, T("Victoire : vous avez eu un parc dans chaque pays du monde !"));
    }
}
static void movie_frame(Game *g)
{
    Ui *u = &g->ui;
    ui_rect(u, 0, 0, UI_W, UI_H, 0, 0xFF000000u);
    if (g->cut_img >= 0) ui_image_fit(u, g->cut_img, 0, 0, UI_W, UI_H);
    ui_block(u, 0, 0, UI_W, UI_H);
    if (u->pressed || u->rpressed) { u->pressed = u->rpressed = 0; movie_end(g); return; }   /* clic : fin (0xDE5A6 / 0xDE5AC) */
    Movie *m = g->mv;
    if (g->mv_kind == 3) {                                /* intro : tops de 1/120 s, 4 par image du remake (30 / s) */
        for (g->mv_acc += 4; g->mv_acc > g->in_wait; ) {
            g->mv_acc -= g->in_wait + 1;                  /* l'image affichée a fait son temps */
            if (!movie_next(m)) { movie_end(g); return; }
            intro_orders(g, m->frame);
            if (g->cut_img >= 0) { movie_rgba(m, u->images[g->cut_img].px); u->img_rev[g->cut_img]++; }
        }
        return;
    }
    for (g->mv_acc += 1000 / 30; g->mv_acc >= 55; g->mv_acc -= 55) {
        if (!movie_next(m)) {
            if (!g->mv_loop) { movie_end(g); return; }
            movie_rewind(m); g->mv_si = 0;               /* 0x5C418 : on rejoue tant qu'on ne clique pas */
            if (!movie_next(m)) { movie_end(g); return; }
        }
        int k = g->mv_scr;                                /* 0x5FC16 : les ordres de cette image */
        while (g->mv_si < 16 && g->rules.mv_frame[k][g->mv_si] == m->frame) {
            int op = g->rules.mv_op[k][g->mv_si], arg = g->mv_si == 0 ? g->mv_arg0 : g->rules.mv_arg[k][g->mv_si];
            if (g->music) {
                if (op == 'M' || op == 'm') { if (arg) music_play(g->music, arg); }
                else if (op == 'S' || op == 's') { if (arg) music_sfx(g->music, arg, 0); else music_sfx_stop_all(g->music); }
            }
            g->mv_si++;
        }
        if (g->cut_img >= 0) { movie_rgba(m, u->images[g->cut_img].px); u->img_rev[g->cut_img]++; }
    }
}

int game_test_movie(Game *g, int kind, int idx, int ride) { return movie_start(g, kind, idx, ride); }

static void cut_end(Game *g)
{
    int kind = g->cut_kind;
    cutscene_free(&g->cut); g->cut_kind = 0;
    music_stop(g->music);
    if (kind == 1) {                                       /* 0xD6652 = 0x50 : menu principal */
        g->paused = 0; g->menu_open = 0; win_close_all(g);
        g->carry = -1; memset(g->owned, 0, sizeof g->owned); g->nparks = 0;
        g->screen = SCREEN_MENU; build_demo(g);
    }
}

/* 0x5C7D1 : une image par passage ; une touche ou un clic arrête tout ; sinon, après la dernière image, on
   attend la fin de la musique (0x82174) */
static void cut_frame(Game *g)
{
    Ui *u = &g->ui;
    ui_rect(u, 0, 0, UI_W, UI_H, 0, 0xFF000000u);
    if (g->cut_img >= 0 && g->cut.anm) ui_image_fit(u, g->cut_img, 0, 0, UI_W, UI_H);
    ui_block(u, 0, 0, UI_W, UI_H);
    if (u->pressed) { u->pressed = 0; cut_end(g); return; }
    if (!g->cut.anm) { if (g->frame_count - g->cut_t > 90) cut_end(g); return; }
    if (!g->cut_wait) {
        if ((g->frame_count - g->cut_t) % CUT_EVERY == 0) {
            if (cutscene_next(&g->cut) && g->cut.cur <= g->cut.nframes) {
                cutscene_rgba(&g->cut, u->images[g->cut_img].px); u->img_rev[g->cut_img]++;
            } else { g->cut_wait = 1; g->cut_t = g->frame_count; }
        }
    } else if (music_laps(g->music) > 0 || music_mode(g->music) == MUSIC_OFF || g->frame_count - g->cut_t > 30 * 30) cut_end(g);   /* 0x82174 ; 30 s au plus */
}

/* état 100 (0x11E4E) : après la fin d'année, si le drapeau B+0x636 vaut 1 ; texte 6/0x5E si le cours dépasse 100
   (le parc est dans le rouge), sinon 6/0x5F */
static int bk_pending(Game *g)
{
    const Park *p = &g->w.park;
    return p->bankrupt_years == 1 && g->bk_shown != (int)(g->w.clock / YEAR) && !(p->aw_year > 0 && g->aw_seen != p->aw_year);
}

static void ui_bankrupt_warning(Game *g)
{
    Ui *u = &g->ui;
    ui_block(u, 0, 0, UI_W, UI_H);
    ui_rect(u, 0, 0, UI_W, UI_H, 0, 0x50000000u);
    int wd = 600, h = 230, x = (UI_W - wd) / 2, y = (UI_H - h) / 2, close = 0;
    ui_window(g, 11, &x, &y, wd, h, T("Faillite"), &close);
    ui_rect(u, x + 28, y + 62, 6, 76, 3, 0xFFD23C3Cu);
    text_wrap(u, x + 48, y + 64, wd - 80, 18, FONT_BOLD, 0xFF202020u, lang_nice(g, 6, g->w.park.share_price > 100 ? 0x5E : 0x5F));
    if (ui_button(u, x + wd - 160, y + h - 60, 130, 36, T("Compris"), 16, 1) || close) g->bk_shown = (int)(g->w.clock / YEAR);
}

void game_adv_text(Game *g, char *out, size_t n) { adv_format(g, out, n); }
void win_toggle_pub(Game *g, int w) { win_toggle(g, w); }

/* écrans hors du parc (menu, formulaire, carte du monde) : les clics sonnent aussi (0x576FE / 0x560D2 : BUTTON3) */
static void menu_clicks(Game *g)
{
    if (g->music && g->ui.clicks) music_sfx(g->music, g->click_snd > 0 ? g->click_snd : SFX_BUTTON, 0);
    g->ui.clicks = 0; g->click_snd = SFX_BUTTON;
}

void game_frame(Game *g)
{
    Ui *u = &g->ui;
    Sim *s = &g->sim;
    g->frame_count++;
    g->ptr_force = 0; g->ptr_pal = NULL;
    g->land_press = 0;
    if (g->land_ask || g->quit_ask || g->bus_ask || (g->mbox[0] && g->legacy)) { g->land_press = g->ui.pressed; g->ui.pressed = g->ui.rpressed = 0; }   /* la boîte du terrain prend les clics */
    if (g->tool != TOOL_NONE && g->lg_tool == 8) g->lg_tool = 0;   /* un outil de construction remplace l'outil 8 */
    if (g->toast_timer > 0) g->toast_timer--;
    ui_begin(u);
    if (lg_view(g)) { world_set_size(g, 640 / lg_vs(g), 436 / lg_vs(g)); lf_geom(g); } else world_set_size(g, (ui_w + world_zoom - 1) / world_zoom, (ui_h + world_zoom - 1) / world_zoom);
    if (!(u->down & 1)) g->drag_win = 0;                  /* fenêtre fermée pendant qu'on la tirait */
    int opt_pressed = u->pressed;                         /* Options ouvertes : seul leur contenu reçoit le clic */
    if (g->opt_open) { u->pressed = 0; u->rpressed = 0; u->wheel = 0; }
    if (g->boot_t) {                                      /* remake : invite DOS et lecteur de disquette avant le formulaire */
        static char B1[96], B2[96]; static int bload = 0;
        if (!bload) {   /* bannière du DOS-extender lue dans le DOS4GW.EXE du joueur (rien n'est recopié dans le projet) :
                           nom, ligne de copyright et version, trois chaînes à la suite séparées par des zéros */
            bload = 1;
            char p[1100]; snprintf(p, sizeof p, "%s/../DOS4GW.EXE", g->datadir ? g->datadir : ".");
            FILE *fe = fopen(p, "rb");
            if (fe) {
                static unsigned char d[400000]; size_t n = fread(d, 1, sizeof d, fe); fclose(fe);
                for (size_t i = 0; i + 8 < n; i++) if (!memcmp(d + i, "DOS/4GW ", 8)) {
                    const char *s1 = (const char *)d + i; size_t j = i + strlen(s1) + 1;
                    const char *s2 = j < n ? (const char *)d + j : ""; j += strlen(s2) + 1;
                    while (j < n && !d[j]) j++;
                    j += strlen((const char *)d + j) + 1; while (j < n && !d[j]) j++;   /* date de compilation, puis version */
                    const char *s3 = j < n ? (const char *)d + j : "";
                    if (strlen(s1) < 60 && strlen(s2) < 90 && strlen(s3) < 10) {
                        snprintf(B1, sizeof B1, s3[0] ? "%s  Version %s" : "%s", s1, s3); snprintf(B2, sizeof B2, "%s", s2);
                    }
                    break;
                }
            }
        }
        int f = g->boot_t++;
        ui_rect(u, 0, 0, UI_W, UI_H, 0, 0xFF000000u);
        static const char *L[] = { "C:\\>CD THEME", "C:\\THEME>THEME" };
        int lh = 26, x0 = 40, y0 = 40, shown = f < 25 ? 0 : f < 55 ? 1 : 2;
        for (int k = 0; k < 2; k++) {
            const char *s = L[k]; int n = (int)strlen(s), vis = k < shown ? n : k == shown ? (k == 0 ? (f - 5) / 2 : (f - 30) / 2) : -1;
            if (vis > n) vis = n;
            if (vis < 0) continue;
            char b[40]; snprintf(b, sizeof b, "%.*s%s", vis, s, (f / 8) % 2 == 0 && k == shown ? "_" : "");
            ui_text(u, x0, y0 + k * lh, 20, FONT_REGULAR, 0xFFBBBBBBu, ALIGN_LEFT, "%s", b);
        }
        if (shown == 2 && f >= 66 && B1[0]) {             /* le DOS-extender se présente, puis le jeu charge */
            ui_text(u, x0, y0 + 2 * lh, 20, FONT_REGULAR, 0xFFBBBBBBu, ALIGN_LEFT, "%s", B1);
            ui_text(u, x0, y0 + 3 * lh, 20, FONT_REGULAR, 0xFFBBBBBBu, ALIGN_LEFT, "%s", B2);
            if ((f / 8) % 2 == 0) ui_text(u, x0, y0 + 4 * lh, 20, FONT_REGULAR, 0xFFBBBBBBu, ALIGN_LEFT, "_");
        } else if (shown == 2 && (f / 8) % 2 == 0) ui_text(u, x0, y0 + 2 * lh, 20, FONT_REGULAR, 0xFFBBBBBBu, ALIGN_LEFT, "_");
        ui_block(u, 0, 0, UI_W, UI_H);
        if (u->pressed || f > 140) { u->pressed = 0; g->boot_t = 0; music_floppy(g->music, 0); }
        music_update(g->music, 1000 / 30);
        return;
    }
    if (g->cut_kind) { cut_frame(g); music_update(g->music, 1000 / 30); return; }
    if (g->mv_kind) { movie_frame(g); music_update(g->music, 1000 / 30); return; }

    if (g->demo_on) {                                     /* 0x5B5D0 */
        if (u->pressed || u->rpressed || u->mx != g->demo_mx || u->my != g->demo_my || g->demo_on > 1 || g->screen != SCREEN_GAME || ++g->demo_t > 5999) {
            g->demo_on = 0; g->demo_t = 0; build_demo(g); g->screen = SCREEN_MENU; FR_state = 1; g->fr_idle = 0;   /* 0x5B82A */
            u->pressed = u->rpressed = 0;
        } else if (g->demo_t >= 498 && (g->demo_t - 498) % 500 == 0 && (g->demo_t - 498) / 500 < 11) {
            const int8_t *c = DEMO_CAM[(g->demo_t - 498) / 500]; demo_cam(g, c[0], c[1]);
        }
        g->demo_mx = u->mx; g->demo_my = u->my;
    }
    int sp = 6;                                           /* défilement continu (choix du remake, aussi en Legacy) */
    if (g->held[K_LEFT])  g->w.camx -= sp;
    if (g->held[K_RIGHT]) g->w.camx += sp;
    if (g->held[K_UP])    g->w.camy -= sp;
    if (g->held[K_DOWN])  g->w.camy += sp;
    {   /* 0x149A4 zones 0..3 (bords de l'écran) → 0x47598 : après 15 tops d'horloge (≈ 0,8 s), 0x183EC fait défiler
           (haut et bas avec le coin gauche / droit) ; ici en continu comme les flèches. Legacy seulement. */
        int ex = 0, ey = 0;
        if (g->legacy && g->screen == SCREEN_GAME && !g->lg_scr && !g->menu_open && !g->opt_open && !g->mouse_out) {
            lf_geom(g);
            int mx = (int)((u->mx - LFX) / LFS), my = (int)((u->my - LFY) / LFS);
            if (my <= 1) ey = -1; else if (my >= 478) ey = 1;
            if (mx <= 1) ex = -1; else if (mx >= 638) ex = 1;
        }
        if (!ex && !ey) g->edge_t = -1;
        else {
            if (g->edge_t < 0) g->edge_t = (int)g->frame_count;
            if ((int)g->frame_count - g->edge_t >= 24) { g->w.camx += ex * sp; g->w.camy += ey * sp; }
        }
    }

    if (g->legacy && g->screen != SCREEN_GAME && g->screen != SCREEN_MENU && !g->slots_mode && lgf_load(g)) {   /* Legacy : formulaire et carte d'origine (le menu d'accueil est toujours le moderne) */
        if (!g->lgf_quiet) {                              /* formulaire Legacy : plus rien du parc de fond, comme en OpenTP */
            g->lgf_quiet = 1; g->sim.sfx_n = 0;
            if (g->music) { music_sfx_stop_all(g->music); music_stop(g->music); }
            g->music_state = 0; g->atmos_vol = 0;
        }
        if (g->opt_open) u->pressed = u->rpressed = 0;
        lg_front(g);
        if (g->opt_open) { u->pressed = opt_pressed; ui_options_window(g); }
        menu_clicks(g);
    } else if (g->screen == SCREEN_SETUP || g->screen == SCREEN_WORLD) {
        g->lgf_quiet = 0;
        if (ui_theme == THEME_PIXEL) {                   /* thème Pixel : le parc de démonstration reste en fond, voilé */
            double t = (double)g->frame_count / 30.0;
            g->w.camx = (int16_t)(32 * 24 + 40 * 8 - WORLD_W / 2 - 110 + 300 * sin(t / 23.0));
            g->w.camy = (int16_t)(40 * 16 - WORLD_H / 2 + 140 * sin(t / 31.0 + 1.0));
            game_tick(g);
            ui_rect(u, 0, 0, UI_W, UI_H, 0, 0xB8060A14u);
        } else {
            ui_rect(u, 0, 0, UI_W, UI_H, 0, ui_tc(TC_DESK));      /* fond du bureau, motif Platinum discret */
            for (int yy = 0; yy < UI_H; yy += 4) ui_rect(u, 0, yy, UI_W, 1, 0, 0x14000000u);
        }
        if (g->screen == SCREEN_SETUP) ui_setup_screen(g); else ui_world_screen(g);
        menu_clicks(g);
    } else if (g->screen == SCREEN_MENU) {
        g->lgf_quiet = 0;
        if (!u->focus && u->typed[0]) {                     /* œuf de Pâques : « demo » tapé au clavier */
            size_t n = strlen(g->egg), m = strlen(u->typed);
            for (size_t k = 0; k < m; k++) {
                if (n + 1 >= sizeof g->egg) { memmove(g->egg, g->egg + 1, n); n--; }
                char c = u->typed[k]; g->egg[n++] = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c); g->egg[n] = 0;
            }
            if (n >= 4 && !strcmp(g->egg + n - 4, "demo")) { g->egg[0] = 0; if (play_demo_park(g)) return; }
        }
        double t = (double)g->frame_count / 30.0;               /* promenade lente au-dessus du parc */
        g->w.camx = (int16_t)(32 * 24 + 40 * 8 - WORLD_W / 2 - 110 + 300 * sin(t / 23.0));
        g->w.camy = (int16_t)(40 * 16 - WORLD_H / 2 + 140 * sin(t / 31.0 + 1.0));
        game_tick(g);
        ui_main_menu(g);
        if (g->opt_open) { u->pressed = opt_pressed; ui_options_window(g); }
        if (g->slots_mode) ui_slots_window(g);
        menu_clicks(g);
    } else {
        tut_update(g);
        if (g->legacy) {                                 /* Legacy : panneau d'icônes d'origine, palette seulement si une icône d'achat est choisie */
            if (g->lg_scr && g->ui.rpressed && !RN_on && g->lg_scr != 0x14E) {   /* clic droit : on ferme l'écran ouvert depuis la barre */
                g->ui.rpressed = 0; lf_leave(g);
                if (g->lg_scr & 0x100) lg_shut(g, 0); else lg_close(g);
            }
            if (g->lg_scr) lg_bar_switch(g);                     /* clic sur une autre icône du panneau : on passe à son écran */
            if (g->lg_scr & 0x100) ui_legacy_screen(g); else if (g->lg_scr) lg_buy_fb(g);              /* écran d'achat plein écran (0x36…0x3E) */
            else lg_main_view(g);
        } else {
            if (g->tut < 1) ui_advisor_corner(g);
            ui_top_bar(g);
            ui_build_panel(g);
        }
        ui_tutorial(g);
        /* fiche d'un objet : fenêtre 5, ramenée devant à chaque nouvelle sélection */
        if (g->selected > 0 && g->selected != g->prev_selected) win_set(g, 5, 1);
        if (g->selected <= 0 && g->open[5]) win_set(g, 5, 0);
        g->prev_selected = g->selected;
        /* la fenêtre la plus en avant sous la souris reçoit les clics ; un clic l'amène devant */
        g->owner_win = 0;
        for (int k = g->nz - 1; k >= 0; k--) {
            int id = g->zord[k];
            if (g->ui.mx >= g->winx[id] && g->ui.my >= g->winy[id] && g->ui.mx < g->winx[id] + g->winw[id] + 2 && g->ui.my < g->winy[id] + g->winh[id] + 2) { g->owner_win = id; break; }
        }
        if (g->owner_win && g->ui.pressed && g->zord[g->nz - 1] != g->owner_win) win_front(g, g->owner_win);
        g->top_win = g->menu_open ? 6 : (g->w.nnews > 0 && !g->no_news_popup) ? 7 : g->adv_open ? 8 : g->nz ? g->zord[g->nz - 1] : 0;
        int order[20], no = g->nz; memcpy(order, g->zord, sizeof order);
        for (int k = 0; k < no; k++) {
            int id = order[k];
            if (!g->open[id]) continue;
            if (id == 5) { if (g->selected > 0) ui_info_window(g); }
            else {
                int kind = id_kind(id);
                g->window = kind;
                switch (kind) {
                case WIN_PARK: ui_park_window(g); break;
                case WIN_FIN: ui_fin_window(g); break;
                case WIN_RESEARCH: g->w.res_flash = 0; ui_research_window(g); break;   /* 0x15FBD : vue → l'icône s'éteint */
                case WIN_THOUGHTS: ui_thoughts_window(g); break;
                case WIN_STOCK: ui_stock_window(g); break;
                case WIN_GRAPH: ui_graph_window(g); break;
                case WIN_ORDERS: ui_orders_window(g); break;
                case WIN_LISTS: ui_lists_window(g); break;
                case WIN_MAP: ui_map_window(g); break;
                }
                if (g->window == WIN_NONE) win_set(g, id, 0);           /* la fenêtre s'est fermée */
            }
            g->ui.suppress = 0; g->ui.noinput = 0;
        }
        g->window = WIN_NONE;
        g->ui.suppress = 0;
        if (g->adv_open) ui_advisor_window(g);
        g->ui.suppress = 0;
        ui_news_window(g);
        g->ui.suppress = 0;
        g->w.watch = (int16_t)(g->selected > 0 && g->w.o[g->selected].cls == CL_PEEP ? g->selected : 0);
        enh_views(g);
        if (g->menu_open) ui_pause_menu(g);
        g->ui.suppress = 0;
        if (g->slots_mode) ui_slots_window(g);
        g->ui.suppress = 0;
        if (g->opt_open) { g->ui.noinput = 0; u->pressed = opt_pressed; ui_options_window(g); g->ui.suppress = 0; u->pressed = 0; }
        if (g->dem_obj && !g->legacy) { ui_demolish_window(g); g->ui.suppress = 0; }
        if (g->w.neg_req && !g->w.neg.kind && !g->menu_open) {
            negot_start(s, g->w.neg_req);
            /* 0x44EA5 : tous les bruitages coupés (0x80DC0), morceau 0x12 (0x80A20) */
            if (g->music && g->w.neg.kind) { music_sfx_stop_all(g->music); g->atmos_vol = -1; music_play(g->music, 0x12); g->music_state = 0; }
        }
        if (g->w.neg.kind && !g->menu_open) {
            if (g->legacy && ng_load(g)) {                       /* Legacy : l'écran d'origine plein cadre (0x44EA5) */
                lf_begin(g);
                g->ptr_pal = &NEGPAL;
                if (lf_negot(g)) { negot_close(s); NG_on = 0; if (g->music) music_tempo(g->music, 100); }
                lf_present(g, &NEGPAL);
                ui_block(&g->ui, 0, 0, UI_W, UI_H);
            } else ui_negot_window(g);
            g->ui.suppress = 0;
        }
        else if (g->quit_ask) { quit_box(g); g->ui.suppress = 0; }
        else if (g->wm_on && !g->menu_open) { if (g->legacy) lg_worldmap(g); else ui_worldmap_window(g); g->ui.suppress = 0; }   /* M : 0x560D2 */
        else if (g->bus_ask) { bus_box(g); g->ui.suppress = 0; }
        else if (g->mbox[0] && g->legacy) { mbox_box(g); g->ui.suppress = 0; }
        else if (g->land_ask && !g->menu_open) { if (g->legacy) lg_land(g); else ui_land_window(g); g->ui.suppress = 0; }   /* 0x7401C : rachat du terrain */
        else if (g->auc_on && !g->menu_open) { if (g->legacy && au_load(g)) lg_auction(g); else ui_auction_window(g); g->ui.suppress = 0; }   /* 0x7B73E */
        else if (g->w.park.aw_year > 0 && g->aw_seen != g->w.park.aw_year && !g->menu_open) {
            ye_snapshot(g);
            if (g->legacy && aw_load(g) && AW_shown != g->w.park.aw_year) lg_awards(g);   /* 0x7401C */
            else if (g->legacy) lg_details(g);                                           /* 0x7C36D */
            else ui_awards_window(g);
            g->ui.suppress = 0;
        }
        else if (bk_pending(g) && !g->menu_open) { ui_bankrupt_warning(g); g->ui.suppress = 0; }

        int over_world = !u->hot_blocked && !g->menu_open;
        if (over_world && u->wheel && !g->legacy) {      /* zoom à la molette (thème OpenTP seulement), le point sous la souris reste fixe */
            int nz = world_zoom + (u->wheel > 0 ? 1 : -1), zmin = 1;
            if ((ui_w + 0) > MAP_W * 24 + MAP_H * 8 || ui_h > MAP_H * 16) zmin = 2;   /* à ×1 la vue dépasserait la carte */
            if (nz < zmin) nz = zmin;
            if (nz > 4) nz = 4;
            if (nz != world_zoom) {
                int wx = g->w.camx + u->mx / world_zoom, wy = g->w.camy + u->my / world_zoom;
                world_zoom = nz;
                world_set_size(g, (ui_w + nz - 1) / nz, (ui_h + nz - 1) / nz);
                g->w.camx = (int16_t)(wx - u->mx / nz); g->w.camy = (int16_t)(wy - u->my / nz);
            }
            u->wheel = 0;
        }
        if (over_world) { int wx, wy; mouse_world(g, &wx, &wy); screen_to_tile(g, wx, wy, &g->hover_tx, &g->hover_ty); }
        else g->hover_tx = g->hover_ty = -1;
        if (over_world && u->pressed && in_map(g->hover_tx, g->hover_ty) && !g->lg_scr) {   /* 0x145FB : double-clic (0xDE5A0) */
            if ((long)g->frame_count - g->dbl_frame <= 12 && g->dbl_tx == g->hover_tx && g->dbl_ty == g->hover_ty) { g->dbl_frame = -1000; dbl_click(g, g->hover_tx, g->hover_ty); }
            else { g->dbl_frame = (long)g->frame_count; g->dbl_tx = g->hover_tx; g->dbl_ty = g->hover_ty; }
        }
        int on_piece = over_world && g->tool == TOOL_TRACK && g->rules.ride[g->track_model].mode == 6 && track_at(s, g->hover_tx, g->hover_ty);
        int st_md = g->tool == TOOL_ITEM && g->tool_def >= 0 && g->defs[g->tool_def].kind == ITEM_RIDE ? g->rules.ride[g->defs[g->tool_def].model].mode : 0;
        if (u->rpressed && over_world && (st_md == 4 || st_md == 6 || st_md == 28)) {   /* 0x15FBD : orientation de la station (+0x680) + 1 & 3, toutes les stations */
            g->w.track_orient = (int16_t)((g->w.track_orient + 1) & 3); u->rpressed = 0;
        }
        if (u->rpressed && on_piece) {                   /* 0x29835 mode 2 : descendre, à 0 on retire la pièce */
            int r = g->rules.ride[g->w.o[g->track_ride].model].track == 3 ? -1 : track_height(s, g->hover_tx, g->hover_ty, -1);
            if (r == -1) remove_track(s, g->hover_tx, g->hover_ty);
            else if (r == -2) toast(g, T("La voie ne peut pas descendre ici (pièce le long de la station)"));
            u->rpressed = 0;
        }
        if (u->rpressed && over_world && g->tool == TOOL_ITEM && g->defs[g->tool_def].kind == ITEM_ONEWAY
            && place_oneway(s, g->hover_tx, g->hover_ty, 1)) u->rpressed = 0;   /* clic droit sur une flèche : on la retire */
        pince_check(g);
        if (u->rpressed && (g->pince > 0 || (g->lg_tool && g->lg_tool != 8))) { pince_release(g, 1); g->lg_tool = 0; u->rpressed = 0; }   /* clic droit : on lâche l'outil (ajout) */
        if (u->rpressed && g->w.route_edit && cur_sel(g) > 0) { staff_route_edit(s, cur_sel(g)); u->rpressed = 0; }   /* clic droit : fin du tracé */
        if (u->rpressed && g->lg_tool == 8 && g->tool == TOOL_NONE && !g->pince) {   /* « ? » : le clic droit quitte l'outil, sans démolir */
            g->lg_tool = 0; if (g->legacy_sel == 11) g->legacy_sel = -1; u->rpressed = 0;
        }
        if (u->rpressed && over_world && (g->legacy || g->rclick_destroy) && g->tool != TOOL_DOOR && in_map(g->hover_tx, g->hover_ty)) {
            /* 0x1788D, zone 0x1D (la vue) → ordre 0x24 (0x2DAF7) sur la case visée : sens unique (drapeau 0x20) retiré,
               sinon démolition 0x205D7 (allée, file, décor, attraction, boutique…), quel que soit l'outil. Non repris : le jeu
               démolit aussi après avoir tourné une station (outil 5). */
            if (g->w.map[g->hover_ty][g->hover_tx].flags & TF_ONEWAY) place_oneway(s, g->hover_tx, g->hover_ty, 1);
            else if (!bulldoze_ask(g, g->hover_tx, g->hover_ty)) bulldoze(s, g->hover_tx, g->hover_ty);
            u->rpressed = 0;
        }
        if (u->rpressed) {
            if (g->tool != TOOL_NONE) {
                if (g->tool == TOOL_DOOR) toast(g, T("Entrée/sortie à poser plus tard depuis la fiche de l'attraction"));
                g->tool = TOOL_NONE; g->w.placing = 0; g->w.place_step = 0;
                if (g->cat == CAT_BULLDOZE) g->cat = CAT_RIDES;
            } else { g->drag = 1; g->dragx = u->mx; g->dragy = u->my; }
        }
        if (g->drag) {
            if (!u->rpressed && !(u->down & 2)) g->drag = 0;
            else { int z = game_world_scale(g); g->w.camx -= (u->mx - g->dragx) / z; g->w.camy -= (u->my - g->dragy) / z; g->dragx = u->mx; g->dragy = u->my; }
        }
        if (over_world && u->pressed && on_piece) {      /* 0x29835 mode 1 : monter la pièce (pas le monorail) */
            if (g->rules.ride[g->w.o[g->track_ride].model].track != 3) {
                int r = track_height(s, g->hover_tx, g->hover_ty, +1);
                if (r == -1) toast(g, T("Hauteur maximale atteinte"));
                else if (r == -2) toast(g, T("La voie ne peut pas monter ici (pièce le long de la station)"));
            }
            u->pressed = 0;
        }
        if (over_world && u->pressed) {
            g->painting = 1; g->lastx = g->lasty = -1;
            const Tile *ht = in_map(g->hover_tx, g->hover_ty) ? &g->w.map[g->hover_ty][g->hover_tx] : NULL;
            if (g->tool == TOOL_NONE && g->pince > 0) {                  /* pince : poser l'employé (ordre 0x22) */
                if (!pince_drop(g, g->hover_tx, g->hover_ty)) { if (!g->legacy) toast(g, T("On ne peut pas le poser ici")); }
                else if (!g->legacy) toast(g, T("Employé posé"));
                g->painting = 0;
            } else if (g->tool == TOOL_NONE && g->lg_tool == 0x15) {                 /* outil 0x15 : clic sur une attraction */
                int rk = pick(g, g->hover_tx, g->hover_ty);
                if (staff_send(s, g->send_staff, rk)) { if (!g->legacy) { toast(g, T("Le mécanicien y va")); g->lg_tool = 0; } }
                else if (!g->legacy) toast(g, T("Cliquez une attraction"));
            } else if (g->tool == TOOL_NONE && ht && ht->bld && g->w.o[ht->bld].cls == CL_GATE) {
                g->w.park.open = !g->w.park.open;
                toast(g, g->w.park.open ? T("Le parc est ouvert") : T("Le parc est fermé"));
            } else if (g->tool == TOOL_NONE && g->w.route_edit && cur_sel(g) > 0 && g->w.o[cur_sel(g)].state == S_CLN_EDIT) {
                /* ordre 0x2C → 0x64CF5 : en tracé, chaque clic ajoute un point à la tournée */
                if (!staff_route_add(s, cur_sel(g), g->hover_tx, g->hover_ty)) { if (!g->legacy) toast(g, T("Un point de tournée se pose sur une allée ou une file")); }
                else if (!g->w.route_edit && !g->legacy) toast(g, T("Tournée complète : 8 points"));
            } else if (g->tool == TOOL_NONE) {
                g->selected = pick(g, g->hover_tx, g->hover_ty);
                if (g->legacy && g->lg_tool != 8 && g->selected > 0) {   /* 0x20FF5 : visiteurs, employés, intrus (2, 8, 0x18) : outil 8 seulement */
                    int c = g->w.o[g->selected].cls;
                    if (c == CL_PEEP || c == CL_STAFF || c == CL_INTRUDER) g->selected = 0;
                }
                if (g->selected && !g->legacy) staff_select(s, g->selected);   /* Legacy : 0x20FF5 ne fait que choisir (0x64387 = bouton 16) */
                if (g->legacy) {                              /* 0x1E43A : clic = choisir (jauges du panneau), double clic = écran de l'objet */
                    int o = g->selected; g->selected = 0;
                    if (o > 0 && o == g->lg_click_o && (int)(g->frame_count - g->lg_click_t) < 12) { g->lg_back = 0; lg_open_obj(g, o); }
                    if (o > 0) g->lg_selobj = o;
                    g->lg_click_o = o; g->lg_click_t = (int)g->frame_count;
                }
            } else if (g->tool == TOOL_DOOR) {
                int rr = g->w.placing, dx0, dy0, dd;
                if ((g->tut == 7 || g->tut == 8) && (!door_candidate(s, rr, g->hover_tx, g->hover_ty, &dx0, &dy0, &dd) || dx0 != g->tut_tx[0] || dy0 != g->tut_ty[0]))
                    toast(g, g->tut == 7 ? T("Posez l'entrée sur la case qui clignote") : T("Posez la sortie sur la case qui clignote"));
                else if (!place_door(s, g->w.placing, g->hover_tx, g->hover_ty)) toast(g, T("Pas de place ici pour une entrée ou une sortie"));
                else if (!g->w.placing && track_mode(g, rr)) {
                    g->tool = TOOL_TRACK; g->track_ride = rr;
                    toast(g, g->rules.ride[g->w.o[rr].model].mode == 6 ? T("Posez la voie depuis la station jusqu'à revenir à elle, puis reliez l'entrée par une file")
                           : g->rules.ride[g->w.o[rr].model].mode == 4 ? T("Creusez la rivière depuis la station (glisser), puis reliez l'entrée par une file")
                                                                        : T("Tracez la piste depuis la station (glisser), puis reliez l'entrée par une file"));
                }
                else if (!g->w.placing) { g->tool = TOOL_NONE; toast(g, T("Reliez l'entrée à une allée par une file d'attente")); }
                else toast(g, T("Posez maintenant la sortie"));
            } else if (g->tool == TOOL_SIGN) {
                /* 0x20FF5 (outil 0x0E) : un clic sur une attraction, une boutique ou le portail en fait la cible (B+0x2C8) ;
                   0x2B62F : sinon premier clic = pose, clics suivants = la flèche tourne d'un quart */
                int pk = pick(g, g->hover_tx, g->hover_ty), pc = pk > 0 ? g->w.o[pk].cls : 0;
                if (pc == CL_RIDE || pc == CL_SHOP || pc == CL_GATE) { g->sign_target = pk; if (!g->legacy) toast(g, T("Cible choisie : cliquez une allée")); }
                else if (!place_sign(s, g->hover_tx, g->hover_ty, g->sign_target)) toast(g, T("Un panneau se pose sur une allée"));
            } else if (g->tool == TOOL_ITEM) {
                int k = g->defs[g->tool_def].kind;
                if (k != ITEM_PATH && k != ITEM_QUEUE) game_place(g, g->tool_def, g->hover_tx, g->hover_ty);
            }
        }
        if (!(u->down & 1)) g->painting = 0;
        if (g->painting && over_world && (g->hover_tx != g->lastx || g->hover_ty != g->lasty)) {
            g->lastx = g->hover_tx; g->lasty = g->hover_ty;
            if (g->tool == TOOL_BULLDOZE) { if (!bulldoze_ask(g, g->hover_tx, g->hover_ty)) bulldoze(s, g->hover_tx, g->hover_ty); }
            else if (g->tool == TOOL_TRACK) {
                int md = g->rules.ride[g->track_model].mode;
                if (md == 4) place_water(s, g->hover_tx, g->hover_ty);
                else if (md == 28) place_kart(s, g->hover_tx, g->hover_ty);
                else if (md == 6) place_track_model(s, g->track_model, g->hover_tx, g->hover_ty);   /* commande 0x12 : 0x29835(case, 1, modèle) */
            }
            else if (g->tool == TOOL_ITEM && (g->defs[g->tool_def].kind == ITEM_PATH || g->defs[g->tool_def].kind == ITEM_QUEUE || g->defs[g->tool_def].kind == ITEM_FENCE))
                game_place(g, g->tool_def, g->hover_tx, g->hover_ty);
        }
        if (!g->paused && !g->menu_open && !g->opt_open && !g->dem_obj && !g->lg_scr && !g->w.neg.kind && !(g->w.park.aw_year > 0 && g->aw_seen != g->w.park.aw_year) && !bk_pending(g) && g->w.park.bankrupt_years != 2 && !g->land_ask && !g->quit_ask && !g->bus_ask && !g->wm_on && !(g->mbox[0] && g->legacy))
        {   /* 0x11CB5 : vitesse 0xD6634 ; négative : un tic toutes les −n images (compteur 0xD7766), sinon n + 1 tics */
            int n;
            g->sim.autobus_off = g->bus_manual;                 /* réglage (Maj+B ou Recherche → Améliorations) */
            g->sim.train_go = game_enh(g, E_TRAINGO);
        if (g->ospd < 0) { if (++g->spd_acc + g->ospd == 0) { g->spd_acc = 0; n = 1; } else n = 0; }
            else n = g->ospd + 1;
            for (int i = 0; i < n; i++) { if (land_due(g)) { g->land_ask = 1; break; } game_tick(g); }
        }
        enh_frame(g);
        if (!g->legacy) {   /* remake : alerte quand une attraction atteint sa fiabilité (secousses, fumée, risque d'accident) */
            static int32_t warned[MAX_OBJ];                    /* date de construction de l'attraction signalée (0 : non) */
            for (int i = 1; i < MAX_OBJ; i++) {
                const Obj *o = &g->w.o[i];
                if (o->cls != CL_RIDE) { warned[i] = 0; continue; }
                int bad = o->wear >= g->w.r_rel[o->model];
                if (bad && warned[i] != o->built + 1) {
                    char nm[64], t[140]; nice_name(nm, sizeof nm, mdl_name(g, 0, o->model));
                    snprintf(t, sizeof t, T("Attention : %s devient dangereuse, envoyez un mécanicien"), nm);
                    toast(g, t); warned[i] = o->built + 1;
                } else if (!bad && warned[i] == o->built + 1) warned[i] = 0;
            }
        }
        if (g->w.riv.buy_note) {                               /* message 641 */
            char nm[64], wn[70], f[200], t2[110]; int o = 0; g->w.riv.buy_note = 0;
            rival_name(g, g->w.riv.buyer, nm, sizeof nm); snprintf(wn, sizeof wn, "\x01%s\x01", nm);
            snprintf(f, sizeof f, lang(g, 641), wn, g->w.riv.buyer_pct); sentence_case(f);
            for (char *c = f; *c && o < (int)sizeof t2 - 1; c++) if (*c != 1) t2[o++] = *c;
            t2[o] = 0;
            message(s, "%s", t2); toast(g, t2);
        }
        if (g->w.riv.won == 1) { g->w.riv.won = 2; message(s, T("OPA réussie : vous possédez toutes les actions d'un concurrent !")); cut_start(g, 2); return; }   /* 0x5C7D1(2) */
        if (g->w.park.bankrupt_years == 2) { cut_start(g, 1); return; }                                  /* 0x5C7D1(1) */
    }

    int maxx = MAP_W * 24 + MAP_H * 8 - WORLD_W, maxy = MAP_H * 16 - WORLD_H + BOTTOM_H / 2;
    if (g->w.camx < -40) g->w.camx = -40;
    if (g->w.camy < -TOP_H) g->w.camy = -TOP_H;
    if (g->w.camx > maxx) g->w.camx = (int16_t)maxx;
    if (g->w.camy > maxy) g->w.camy = (int16_t)maxy;
    if (maxx < -40) g->w.camx = (int16_t)((maxx - 40) / 2);      /* fenêtre plus large que le parc : on le centre */
    if (maxy < -TOP_H) g->w.camy = (int16_t)((maxy - TOP_H) / 2);

    if (!g->lg_scr) ui_toast(g);
    render_world(g);
    lf_finish(g);
    ride_music(g);
}

void game_key(Game *g, int key, int down)
{
    if (key < 0 || key >= K__COUNT) return;
    g->held[key] = down;
    if (g->boot_t) { if (down) { g->boot_t = 0; music_floppy(g->music, 0); } return; }   /* écran DOS : une touche le passe */
    if (g->cut_kind) { if (down) cut_end(g); return; }
    if (g->mv_kind) { if (down) movie_end(g); return; }   /* 0xDE688 : une touche arrête le film */   /* 0x5C7D1 : une touche arrête l'animation */
    if (down && key == K_ESC && (g->kmod & 4) && g->screen == SCREEN_GAME) { g->quit_ask = 1; return; }   /* 0x142B6 : Alt + Échap */
    if (down && key == K_ESC && (g->pince > 0 || (g->lg_tool && g->lg_tool != 8)) && !g->lg_scr) { pince_release(g, 1); g->lg_tool = g->legacy ? 8 : 0; return; }
    /* 0x142F1 : Échap (code 1) = outil 8 ; une fois l'outil 8 pris, le remake ouvre son menu */
    if (down && key == K_ESC && g->legacy && g->screen == SCREEN_GAME && !g->lg_scr && (g->tool != TOOL_NONE || g->lg_tool != 8)) {
        g->tool = TOOL_NONE; g->w.placing = 0; g->w.place_step = 0; g->lg_tool = 8; return;
    }
    if (down && key == K_ESC && MB_bar >= 0) { mb_close(); return; }   /* barre de menus d'origine ouverte */
    if (down && key == K_ESC && g->opt_open) { g->opt_open = 0; return; }
    if (down && key == K_ENTER && g->ui.focus == 90) { g->rn_enter = 1; return; }   /* « Renommer » de la fiche moderne */
    if (down && RN_on && (g->lg_scr & 0x100)) {                    /* dialogue « NOUVEAU NOM? » (0x3B496) */
        RN_key = key == K_ENTER || key == K_DOWN ? 1 : key == K_ESC ? 2 : key == K_LEFT ? 3 : key == K_RIGHT ? 4 : RN_key;
        return;
    }
    if (down && (key == K_ENTER || key == K_SPACE) && g->lg_scr == 0x14E) { RES_key = 1; return; }   /* 0xDE688 = 0x1C / 0x39 */
    if (down && (key == K_ENTER || key == K_ESC) && g->lg_scr == 0x152) { STO_key = 1; return; }     /* 0xDE688 = 0x1C / 1 */
    if (down && key == K_ESC && g->lg_scr) { lf_leave(g); lg_shut(g, 0); return; }
    if (down && g->demo_on) { g->demo_on = 2; return; }          /* démo : une touche l'arrête (0x5B82A) */
    if (down && key == K_F9 && (g->screen == SCREEN_GAME || g->screen == SCREEN_MENU) && !g->demo_on) { interface_toggle(g); return; }   /* F9 : OTP ⇄ Legacy */
    if (down && g->legacy && g->screen != SCREEN_GAME && g->screen != SCREEN_MENU && !g->opt_open && FR_ok > 0) {   /* formulaire et carte d'origine */
        if (key == K_ESC && g->screen == SCREEN_MENU && FR_state == 1) { g->opt_open = 1; return; }   /* (remake) options */
        if (key == K_ESC && g->screen == SCREEN_SETUP) { g->screen = SCREEN_MENU; FR_state = 1; return; }
        if (FR_state == 4 && g->screen == SCREEN_MENU) { RN_key = key == K_ENTER || key == K_DOWN ? 1 : key == K_ESC ? 2 : key == K_LEFT ? 3 : key == K_RIGHT ? 4 : RN_key; return; }
        FR_key = key; return;
    }
    if (down && key == K_ESC && g->screen == SCREEN_WORLD) { g->screen = SCREEN_SETUP; return; }
    if (down && key == K_ESC && g->screen == SCREEN_SETUP) { g->screen = SCREEN_MENU; g->ui.focus = 0; return; }
    if (down && key == K_TAB && g->screen == SCREEN_SETUP) { g->ui.focus = g->ui.focus % 3 + 1; return; }
    if (!down || g->screen != SCREEN_GAME) return;
    if (key == K_ESC) {
        if (g->tool != TOOL_NONE) { g->tool = TOOL_NONE; g->w.placing = 0; g->w.place_step = 0; }
        else if (g->selected && g->w.route_edit) staff_route_edit(&g->sim, g->selected);
        else if (g->nz) {                                         /* la fenêtre de devant se ferme */
            int id = g->zord[g->nz - 1];
            if (id == 5) g->selected = 0;
            win_set(g, id, 0);
        }
        else g->menu_open = !g->menu_open;
    }
    if (key == K_SPACE || key == K_P) g->paused = !g->paused;
    if (key >= K_F1 && key <= K_F7) { static const int FK[7] = { WIN_PARK, WIN_FIN, WIN_RESEARCH, WIN_THOUGHTS, WIN_STOCK, WIN_ORDERS, WIN_LISTS }; if (!g->legacy) win_toggle(g, FK[key - K_F1]); }   /* F1 parc … F6 stocks */
    if (key == K_TAB && !g->legacy && g->screen == SCREEN_GAME) { g->build_min = !g->build_min; settings_save(g); return; }   /* remake : replier la palette Construction */
    if (key == K_F) { toggle_fireworks(g); return; }   /* 0x13BF3 : code clavier 0x21 */
    if (key == K_R && g->legacy) { g->lg_svga = !g->lg_svga; settings_save(g); return; }   /* 0x140AF : code 0x13, VGA / SVGA */
    if (key == K_O) {                                  /* touche O : ouvrir / fermer le parc (LANG 25 n° 16) */
        park_toggle_key(g);
        toast(g, g->w.park.open ? T("Le parc est ouvert") : T("Le parc est fermé : les visiteurs ne peuvent plus entrer"));
        return;
    }
    if (key == K_F7) { g->fin_tab = 1; if (!g->open[2]) win_toggle(g, WIN_FIN); }   /* F7 : graphiques */
    if (key == K_PLUS && g->speed < 4) { g->speed++; g->ospd = g->speed - 1; }
    else if (key == K_PLUS && g->speed == 4 && game_enh(g, E_FAST)) { g->speed = 8; g->ospd = 7; }   /* amélioration : × 8 */
    if (key == K_MINUS && g->speed > 1) { g->speed = g->speed == 8 ? 4 : g->speed - 1; g->ospd = g->speed - 1; }
    if (key >= K_1 && key <= K_4) { g->cat = key - K_1; g->scroll = 0; }
    orig_keys(g, key);
}

/* Touches d'origine (0x13BF3, table 0x13CDA, contrôles dans l'octet +0x14 : 1 Maj, 2 Ctrl, 4 Alt).
   Défilement case par case de l'original (flèches, Début, Fin, Page préc. / suiv.) volontairement pas repris : le
   remake garde son défilement continu. F3 / F4 : vitesse 0xD6634 − / + 1 (ordre 0x42) ; F5 / F6 / F7 : listes
   0xF / 0xE / 0x10 ; « / » : conseiller (0xD778D) ; N : recherche (0x515A0) ; S : bruitages et musique (0xBA721 /
   0xBA715), Maj + S : entrepôt (0x798D7), Ctrl + S : bourse (0x4B11E), Alt + S : sauvegarde rapide (ordre 0x26 →
   0x2DF12(0)) ; Alt + L : chargement rapide (ordre 0x28 → 0x2E035(0)) ; [ / ] : volume de la musique ∓ 4 (0xB1513,
   0..127, 0x800AB) ; Maj + B : achat automatique du bus (0xD7763). Triche (0xD6682, nom du joueur « HORZA »,
   0x2EA62 : table 0xB8C58, caractère i décalé de i) : C = argent (ordre 0x38 : + 50 000, Maj : + 15 536, J+10
   sans écriture au livre, message LANG 531 dans la boîte 0x56), Alt / Ctrl / Maj + Z = toutes les attractions /
   boutiques / décors disponibles, F8 / 8 = négociation des salaires / des fournisseurs (0x44EA5(2 / 4)).
   M : carte du monde 0x560D2 (wm_scene) ; Maj + T : « rendre tout petit ». Pas repris : Ctrl + T (réseau). */
/* Améliorations, une fois par image de jeu (thème OpenTP seulement) : historique mensuel et sauvegarde automatique */
static void enh_frame(Game *g)
{
    static int inited;
    World *w = &g->w; Park *P = &w->park;
    if (g->legacy || g->screen != SCREEN_GAME || g->demo_on) { inited = 0; return; }
    if (!game_enh(g, E_FAST) && g->speed > 4) { g->speed = 4; g->ospd = 3; }
    int month = (int)(w->clock / MONTH);
    if (!inited) { inited = 1; g->enh_last_save = month; }
    if (month < g->hist_last) g->hist_n = 0;                        /* nouvelle partie ou chargement plus ancien */
    if (month != g->hist_last) {                                    /* historique (Finances → Historique) */
        g->hist_last = month;
        int np = 0; long hs = 0;
        for (int i = 1; i < MAX_OBJ; i++) if (w->o[i].cls == CL_PEEP && w->o[i].in_park) { np++; hs += w->o[i].happy; }
        int lo = P->happy_lo, hi = P->happy_hi > lo ? P->happy_hi : lo + 1;
        int32_t v[4] = { P->present, np ? (int32_t)((hs / np - lo) * 100 / (hi - lo)) : 0, P->dirt, P->money };
        if (g->hist_n == 120) { for (int k = 0; k < 4; k++) memmove(g->hist[k], g->hist[k] + 1, 119 * sizeof(int32_t)); g->hist_n = 119; }
        for (int k = 0; k < 4; k++) g->hist[k][g->hist_n] = v[k];
        g->hist_n++;
    }
    if (game_enh(g, E_AUTOSAVE)) {
        int every = g->enh_save_months < 1 ? 3 : g->enh_save_months;
        if (month - g->enh_last_save >= every) {
            char pth[600]; slot_path(g, 9, pth, sizeof pth);
            if (save_write(g, pth) == 0) toast(g, T("Sauvegarde automatique (JEU 09)"));
            g->enh_last_save = month;
        }
    } else g->enh_last_save = month;
}

static int cheat_mode(Game *g)                                    /* 0x2EA62 */
{
    const uint8_t *code = &g->rules.tab[0xB8C58 - 0xB0000];
    char nm[40]; snprintf(nm, sizeof nm, "%s", g->w.park.owner);
    for (char *c = nm; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
    int i = 0;
    for (; code[i] && (uint8_t)((uint8_t)nm[i] << (i & 31)) == code[i]; i++) {}
    return !code[i] && !nm[i];
}
static void orig_keys(Game *g, int key)
{
    Sim *s = &g->sim; Park *p = &g->w.park; int m = g->kmod;
    if (g->ui.focus || RN_on) return;                             /* on tape un nom */
    switch (key) {
    case K_F3: if (g->legacy) { g->ospd--; g->paused = 0; } break;     /* ordre 0x42 : 0xD6634 − 1 */
    case K_F4: if (g->legacy) { g->ospd++; g->paused = 0; } break;
    case K_F5: if (g->legacy) { lf_leave(g); lg_shut(g, 0); lg_open(g, 0xF, 0); } break;   /* 0x35F21(0xF) boutiques */
    case K_F6: if (g->legacy) { lf_leave(g); lg_shut(g, 0); lg_open(g, 0xE, 0); } break;   /* attractions */
    case K_F7: if (g->legacy) { lf_leave(g); lg_shut(g, 0); lg_open(g, 0x10, 0); } break;  /* personnel */
    case K_SLASH: g->lg_adv_off = !g->lg_adv_off; break;            /* 0xD778D */
    case K_N: if (g->legacy) { lg_shut(g, 0); lg_open(g, 0x4E, 0); lf_res_open(g); } else win_toggle(g, WIN_RESEARCH); break;
    case K_S:
        if (m & 1) { if (g->legacy) { lg_shut(g, 0); lg_open(g, 0x52, 0); lf_sto_open(g); } else win_toggle(g, WIN_ORDERS); }
        else if (m & 4) { char pth[600]; slot_path(g, 0, pth, sizeof pth); toast(g, save_write(g, pth) == 0 ? T("Partie sauvegardée") : T("Échec de la sauvegarde")); }
        else if (m & 2) { if (g->legacy) { lg_shut(g, 0); lg_open(g, 0x44, 0); lf_stock_open(g); } else win_toggle(g, WIN_STOCK); }
        else if (g->music) {                                       /* 0xBA721 / 0xBA715 basculés */
            music_sfx_enable(g->music, !music_sfx_enabled(g->music));
            music_set_mode(g->music, music_mode(g->music) == MUSIC_OFF ? MUSIC_FM : MUSIC_OFF); g->music_state = 0;
            settings_save(g);
        }
        break;
    case K_L: if (m & 4) { char pth[600]; slot_path(g, 0, pth, sizeof pth); if (load_from(g, pth) == 0) toast(g, T("Partie chargée")); else toast(g, T("Sauvegarde illisible")); } break;
    case K_LBR: if (g->music) music_set_volume(g->music, music_volume(g->music) - 4 < 0 ? 0 : music_volume(g->music) - 4); break;
    case K_RBR: if (g->music) music_set_volume(g->music, music_volume(g->music) + 4 > 0x7F ? 0x7F : music_volume(g->music) + 4); break;
    case K_T: if (m & 1) g->tiny = !g->tiny; break;            /* 0x13F56 : Maj + T, « rendre tout petit » (0xD7762) */
    case K_M: if (wm_load(g)) { g->wm_on = 1; wm_open(); } break;   /* 0x13BF3 → 0x560D2 */
    case K_H: if (game_enh(g, E_HEAT)) g->heat_mode = (g->heat_mode + 1) % HV__N; break;   /* amélioration : vue suivante */
    case K_B: if (m & 1) { g->bus_manual = s->autobus_off = !s->autobus_off; settings_save(g); toast(g, s->autobus_off ? T("Achat automatique du bus : non") : T("Achat automatique du bus : oui")); } break;
    case K_C:
        if (cheat_mode(g)) {                                       /* ordre 0x38 */
            p->money += (m & 1) ? 0x3CB0 : 50000;   /* 0x13BF3 : Maj (bit 1) → 15 536 */
            char nm[64]; snprintf(nm, sizeof nm, "%s", p->owner); snprintf(g->mbox, sizeof g->mbox, lang(g, 531), nm);
            if (!g->legacy) { char t[200]; snprintf(t, sizeof t, "%s", g->mbox); sentence_case(t); toast(g, t); g->mbox[0] = 0; }
        }
        break;
    case K_Z:
        if (cheat_mode(g)) {
            if (m & 4) for (int k = 0; k < g->rules.nride && k < MAX_RIDE_MODELS; k++) g->w.r_avail[k] = 1;
            else if (m & 2) for (int k = 0; k < g->rules.nshop && k < MAX_SHOP_MODELS; k++) g->w.s_avail[k] = 1;
            else if (m & 1) for (int k = 0; k < g->rules.ndecor && k < MAX_DECOR; k++) g->w.d_avail[k] = 1;
        }
        break;
    case K_F8: if (cheat_mode(g) && !g->w.neg.kind) negot_start(s, 2); break;   /* 0x44EA5(2) */
    case K_8:  if (cheat_mode(g) && !g->w.neg.kind) negot_start(s, 4); break;   /* 0x44EA5(4) */
    }
}

/* ---------------------------------------------------------- partie */

void game_new(Game *g)
{
    int32_t sb = g->w.start_bal;                        /* RECOMMENCER : solde au départ du parc (0xD6718) */
    if (g->restart && !sb) sb = (int32_t)restart_bal(g);
    world_new(&g->sim, -1, g->new_diff, g->new_mode);   /* le hasard continue depuis le lancement (comme le jeu) */
    if (g->carry >= 0) {                                /* parc suivant après une vente (0x7C36D → 0x19EEE / 0x1A2CA) */
        g->w.park.money = (int32_t)g->carry; g->w.park.prev_money = g->w.park.money; g->w.park.loan = 0;
    }
    world_setup(&g->sim, g->form_init ? g->new_vis : g->new_diff, g->sel_country);
    Park *p = &g->w.park;
    memcpy(p->owned, g->owned, sizeof p->owned); p->nparks = (int16_t)g->nparks;
    g->carry = -1;
    if (g->restart) {                                   /* ordre 0x3A : 0x1A2CA, B+0x3E (0x2DD9B) */
        const Rules *r = &g->rules;
        p->money = p->prev_money = sb;
        p->loan = p->mode == 2 && !g->nparks ? sb / 2 - (sb / 2) % 50000 : 0;
        int e = p->country >= 0 && p->country < r->ncountry ? r->country[p->country].econ : 0;
        g->w.peep_base = (int16_t)(0x468 + (2 - e) * 500);
        g->restart = 0;
    }
    g->w.start_bal = p->money;                          /* 0xD6718 */
    p->rivals = (int16_t)g->new_rivals; p->rival_force = (int16_t)g->new_force;
    snprintf(p->park_name, sizeof p->park_name, "%s", g->np_park[0] ? g->np_park : T("Mon parc"));
    snprintf(p->owner, sizeof p->owner, "%s", g->np_name);
    snprintf(p->nick, sizeof p->nick, "%s", g->np_nick);
    g->aw_seen = 0; g->bk_shown = -1;
    g->screen = SCREEN_GAME; g->paused = 0; g->speed = 1; g->ospd = 0; g->spd_acc = 0; g->spd_flag = 1;
    g->tool = TOOL_NONE; g->cat = CAT_RIDES; g->selected = 0; g->window = WIN_NONE; win_close_all(g); g->menu_open = 0;
    g->tut = g->new_played ? 0 : -1;                     /* « Déjà joué ? NON » → 0xBA0F8 = 0 */
    if (g->tut < 0) toast(g, T("Construisez une attraction, puis cliquez sur l'entrée du parc pour l'ouvrir"));
}

void game_set_save_path(Game *g, const char *path)
{
    snprintf(g->save_path, sizeof g->save_path, "%s", path);
    FILE *f = fopen(g->save_path, "rb");
    g->has_save = f != NULL;
    if (f) fclose(f);
}

static int save_write(Game *g, const char *path)
{
    if (!path[0]) return -1;
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    g->w.magic = SAVE_MAGIC; g->w.version = SAVE_VERSION;
    int ok = fwrite(&g->w, sizeof g->w, 1, f) == 1;
    fclose(f);
    if (ok) g->has_save = 1;
    return ok ? 0 : -1;
}
int game_save(Game *g) { return save_write(g, g->save_path); }

/* lit une sauvegarde (v38 à v40) dans *out ; 0 = bonne */
static int save_read(const char *path, World *out)
{
    if (!path[0]) return -1;
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    World *tmpp = out; World tmpv; (void)tmpv;
#define tmp (*tmpp)
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);   /* taille exacte : un World d'une autre forme est refusé */
#define OLD_SIZE(f) ((long)((offsetof(World, f) + __alignof__(World) - 1) / __alignof__(World) * __alignof__(World)))
    long o38 = OLD_SIZE(mname), o39 = OLD_SIZE(d_count), o40 = OLD_SIZE(ye_now), o41 = OLD_SIZE(s_cost), o42 = OLD_SIZE(start_bal);   /* tailles en v38 à v40 (champs ajoutés en fin) */
    int ok = 0;
    memset(&tmp, 0, sizeof tmp);
    if (n == (long)sizeof tmp) ok = fread(&tmp, sizeof tmp, 1, f) == 1 && tmp.magic == SAVE_MAGIC && tmp.version == SAVE_VERSION;
    else if (n == o42) { ok = fread(&tmp, (size_t)o42, 1, f) == 1 && tmp.magic == SAVE_MAGIC && tmp.version == 42u; }
    else if (n == o41) { ok = fread(&tmp, (size_t)o41, 1, f) == 1 && tmp.magic == SAVE_MAGIC && tmp.version == 41u; }
    else if (n == o40) { ok = fread(&tmp, (size_t)o40, 1, f) == 1 && tmp.magic == SAVE_MAGIC && tmp.version == 40u; }
    else if (n == o39) { ok = fread(&tmp, (size_t)o39, 1, f) == 1 && tmp.magic == SAVE_MAGIC && tmp.version == 39u; memset(tmp.d_count, 0, sizeof tmp.d_count); }
    else if (n == o38) { ok = fread(&tmp, (size_t)o38, 1, f) == 1 && tmp.magic == SAVE_MAGIC && tmp.version == 38u;
                         memset(tmp.mname, 0, sizeof tmp.mname); memset(tmp.d_count, 0, sizeof tmp.d_count); }
#undef OLD_SIZE
    fclose(f);
#undef tmp
    return ok ? 0 : -1;
}

static int load_from(Game *g, const char *path)
{
    static World tmp;
    if (save_read(path, &tmp)) return -1;
    g->w = tmp;
    if (g->w.version < 43u) g->w.start_bal = (int32_t)restart_bal(g);   /* 0xD6718 : pas sauvé avant la v43 */
    econ_world_init(&g->sim);                                        /* sauvegarde d'avant la v42 : copies des pays et des prix */
    g->pince = 0; g->lg_tool = 0;
    for (int i = 1; i < MAX_OBJ; i++)                                /* sauvé pendant la pince : reposé là où il était */
        if (g->w.o[i].cls == CL_STAFF && g->w.o[i].state == S_HELD) staff_drop(&g->sim, i, g->w.o[i].x >> 8, g->w.o[i].y >> 8);
    g->aw_seen = g->w.park.aw_year; g->tut = -1;
    memcpy(g->owned, g->w.park.owned, sizeof g->owned); g->nparks = g->w.park.nparks; g->carry = -1;
    g->selected = 0; g->tool = TOOL_NONE; g->window = WIN_NONE; win_close_all(g);
    g->screen = SCREEN_GAME;
    return 0;
}
int game_load(Game *g) { return load_from(g, g->save_path); }

/* emplacements : 10 comme l'original (0x1AF83, « JEU 00 » .. « JEU 09 », LANG groupe 2 n° 4..13) ;
   0 = sauvegarde rapide (partie.sav), 1..9 = partie1.sav… à côté */
#define NSLOT 10
static void slot_path(const Game *g, int k, char *p, size_t n)
{
    if (k == 0) { snprintf(p, n, "%s", g->save_path); return; }
    snprintf(p, n, "%s", g->save_path);
    char *dot = strrchr(p, '.'), *sl = strrchr(p, '/');
    if (dot && (!sl || dot > sl)) *dot = 0;
    size_t l = strlen(p); snprintf(p + l, n - l, "%d.sav", k);
}
typedef struct { int ok; char name[40]; int day, month, year; long money; int visitors; } SlotInfo;
static SlotInfo SLOTS[NSLOT]; static long slots_frame = -1000;
static void slots_scan(Game *g)
{
    static World tmp;
    for (int k = 0; k < NSLOT; k++) {
        char p[600]; slot_path(g, k, p, sizeof p);
        SlotInfo *S = &SLOTS[k]; memset(S, 0, sizeof *S);
        if (save_read(p, &tmp)) continue;
        S->ok = 1; snprintf(S->name, sizeof S->name, "%s", tmp.park.park_name[0] ? tmp.park.park_name : T("Parc sans nom"));
        S->money = tmp.park.money; S->visitors = tmp.park.present;
        long c = tmp.clock; S->year = (int)(c / 12000) + 1; S->month = (int)((c % 12000) / 1000);
        S->day = (int)((c % 1000) / (g->rules.tab[0xB7E06 - 0xB0000 + S->month] + 1) + 1);
    }
}
static void ui_slots_window(Game *g)                         /* sauver (1) ou charger (2) : 10 emplacements */
{
    ui_layer(&g->ui);
    Ui *u = &g->ui;
    {   /* emplacements lus une fois à l'ouverture (10 fichiers), plus toutes les 30 images ; fenêtre absente à
           l'image précédente (fermée par n'importe quel moyen) = nouvelle ouverture */
        static long drawn = -1000;
        if (slots_frame < 0 || (long)g->frame_count - drawn > 1) { slots_scan(g); slots_frame = (long)g->frame_count; }
        drawn = (long)g->frame_count;
    }
    ui_block(u, 0, 0, UI_W, UI_H);
    int save = g->slots_mode == 1, rh = UI_H < 720 ? 48 : 54, w = 620, h = 96 + NSLOT * rh + 64, x = (UI_W - w) / 2, y = (UI_H - h) / 2, close = 0;
    ui_window(g, 17, &x, &y, w, h, save ? T("Sauvegarder la partie") : T("Charger une partie"), &close);
    if (close) { g->slots_mode = 0; return; }
    ui_text(u, x + 20, y + 50, 13, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, save ? T("Choisissez un emplacement (un emplacement occupé est remplacé).") : T("Choisissez la partie à reprendre."));
    for (int k = 0; k < NSLOT; k++) {
        const SlotInfo *S = &SLOTS[k]; int ry = y + 76 + k * rh;
        ui_frame(u, x + 16, ry, w - 32, rh - 6, 1, k == 0 ? 0xFFF4F0E6u : 0xFFFFFFFFu);
        ui_text(u, x + 30, ry + 6, 14, FONT_BOLD, COL_TEXT, ALIGN_LEFT, k == 0 ? T("Rapide") : T("Emplacement %d"), k);
        if (S->ok) {
            char m[32]; fmt_money(m, sizeof m, S->money);
            ui_text(u, x + 180, ry + 6, 14, FONT_BOLD, COL_TEXT, ALIGN_LEFT, "%s", S->name);
            ui_text(u, x + 180, ry + 25, 13, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, T("%d %s, an %d · %s · %d visiteurs"), S->day, T(MONTHS[S->month]), S->year, m, S->visitors);
        } else ui_text(u, x + 180, ry + 15, 14, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, T("— vide —"));
        int can = save ? g->screen == SCREEN_GAME : S->ok;
        if (can && ui_button(u, x + w - 136, ry + 8, 104, rh - 22, save ? (S->ok ? T("Remplacer") : T("Sauver")) : T("Charger"), 14, save ? 0 : 1)) {
            char p[600]; slot_path(g, k, p, sizeof p);
            if (save) toast(g, save_write(g, p) == 0 ? T("Partie sauvegardée") : T("Échec de la sauvegarde"));
            else if (load_from(g, p) == 0) { g->paused = 0; toast(g, T("Partie chargée")); }
            else toast(g, T("Sauvegarde illisible"));
            g->slots_mode = 0; g->menu_open = 0; slots_frame = -1000;
        }
    }
    if (ui_button(u, x + 16, y + h - 50, 300, 34, T("Ouvrir le dossier des sauvegardes"), 14, 0)) g->open_saves = 1;   /* ouvert par main_sdl.c */
}

int game_init(Game *g, const char *datadir)
{
    memset(g, 0, sizeof *g);
    g->carry = -1; g->spd_flag = 1; g->rclick_destroy = 1;   /* clic droit = démolir, « ? » visible (1994) */
    g->datadir = datadir; g->cut_img = -1; g->bk_shown = -1; g->tut = -1;
    g->music = music_new(datadir);
    if (pal_load(&g->pal, datadir, "MPALETTE.DAT")) return -1;
    memcpy(&g->vpal, &g->pal, sizeof g->vpal);
    if (spr_load(&g->blk, datadir, "MBLK-0.TAB", "MBLK-0.DAT")) return -1;
    if (spr_load(&g->spr, datadir, "MSPR-0.TAB", "MSPR-0.DAT")) return -1;
    if (spr_load(&g->pointer, datadir, "MPOINTER.TAB", "MPOINTER.DAT")) return -1;
    g->font_ok = spr_load(&g->font, datadir, "MFONT-0.TAB", "MFONT-0.DAT") == 0;
    {   /* images facultatives de l'interface d'origine : le conseiller (MREQ-0, n° 20), sa bulle et les visages (HPANEL-0) */
        g->adv_img = -1; for (int k = 0; k < 3; k++) g->bub_img[k] = g->face_img[k] = -1;
        for (int k = 0; k < 84; k++) g->hp_img[k] = -1;
        g->legacy_sel = -1; g->lg_gsel = 1; g->lg_gscale = 0;
        char pth[1024]; FILE *f; SpriteSet ss; ImageRGBA img;
        snprintf(pth, sizeof pth, "%s/MREQ-0.TAB", datadir);
        for (int k = 0; k < 260; k++) g->mreq_img[k] = -1;
        if ((f = fopen(pth, "rb"))) { fclose(f);
            if (!spr_load(&ss, datadir, "MREQ-0.TAB", "MREQ-0.DAT") && ss.count > 20 && !spr_to_rgba(&img, &ss, &g->pal, 20)) g->adv_img = ui_add_image(&g->ui, img);
            for (int k = 160; k < 260 && k < ss.count; k++)      /* fonds, boutons (0xB7537) et décor des écrans d'origine */
                if (!spr_to_rgba(&img, &ss, &g->pal, k) && img.w) g->mreq_img[k] = ui_add_image(&g->ui, img);
            g->mreq = ss;                                     /* gardée pour Legacy (0xD3B54) */
            ui_tex_face = g->mreq_img[160];                   /* thème Origine : grain de sable (mosaïque des écrans, 0xB67C4 type 6) */
        }
        snprintf(pth, sizeof pth, "%s/HPANEL-0.TAB", datadir);
        if ((f = fopen(pth, "rb"))) { fclose(f);
            if (!spr_load(&ss, datadir, "HPANEL-0.TAB", "HPANEL-0.DAT") && ss.count > 83) {
                for (int k = 0; k < 3; k++) {
                    if (!spr_to_rgba(&img, &ss, &g->pal, 81 + k)) g->bub_img[k] = ui_add_image(&g->ui, img);
                    if (!spr_to_rgba(&img, &ss, &g->pal, 26 + k)) g->face_img[k] = ui_add_image(&g->ui, img);
                }
                for (int k = 1; k < 84; k++) if (!spr_to_rgba(&img, &ss, &g->pal, k) && img.w) g->hp_img[k] = ui_add_image(&g->ui, img);
                g->hpanel = ss;
                if (g->hp_img[21] >= 0) {                     /* thème Origine : grain bleu du grand panneau de la barre du bas
                                                                 (HPANEL-0 n° 21, intérieur 72 × 24 sans les bords) */
                    const ImageRGBA *hp = &g->ui.images[g->hp_img[21]];
                    enum { TX = 4, TY = 4, TW = 72, TH = 24 };
                    if (hp->w >= TX + TW && hp->h >= TY + TH) {
                        ImageRGBA bl = { TW, TH, malloc((size_t)TW * TH * 4) };
                        if (bl.px) {
                            for (int yy = 0; yy < TH; yy++) for (int xx = 0; xx < TW; xx++) bl.px[yy * TW + xx] = hp->px[(TY + yy) * hp->w + TX + xx] | 0xFF000000u;
                            ui_tex_blue = ui_add_image(&g->ui, bl);
                        }
                    }
                }
            }
        }
    }
    if (anim_load(&g->anim, datadir, "MSTA-0.ANI", "MFRA-0.ANI", "MELE-0.ANI")) return -1;
    char path[1024];
    snprintf(path, sizeof path, "%s/LANG4-0.DAT", datadir);
    if (lang_load(&g->lang, path)) {
        snprintf(path, sizeof path, "%s/LANG0-0.DAT", datadir);
        lang_load(&g->lang, path);
    }
    g->lang_id = TR_FR;                               /* jusqu'aux réglages (game_settings_load) */
    snprintf(path, sizeof path, "%s/../MAIN.EXE", datadir);
    if (exe_load_object(&g->exe, path, ANY_ADDR)) { fprintf(stderr, "otp: MAIN.EXE introuvable (%s)\n", path); return -2; }
    if (rules_load(&g->rules, &g->exe)) { fprintf(stderr, "otp: tables de MAIN.EXE illisibles\n"); return -3; }
    snprintf(path, sizeof path, "%s/../MAIN.EXE", datadir);
    rules_relocate_riders(&g->rules, path, datadir);
    snprintf(path, sizeof path, "%s/../SAVE/DEMO.GY", datadir);
    rules_load_template(&g->rules, path);
    g->sim.w = &g->w; g->sim.r = &g->rules; g->sim.anim = &g->anim;
    surf_alloc(&g->fb, WORLD_W, WORLD_H);
    g->c_white = (uint8_t)pal_nearest(&g->pal, 255, 255, 255);
    g->c_black = (uint8_t)pal_nearest(&g->pal, 0, 0, 0);
    g->c_red   = (uint8_t)pal_nearest(&g->pal, 230, 30, 30);
    g->c_green = (uint8_t)pal_nearest(&g->pal, 40, 220, 40);
    g->c_yellow = (uint8_t)pal_nearest(&g->pal, 250, 200, 40);
    g->c_brown = (uint8_t)pal_nearest(&g->pal, 140, 90, 40);
    g->c_vomit = (uint8_t)pal_nearest(&g->pal, 150, 190, 60);
    build_defs(g);
    g->speed = 1; g->new_diff = 0; g->new_mode = 1;
    {   /* carte du monde du remake ; pays par défaut : le premier dont le terrain est gratuit (Royaume-Uni) */
        ImageRGBA img; g->map_img = worldmap_image(&img, 960, 420) == 0 ? ui_add_image(&g->ui, img) : -1;
        g->sel_country = 0;
        for (int i = 0; i < g->rules.ncountry; i++) if (g->rules.country[i].land == 0) { g->sel_country = i; break; }
        g->hover_country = -1;
    }
    g->hover_tx = g->hover_ty = -1;
    build_demo(g);
    g->screen = SCREEN_MENU;
    return 0;
}

void game_free(Game *g)
{
    spr_free(&g->blk); spr_free(&g->spr); spr_free(&g->pointer); if (g->font_ok) spr_free(&g->font);
    anim_free(&g->anim); lang_free(&g->lang); exe_free(&g->exe);
    surf_free(&g->fb);
    cutscene_free(&g->cut);
    if (g->mv) { movie_close(g->mv); free(g->mv); g->mv = NULL; }
    music_free(g->music); g->music = NULL;
    for (int i = 0; i < g->ui.nimages; i++) free(g->ui.images[i].px);
}
