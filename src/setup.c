/* OpenPark - premier lancement : choix du dossier de Theme Park (voir setup.h) */
#include "setup.h"
#include "i18n.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <windows.h>
#endif

/* ---------------------------------------------------------------- chemins */
static void slashes(char *p)                           /* séparateur unique « / » (Windows l'accepte aussi) */
{
    for (; *p; p++) if (*p == '\\') *p = '/';
}
static void trim_slash(char *p)
{
    size_t l = strlen(p);
    while (l > 1 && p[l - 1] == '/' && !(l == 3 && p[1] == ':')) p[--l] = 0;   /* garde « / » et « C:/ » */
}
static int is_dir(const char *p)
{
    struct stat st;
    return p[0] && stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}
static int is_file(const char *dir, const char *name)
{
    char p[SETUP_PATH * 2]; struct stat st;
    snprintf(p, sizeof p, "%s/%s", dir, name);
    return stat(p, &st) == 0 && !S_ISDIR(st.st_mode);
}
static void abspath(const char *in, char *out, size_t n)
{
#ifdef _WIN32
    if (!_fullpath(out, in, n)) snprintf(out, n, "%s", in);
#else
    char *r = realpath(in, NULL);
    snprintf(out, n, "%s", r ? r : in);
    free(r);
#endif
    slashes(out); trim_slash(out);
}
static void parent(char *p)                            /* « /a/b » → « /a » ; « C:/ » → "" (les lecteurs) ; « / » reste */
{
    trim_slash(p);
#ifdef _WIN32
    if (strlen(p) <= 3 && p[1] == ':') { p[0] = 0; return; }
#endif
    char *s = strrchr(p, '/');
    if (!s) { p[0] = 0; return; }
    if (s == p) p[1] = 0;
#ifdef _WIN32
    else if (s == p + 2 && p[1] == ':') s[1] = 0;
#endif
    else *s = 0;
}

int setup_data_ok(const char *datadir)
{
    if (!is_dir(datadir) || !is_file(datadir, "MPALETTE.DAT") || !is_file(datadir, "MSPR-0.TAB")) return 0;
    char up[SETUP_PATH + 80]; snprintf(up, sizeof up, "%s/..", datadir);
    return is_file(up, "MAIN.EXE");
}

int setup_find_data(const char *root, char *out, size_t n)
{
    static const char *SUB[] = { "", "/DATA", "/GAME/DATA", "/game/GAME/DATA", "/THEMEPRK/DATA", "/THEME/DATA", NULL };
    char r[SETUP_PATH], p[SETUP_PATH + 32];
    snprintf(r, sizeof r, "%s", root); slashes(r); trim_slash(r);
    if (!r[0]) return 0;
    if (!is_dir(r)) {                                  /* un fichier (MAIN.EXE glissé…) : son dossier */
        char *s = strrchr(r, '/'); if (!s) return 0;
        if (s == r) s[1] = 0; else *s = 0;
    }
    for (int k = 0; SUB[k]; k++) {
        snprintf(p, sizeof p, "%s%s", strcmp(r, "/") ? r : "", SUB[k]);
        if (!p[0]) continue;
        if (setup_data_ok(p)) { abspath(p, out, n); return 1; }
    }
    return 0;
}

int setup_autodetect(const char *basepath, char *out, size_t n)
{
    char p[SETUP_PATH];
    const char *rel[] = { "", "/..", "/../..", "/../../..", NULL };   /* à côté du programme (et de l'appli Mac) */
    if (basepath && basepath[0])
        for (int k = 0; rel[k]; k++) { snprintf(p, sizeof p, "%s%s", basepath, rel[k]); if (setup_find_data(p, out, n)) return 1; }
    if (setup_find_data(".", out, n) || setup_find_data("..", out, n)) return 1;
#ifdef _WIN32
    static const char *WIN[] = { "C:/GOG Games/Theme Park", "C:/Program Files (x86)/GOG Galaxy/Games/Theme Park",
                                 "C:/Program Files/GOG Galaxy/Games/Theme Park", "C:/Program Files (x86)/GOG.com/Theme Park",
                                 "C:/Program Files (x86)/Origin Games/Theme Park", "C:/THEMEPRK", NULL };
    for (int k = 0; WIN[k]; k++) if (setup_find_data(WIN[k], out, n)) return 1;
#endif
    return 0;
}

/* ---------------------------------------------------------------- reglages.cfg */
int setup_cfg_read(const char *cfgpath, char *out, size_t n)
{
    FILE *f = fopen(cfgpath, "r");
    if (!f) return 0;
    char line[SETUP_PATH + 32]; int ok = 0;
    while (fgets(line, sizeof line, f))
        if (!strncmp(line, "donnees=", 8)) {
            line[strcspn(line, "\r\n")] = 0;
            snprintf(out, n, "%s", line + 8); ok = out[0] ? 1 : -1;
        }
    fclose(f);
    return ok;
}
void setup_cfg_write(const char *cfgpath, const char *datadir)
{
    char *keep = NULL; size_t kl = 0;
    FILE *f = fopen(cfgpath, "r");
    if (f) {
        char line[SETUP_PATH + 32];
        while (fgets(line, sizeof line, f)) {
            if (!strncmp(line, "donnees=", 8)) continue;
            size_t l = strlen(line); char *nk = realloc(keep, kl + l + 1);
            if (!nk) break;
            keep = nk; memcpy(keep + kl, line, l + 1); kl += l;
        }
        fclose(f);
    }
    if ((f = fopen(cfgpath, "w"))) {
        if (keep) fputs(keep, f);
        fprintf(f, "donnees=%s\n", datadir);
        fclose(f);
    }
    free(keep);
}

int setup_lang_from_locale(const char *c)
{
    if (!c) return TR_EN;
    if (!strncasecmp(c, "fr", 2)) return TR_FR;
    if (!strncasecmp(c, "de", 2)) return TR_DE;
    if (!strncasecmp(c, "it", 2)) return TR_IT;
    if (!strncasecmp(c, "es", 2)) return TR_ES;
    return TR_EN;
}

/* ---------------------------------------------------------------- navigateur */
static int cmp_name(const void *a, const void *b) { return strcasecmp((const char *)a, (const char *)b); }

static void list_dir(SetupState *s)
{
    s->n = 0; s->scroll = 0; s->listed = 1;
#ifdef _WIN32
    if (!s->path[0]) {                                 /* lecteurs */
        DWORD m = GetLogicalDrives();
        for (int k = 0; k < 26 && s->n < SETUP_MAXDIR; k++) if (m & (1u << k)) snprintf(s->names[s->n++], 128, "%c:/", 'A' + k);
        return;
    }
#endif
    DIR *d = opendir(s->path);
    if (!d) return;
    struct dirent *e;
    char p[SETUP_PATH + 300];
    while ((e = readdir(d)) && s->n < SETUP_MAXDIR) {
        if (e->d_name[0] == '.' || strlen(e->d_name) >= 128) continue;   /* cachés, « . » et « .. » */
        snprintf(p, sizeof p, "%s/%s", strcmp(s->path, "/") ? s->path : "", e->d_name);
        if (!is_dir(p)) continue;
        memcpy(s->names[s->n++], e->d_name, strlen(e->d_name) + 1);   /* < 128 (vu plus haut) */
    }
    closedir(d);
    qsort(s->names, (size_t)s->n, sizeof s->names[0], cmp_name);
}

void setup_goto(SetupState *s, const char *path)
{
    char p[SETUP_PATH]; snprintf(p, sizeof p, "%s", path); slashes(p); trim_slash(p);
    if (p[0] && !is_dir(p)) parent(p);                 /* un fichier : son dossier */
    if (p[0]) abspath(p, s->path, sizeof s->path); else s->path[0] = 0;
    s->listed = 0;
    if (!setup_find_data(s->path, s->found, sizeof s->found)) s->found[0] = 0;
}

void setup_init(SetupState *s, const char *start)
{
    memset(s, 0, sizeof *s);
    const char *h = start && start[0] ? start : getenv("HOME");
#ifdef _WIN32
    if (!h) h = getenv("USERPROFILE");
#endif
    setup_goto(s, h ? h : ".");
}

int setup_frame(SetupState *s, Ui *u)
{
    if (!s->listed) list_dir(s);
    s->frame++;
    int W = UI_W, H = UI_H, pw = W - 160 > 900 ? 900 : W - 160, ph = H - 120 > 640 ? 640 : H - 120;
    int x = (W - pw) / 2, y = (H - ph) / 2;
    ui_rect(u, 0, 0, W, H, 0, 0xFF2E5A1Eu);            /* pelouse */
    for (int k = 0; k < 40; k++) ui_rect(u, (k * 397) % W, (k * 211) % H, 6, 6, 3, k & 1 ? 0xFFD94040u : 0xFFF0E060u);   /* fleurs */
    int close = 0;
    ui_window_chrome(u, x, y, pw, ph, "OpenPark", &close);
    if (close) { s->quit = 1; return 0; }
    int cx = x + 24, cw = pw - 48, cy = y + UI_TITLE_H + 16;
    ui_text(u, cx, cy, 20, FONT_BOLD, COL_TEXT, ALIGN_LEFT, "%s", T("Bienvenue !")); cy += 32;
    ui_text(u, cx, cy, 14, FONT_REGULAR, COL_TEXT, ALIGN_LEFT, "%s", T("OpenPark a besoin des fichiers de Theme Park (1994) : aucun n'est fourni.")); cy += 20;
    ui_text(u, cx, cy, 14, FONT_REGULAR, COL_TEXT, ALIGN_LEFT, "%s", T("Montrez le dossier de votre jeu (GOG, CD…) : celui qui contient MAIN.EXE et DATA.")); cy += 20;
    ui_text(u, cx, cy, 14, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s", T("Vous pouvez aussi glisser le dossier sur cette fenêtre.")); cy += 30;

    /* chemin + bouton « dossier parent » */
    int bh = 30;
    if (ui_button(u, cx, cy, 110, bh, T("Remonter"), 14, 0) && (s->path[0] && strcmp(s->path, "/"))) {
        char p[SETUP_PATH]; snprintf(p, sizeof p, "%s", s->path); parent(p);
#ifdef _WIN32
        if (!p[0]) { s->path[0] = 0; s->listed = 0; s->found[0] = 0; } else
#endif
        setup_goto(s, p);
    }
    ui_frame(u, cx + 120, cy, cw - 120, bh, 1, 0xFFFFFFFFu);
    {   /* chemin trop long : on garde la fin */
        const char *t = s->path[0] ? s->path : T("Poste de travail");
        while (strlen(t) > 8 && ui_text_width(u, t, 13, FONT_REGULAR) > cw - 140) { t++; while ((*t & 0xC0) == 0x80) t++; }
        ui_text(u, cx + 130, cy + 8, 13, FONT_REGULAR, 0xFF000000u, ALIGN_LEFT, "%s%s", t != s->path && s->path[0] ? "…" : "", t);
    }
    cy += bh + 10;

    /* liste des sous-dossiers */
    int lh = 26, lb = ph - (cy - y) - 110, rows = lb / lh;
    if (rows < 3) rows = 3;
    lb = rows * lh;
    ui_frame(u, cx, cy, cw, lb, 1, 0xFFFFFFFFu);
    if (ui_hover(u, cx, cy, cw, lb) && u->wheel) { s->scroll -= u->wheel * 3; }
    if (s->scroll > s->n - rows) s->scroll = s->n - rows;
    if (s->scroll < 0) s->scroll = 0;
    int go = -1;
    for (int r = 0; r < rows && s->scroll + r < s->n; r++) {
        int i = s->scroll + r, ry = cy + 2 + r * lh;
        int hov = ui_hover(u, cx + 2, ry, cw - 4, lh);
        if (hov) ui_rect(u, cx + 2, ry, cw - 4, lh, 0, 0xFFCCCCFFu);
        ui_rect(u, cx + 10, ry + 7, 16, 12, 2, 0xFFE8B84Au); ui_rect(u, cx + 10, ry + 5, 8, 4, 1, 0xFFE8B84Au);   /* dossier */
        ui_text(u, cx + 34, ry + 5, 14, FONT_REGULAR, 0xFF000000u, ALIGN_LEFT, "%s", s->names[i]);
        if (hov && u->pressed) go = i;
    }
    if (!s->n) ui_text(u, cx + cw / 2, cy + lb / 2 - 8, 14, FONT_REGULAR, 0xFF808080u, ALIGN_CENTER, "%s", T("(aucun sous-dossier)"));
    if (s->n > rows) {                                 /* ascenseur */
        int th = lb * rows / s->n, ty = cy + (lb - th) * s->scroll / (s->n - rows);
        ui_rect(u, cx + cw - 8, ty, 6, th, 3, 0xFF808080u);
    }
    ui_block(u, cx, cy, cw, lb);
    if (go >= 0) {
        char p[SETUP_PATH + 130];
        if (!s->path[0]) snprintf(p, sizeof p, "%s", s->names[go]);
        else snprintf(p, sizeof p, "%s/%s", strcmp(s->path, "/") ? s->path : "", s->names[go]);
        setup_goto(s, p);
    }
    cy += lb + 14;

    /* verdict et boutons */
    if (s->found[0]) {
        ui_text(u, cx, cy, 15, FONT_BOLD, COL_GOOD, ALIGN_LEFT, "%s", T("Theme Park est bien là."));
        const char *t = s->found;
        while (strlen(t) > 8 && ui_text_width(u, t, 12, FONT_REGULAR) > cw - 260) { t++; while ((*t & 0xC0) == 0x80) t++; }
        ui_text(u, cx, cy + 22, 12, FONT_REGULAR, COL_MUTED, ALIGN_LEFT, "%s%s", t != s->found ? "…" : "", t);
    } else ui_text(u, cx, cy, 15, FONT_BOLD, COL_BAD, ALIGN_LEFT, "%s", T("Pas de Theme Park dans ce dossier."));
    int by = y + ph - 54, ok = s->found[0] != 0;
    if (ui_button(u, x + pw - 24 - 130, by, 130, 36, ok ? T("Jouer") : T("Jouer"), 16, ok ? 1 : 2) && ok) return 1;
    if (ui_button(u, x + pw - 24 - 130 - 10 - 120, by, 120, 36, T("Quitter"), 15, 0)) s->quit = 1;
    return 0;
}
