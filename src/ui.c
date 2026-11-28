#include "ui.h"
#include "i18n.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

int ui_w = UI_REF_W, ui_h = UI_REF_H;

void ui_begin(Ui *u)
{
    u->ncmds = 0;
    u->hot_blocked = 0;
    u->hit_layer = u->hit_next; u->hit_next = -1; u->layer = 0;   /* couche la plus haute sous la souris à l'image d'avant */
}
void ui_layer(Ui *u) { u->layer++; }

static UiCmd *push(Ui *u)
{
    if (u->suppress || u->ncmds >= UI_MAX_CMDS) return NULL;
    UiCmd *c = &u->cmds[u->ncmds++];
    memset(c, 0, sizeof *c);
    return c;
}

void ui_rect(Ui *u, int x, int y, int w, int h, int radius, uint32_t color)
{
    UiCmd *c = push(u); if (!c) return;
    c->type = UC_RECT; c->x = (int16_t)x; c->y = (int16_t)y; c->w = (int16_t)w; c->h = (int16_t)h;
    c->radius = (int16_t)radius; c->color = color;
}

void ui_grad(Ui *u, int x, int y, int w, int h, int radius, uint32_t top, uint32_t bottom)
{
    UiCmd *c = push(u); if (!c) return;
    c->type = UC_RECT; c->x = (int16_t)x; c->y = (int16_t)y; c->w = (int16_t)w; c->h = (int16_t)h;
    c->radius = (int16_t)radius; c->color = top; c->color2 = bottom;
}

void ui_text(Ui *u, int x, int y, int size, int font, uint32_t color, int align, const char *fmt, ...)
{
    UiCmd *c = push(u); if (!c) return;
    c->type = UC_TEXT; c->x = (int16_t)x; c->y = (int16_t)y; c->size = (int16_t)size;
    c->font = (uint8_t)font; c->color = color; c->align = (uint8_t)align;
    va_list ap; va_start(ap, fmt);
    if (fmt[0] == '%' && fmt[1] == 's' && !fmt[2]) snprintf(c->text, sizeof c->text, "%s", T(va_arg(ap, const char *)));   /* texte tout fait */
    else vsnprintf(c->text, sizeof c->text, T(fmt), ap);                                                                 /* traduction du format */
    va_end(ap);
}

void ui_image(Ui *u, int image, int x, int y, int w, int h)
{
    UiCmd *c = push(u); if (!c) return;
    c->type = UC_IMAGE; c->image = image;
    c->x = (int16_t)x; c->y = (int16_t)y; c->w = (int16_t)w; c->h = (int16_t)h;
}

int ui_tex_face = -1, ui_tex_blue = -1;
/* un clic n'agit qu'une fois : le widget qui le prend l'efface, pour qu'un élément ouvert ou dessiné ensuite dans la
   même image (menu, cartes, fenêtre) ne le reçoive pas aussi */
int ui_take(Ui *u) { u->clicks++; u->pressed = 0; return 1; }
void ui_tile(Ui *u, int image, int x, int y, int w, int h, int scale)
{
    if (image < 0 || w <= 0 || h <= 0) return;
    UiCmd *c = push(u); if (!c) return;
    c->type = UC_TILE; c->image = image; c->size = (int16_t)(scale < 1 ? 1 : scale);
    c->x = (int16_t)x; c->y = (int16_t)y; c->w = (int16_t)w; c->h = (int16_t)h;
}

void ui_image_fit(Ui *u, int image, int x, int y, int w, int h)
{
    if (image < 0 || image >= u->nimages || !u->images[image].w) return;
    const ImageRGBA *im = &u->images[image];
    /* agrandissement entier si possible, pour garder les pixels nets */
    int sw = w * 256 / im->w, sh = h * 256 / im->h, s = sw < sh ? sw : sh;
    if (s >= 512) s = (s / 256) * 256;
    int dw = im->w * s / 256, dh = im->h * s / 256;
    ui_image(u, image, x + (w - dw) / 2, y + (h - dh) / 2, dw, dh);
}

int ui_text_width(Ui *u, const char *s, int size, int font)
{
    s = T(s);
    return u->measure ? u->measure(u->measure_ctx, s, size, font) : ui_bitmap_measure(NULL, s, size, font);
}

int ui_hover(const Ui *u, int x, int y, int w, int h)
{
    if (u->suppress || u->noinput) return 0;
    if (u->hit_layer >= 0 && u->layer != u->hit_layer) return 0;   /* une autre couche est devant, sous la souris */
    return u->mx >= x && u->my >= y && u->mx < x + w && u->my < y + h;
}

void ui_block(Ui *u, int x, int y, int w, int h)
{
    if (!u->suppress && u->mx >= x && u->my >= y && u->mx < x + w && u->my < y + h) { u->hot_blocked = 1; u->hit_next = u->layer; }
}

/* ===================================================================== Platinum (Mac OS 8 / 9)
   Tout est à plat, au point près : faces gris 0xDDDDDD, filets blancs en haut à gauche, gris en bas
   à droite, contours noirs, rayures fines dans les barres de titre. Pas de dégradé ni d'ombre douce. */
int ui_theme = THEME_PLATINUM;
/*                              face        clair       moyen       ombre       sombre      noir        surlignage  texte       creux       titre       texte titre bureau      barre menus enfoncé     atténué */
static const uint32_t THEMES[THEME__COUNT][TC__COUNT] = {
    /* Platinum */ { 0xFFDDDDDDu, 0xFFFFFFFFu, 0xFFBBBBBBu, 0xFF888888u, 0xFF555555u, 0xFF000000u, 0xFF333399u, 0xFF000000u, 0xFFEEEEEEu, 0xFFDDDDDDu, 0xFF000000u, 0xFF6F7F96u, 0xFFDDDDDDu, 0xFF6E6E6Eu, 0xFF555555u },
    /* Win 3.1 */  { 0xFFC0C0C0u, 0xFFFFFFFFu, 0xFFC0C0C0u, 0xFF808080u, 0xFF404040u, 0xFF000000u, 0xFF000080u, 0xFF000000u, 0xFFFFFFFFu, 0xFF000080u, 0xFFFFFFFFu, 0xFF008080u, 0xFFFFFFFFu, 0xFFC0C0C0u, 0xFF404040u },
    /* Origine */  { 0xFFFFDB86u, 0xFFFFF3B0u, 0xFFFFCB79u, 0xFFEF8641u, 0xFFA65D1Cu, 0xFF51280Cu, 0xFF4586E7u, 0xFF753C14u, 0xFFFFE9A8u, 0xFF6DC3FFu, 0xFF0C2C65u, 0xFF000000u, 0xFF6DC3FFu, 0xFFFFCB79u, 0xFFB66128u },
    /* Pixel */    { 0xFFF4EBD6u, 0xFFFFFAEEu, 0xFFDCCFAFu, 0xFFB3A27Du, 0xFF6E5F45u, 0xFF14161Cu, 0xFFD8403Au, 0xFF1E2230u, 0xFFFFFDF6u, 0xFFD8403Au, 0xFFFFFFFFu, 0xFF1B2433u, 0xFFD8403Au, 0xFFF2B830u, 0xFF6E6656u },
};
uint32_t ui_tc(int k) { return THEMES[ui_theme >= 0 && ui_theme < THEME__COUNT ? ui_theme : 0][k]; }
/* encre des titres de la barre des menus : blanche si la barre est foncée (thèmes Origine et Pixel) */
uint32_t ui_menubar_ink(void)
{
    if (ui_theme == THEME_ORIGINAL) return 0xFF0C2C65u;   /* bleu nuit sur le bleu ciel des boutons */
    uint32_t c = ui_tc(TC_MENUBAR);
    int l = (int)((c >> 16 & 255) * 3 + (c >> 8 & 255) * 6 + (c & 255)) / 10;
    return l < 128 ? 0xFFFFFFFFu : ui_tc(TC_TEXT);
}
#define PT_FACE   ui_tc(TC_FACE)
#define PT_LIGHT  ui_tc(TC_LIGHT)
#define PT_MID    ui_tc(TC_MID)
#define PT_SHADOW ui_tc(TC_SHADOW)
#define PT_DARK   ui_tc(TC_DARK)
#define PT_BLACK  ui_tc(TC_BLACK)
#define PT_HILITE ui_tc(TC_HILITE)   /* surlignage des menus et des sélections */

static void hline(Ui *u, int x, int y, int w, uint32_t c) { if (w > 0) ui_rect(u, x, y, w, 1, 0, c); }
static void vline(Ui *u, int x, int y, int h, uint32_t c) { if (h > 0) ui_rect(u, x, y, 1, h, 0, c); }
static void box(Ui *u, int x, int y, int w, int h, uint32_t c)   /* contour 1 point */
{
    hline(u, x, y, w, c); hline(u, x, y + h - 1, w, c); vline(u, x, y + 1, h - 2, c); vline(u, x + w - 1, y + 1, h - 2, c);
}
static void bevel2(Ui *u, int x, int y, int w, int h, int sunken)   /* relief sur deux filets */
{
    uint32_t a = sunken ? PT_SHADOW : PT_LIGHT, b = sunken ? PT_LIGHT : PT_SHADOW;
    hline(u, x, y, w - 1, a); vline(u, x, y + 1, h - 2, a);
    hline(u, x + 1, y + h - 1, w - 1, b); vline(u, x + w - 1, y, h - 1, b);
    if (!sunken) { hline(u, x + 2, y + h - 2, w - 3, PT_MID); vline(u, x + w - 2, y + 1, h - 3, PT_MID); }
    else { hline(u, x + 1, y + 1, w - 3, PT_MID); vline(u, x + 1, y + 2, h - 4, PT_MID); }
}
/* triangle plein (flèches) : dir 0 haut, 1 droite, 2 bas, 3 gauche ; s = demi-largeur */
static void triangle(Ui *u, int cx, int cy, int s, int dir, uint32_t c)
{
    for (int k = 0; k < s; k++) {
        int len = 2 * (s - k) - 1;
        switch (dir) {
        case 0: hline(u, cx - (s - k - 1), cy - s / 2 + k, len, c); break;
        case 2: hline(u, cx - (s - k - 1), cy + s / 2 - k, len, c); break;
        case 1: vline(u, cx + s / 2 - k, cy - (s - k - 1), len, c); break;
        default: vline(u, cx - s / 2 + k, cy - (s - k - 1), len, c); break;
        }
    }
}


/* ===================================================================== Pixel (style de l'écran d'accueil) */
void ui_px_box(Ui *u, int x, int y, int w, int h, int p, uint32_t c)
{
    if (w <= 4 * p || h <= 4 * p) { ui_rect(u, x, y, w, h, 0, c); return; }
    ui_rect(u, x + 2 * p, y, w - 4 * p, h, 0, c);
    ui_rect(u, x + p, y + p, w - 2 * p, h - 2 * p, 0, c);
    ui_rect(u, x, y + 2 * p, w, h - 4 * p, 0, c);
}
static uint32_t shade_col(uint32_t c, int num)          /* num / 10 de la couleur */
{
    uint32_t r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
    return 0xFF000000u | (r * num / 10) << 16 | (g * num / 10) << 8 | (b * num / 10);
}
static uint32_t lift_col(uint32_t c, int den)           /* rapproche du blanc de 1 / den */
{
    uint32_t r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
    return 0xFF000000u | (r + (255 - r) / den) << 16 | (g + (255 - g) / den) << 8 | (b + (255 - b) / den);
}
/* Bouton pixel : contour noir en escalier, face, tranche sombre, reflet */
static void px_button(Ui *u, int x, int y, int w, int h, uint32_t face, int down, int hov)
{
    int P = h >= 34 ? 3 : 2, dy = down ? P : 0;
    if (hov && !down) face = lift_col(face, 5);
    ui_px_box(u, x + P, y + 2 * P, w, h, P, 0x50000000u);
    ui_px_box(u, x, y, w, h + P, P, PT_BLACK);
    ui_px_box(u, x + P, y + P + dy, w - 2 * P, h - P - dy, P, shade_col(face, 7));
    ui_px_box(u, x + P, y + P + dy, w - 2 * P, h - 2 * P - (down ? 0 : P), P, face);
    if (w > 8 * P) ui_rect(u, x + 3 * P, y + 2 * P + dy, w - 6 * P, P, 0, lift_col(face, 2));
}
static int px_dark(uint32_t c) { return ((c >> 16) & 255) * 3 + ((c >> 8) & 255) * 6 + (c & 255) < 1150; }

/* fond d'une plaque : en thème Origine, la face du thème reçoit le grain de sable des écrans de 1994 */
static void face_fill_r(Ui *u, int x, int y, int w, int h, int r, uint32_t face)
{
    ui_rect(u, x, y, w, h, r, face);
    if (ui_theme == THEME_ORIGINAL && ui_tex_face >= 0 && face == PT_FACE) {
        int d = r ? r * 3 / 10 + 1 : 0;                   /* le grain reste dans l'arrondi */
        ui_tile(u, ui_tex_face, x + d, y + d, w - 2 * d, h - 2 * d, 3);
    }
}
static void face_fill(Ui *u, int x, int y, int w, int h, uint32_t face) { face_fill_r(u, x, y, w, h, 0, face); }
/* bouton bleu ciel des panneaux de 1994 (HPANEL-0) : contour noir, reflets clairs en haut à gauche, bleu foncé
   en bas à droite ; choisi = sable (comme l'icône choisie de la barre du bas) */
static void og_button(Ui *u, int x, int y, int w, int h, int sel, int down, int hov)
{
    uint32_t f = sel ? 0xFFFFCB79u : hov ? 0xFF79D3FFu : 0xFF6DC3FFu, lt = sel ? 0xFFFFEB92u : 0xFF96EFFFu,
             dk = sel ? 0xFFEF8641u : 0xFF3C79D7u, dk2 = sel ? 0xFFC37124u : 0xFF2859A6u;
    int r = h >= 20 && w >= 20 ? 5 : 3;                /* coins arrondis comme les boutons d'origine */
    uint32_t a = down ? dk : lt, b = down ? lt : dk;
    ui_rect(u, x, y, w, h, r, sel ? 0xFF6B3410u : 0xFF0C2C65u);     /* liseré fin, marine (sable : brun) plutôt que noir */
    ui_rect(u, x + 1, y + 1, w - 2, h - 2, r - 1, b);                 /* bas / droite */
    ui_rect(u, x + 1, y + 1, w - 4, h - 4, r - 1, a);                 /* haut / gauche */
    ui_rect(u, x + 3, y + 3, w - 6, h - 6, r > 3 ? r - 2 : 1, f);
    {   /* grain des boutons de 1994 (bleu, ou sable une fois choisi) ; survol = sans grain, plus clair */
        int tex = sel ? ui_tex_face : hov ? -1 : ui_tex_blue, d = r > 3 ? 2 : 1;
        if (tex >= 0 && w > 10 && h > 10) ui_tile(u, tex, x + 3 + d, y + 3 + d, w - 6 - 2 * d, h - 6 - 2 * d, tex == ui_tex_blue ? 2 : 3);   /* bleu : ×1 en 640 (≈ ×2 ici) */
    }
    (void)dk2;
}

void ui_bevel(Ui *u, int x, int y, int w, int h, int sunken, uint32_t face)
{
    face_fill(u, x, y, w, h, face);
    bevel2(u, x, y, w, h, sunken);
}

void ui_etched_line(Ui *u, int x, int y, int w) { hline(u, x, y, w, PT_SHADOW); hline(u, x, y + 1, w, PT_LIGHT); }

void ui_group(Ui *u, int x, int y, int w, int h, const char *title)
{
    if (ui_theme == THEME_PIXEL) {                     /* cadre de 2 points, étiquette pleine en haut à gauche */
        ui_rect(u, x, y, w, 2, 0, PT_SHADOW); ui_rect(u, x, y + h - 2, w, 2, 0, PT_SHADOW);
        ui_rect(u, x, y, 2, h, 0, PT_SHADOW); ui_rect(u, x + w - 2, y, 2, h, 0, PT_SHADOW);
        if (title && *title) {
            int tw = ui_text_width(u, title, 13, FONT_BOLD) + 16;
            ui_rect(u, x + 10, y - 9, tw, 18, 0, PT_BLACK);
            ui_rect(u, x + 12, y - 7, tw - 4, 14, 0, PT_DARK);
            ui_text(u, x + 18, y - 7, 13, FONT_BOLD, 0xFFFFFFFFu, ALIGN_LEFT, "%s", title);
        }
        return;
    }
    box(u, x + 1, y + 1, w - 1, h - 1, PT_LIGHT);
    box(u, x, y, w - 1, h - 1, PT_SHADOW);
    if (title && *title) {
        int tw = ui_text_width(u, title, 14, FONT_BOLD) + 10;
        ui_rect(u, x + 10, y - 2, tw, 5, 0, PT_FACE);
        ui_text(u, x + 15, y - 8, 14, FONT_BOLD, COL_TEXT, ALIGN_LEFT, "%s", title);
    }
}

/* Cadre : creusé = zone de liste (filet gravé + contour noir) ; en relief = plaque */
void ui_frame(Ui *u, int x, int y, int w, int h, int sunken, uint32_t face)
{
    if (ui_theme == THEME_PIXEL) {                     /* contour noir de 2 points ; creusé : ombre intérieure en haut */
        ui_rect(u, x, y, w, h, 0, PT_BLACK);
        ui_rect(u, x + 2, y + 2, w - 4, h - 4, 0, face);
        ui_rect(u, x + 2, y + 2, w - 4, 2, 0, sunken ? PT_MID : PT_LIGHT);
        return;
    }
    if (ui_theme == THEME_ORIGINAL) {                  /* champ des écrans de 1994 : biseau orangé de 2 points, coins ronds */
        if (face == 0xFFFFFFFFu) face = ui_tc(TC_WELL);
        uint32_t a = sunken ? PT_SHADOW : PT_LIGHT, b = sunken ? PT_LIGHT : PT_SHADOW;
        int r = w >= 40 && h >= 40 ? 8 : 4;
        ui_rect(u, x, y, w, h, r, b);
        ui_rect(u, x, y, w - 2, h - 2, r, a);
        face_fill_r(u, x + 2, y + 2, w - 4, h - 4, r - 1, face);
        return;
    }
    if (sunken) {
        hline(u, x, y, w - 1, PT_SHADOW); vline(u, x, y + 1, h - 2, PT_SHADOW);
        hline(u, x + 1, y + h - 1, w - 1, PT_LIGHT); vline(u, x + w - 1, y, h - 1, PT_LIGHT);
        box(u, x + 1, y + 1, w - 2, h - 2, PT_BLACK);
        ui_rect(u, x + 2, y + 2, w - 4, h - 4, 0, face);
        return;
    }
    box(u, x, y, w, h, PT_BLACK);
    ui_rect(u, x + 1, y + 1, w - 2, h - 2, 0, face);
    bevel2(u, x + 1, y + 1, w - 2, h - 2, 0);
}

/* Bouton-poussoir : contour noir arrondi, relief blanc / gris ; enfoncé = gris foncé, texte blanc.
   style 0 normal, 1 bouton par défaut (anneau épais), 2 discret (sans cadre), 3 sélectionné (reste enfoncé) */
int ui_button(Ui *u, int x, int y, int w, int h, const char *label, int size, int style)
{
    int hov = ui_hover(u, x, y, w, h), down = (u->down & 1) && hov;
    int pressed = down || style == 3;
    if (style == 2 && !down) {
        if (label && *label) ui_text(u, x + w / 2, y + (h - size) / 2 - 1, size, FONT_BOLD, COL_TEXT, ALIGN_CENTER, "%s", label);
        ui_block(u, x, y, w, h);
        if (hov && u->pressed) return ui_take(u);
        return 0;
    }
    if (ui_theme == THEME_PIXEL) {
        uint32_t f = pressed ? ui_tc(TC_PRESSED) : style == 1 ? ui_tc(TC_HILITE) : 0xFFFFF7E6u;
        px_button(u, x, y, w, h, f, down, hov);
        int P = h >= 34 ? 3 : 2, dy = down ? P : 0, dark = px_dark(f);
        if (label && *label) {
            if (dark) ui_text(u, x + w / 2 + 1, y + (h - size) / 2 + dy, size, FONT_BOLD, 0x90000000u, ALIGN_CENTER, "%s", label);
            ui_text(u, x + w / 2, y + (h - size) / 2 - 1 + dy, size, FONT_BOLD, dark ? 0xFFFFFFFFu : COL_TEXT, ALIGN_CENTER, "%s", label);
        }
        ui_block(u, x, y, w, h + P);
        if (hov && u->pressed) return ui_take(u);
        return 0;
    }
    if (ui_theme == THEME_WIN31) {                      /* Windows 3.1 : coins coupés, contour noir (double si par défaut), relief de 2 */
        int b = style == 1 ? 2 : 1;
        ui_rect(u, x + 1, y, w - 2, b, 0, PT_BLACK); ui_rect(u, x + 1, y + h - b, w - 2, b, 0, PT_BLACK);
        ui_rect(u, x, y + 1, b, h - 2, 0, PT_BLACK); ui_rect(u, x + w - b, y + 1, b, h - 2, 0, PT_BLACK);
        ui_rect(u, x + b, y + b, w - 2 * b, h - 2 * b, 0, PT_FACE);
        int ix = x + b, iy = y + b, iw = w - 2 * b, ih = h - 2 * b;
        if (!pressed) {
            hline(u, ix, iy, iw - 1, PT_LIGHT); hline(u, ix, iy + 1, iw - 2, PT_LIGHT); vline(u, ix, iy, ih - 1, PT_LIGHT); vline(u, ix + 1, iy, ih - 2, PT_LIGHT);
            hline(u, ix, iy + ih - 1, iw, PT_SHADOW); hline(u, ix + 1, iy + ih - 2, iw - 1, PT_SHADOW); vline(u, ix + iw - 1, iy, ih, PT_SHADOW); vline(u, ix + iw - 2, iy + 1, ih - 1, PT_SHADOW);
        } else { hline(u, ix, iy, iw, PT_SHADOW); vline(u, ix, iy, ih, PT_SHADOW); }
        if (label && *label) ui_text(u, x + w / 2 + pressed, y + (h - size) / 2 - 1 + pressed, size, FONT_BOLD, PT_BLACK, ALIGN_CENTER, "%s", label);
        ui_block(u, x, y, w, h);
        if (hov && u->pressed) return ui_take(u);
        return 0;
    }
    if (ui_theme == THEME_ORIGINAL) {                   /* HPANEL-0 : bouton bleu ciel en relief, sable une fois choisi */
        if (style == 1) ui_rect(u, x - 2, y - 2, w + 4, h + 4, 7, 0xFF0C2C65u);   /* bouton par défaut : anneau fin, marine */
        og_button(u, x, y, w, h, style == 3, down, hov);
        if (label && *label) ui_text(u, x + w / 2 + down, y + (h - size) / 2 - 1 + down, size, FONT_BOLD, style == 3 ? COL_TEXT : 0xFF0C2C65u, ALIGN_CENTER, "%s", label);
        ui_block(u, x, y, w, h);
        if (hov && u->pressed) return ui_take(u);
        return 0;
    }
    if (style == 1) {                                   /* anneau du bouton par défaut */
        ui_rect(u, x - 4, y - 4, w + 8, h + 8, 8, PT_BLACK);
        ui_rect(u, x - 3, y - 3, w + 6, h + 6, 7, PT_MID);
        hline(u, x + 2, y - 3, w - 4, PT_LIGHT);
        hline(u, x + 2, y + h + 2, w - 4, PT_SHADOW);
    }
    ui_rect(u, x, y, w, h, 5, PT_BLACK);
    ui_rect(u, x + 1, y + 1, w - 2, h - 2, 4, pressed ? ui_tc(TC_PRESSED) : PT_FACE);
    if (!pressed) {
        hline(u, x + 3, y + 1, w - 6, PT_LIGHT); vline(u, x + 1, y + 3, h - 6, PT_LIGHT);
        hline(u, x + 2, y + 2, w - 5, 0xFFEEEEEEu); vline(u, x + 2, y + 3, h - 6, 0xFFEEEEEEu);
        hline(u, x + 3, y + h - 2, w - 6, PT_SHADOW); vline(u, x + w - 2, y + 3, h - 6, PT_SHADOW);
        hline(u, x + 3, y + h - 3, w - 6, PT_MID); vline(u, x + w - 3, y + 3, h - 6, PT_MID);
    } else {
        hline(u, x + 3, y + 1, w - 6, PT_DARK); vline(u, x + 1, y + 3, h - 6, PT_DARK);
        hline(u, x + 3, y + h - 2, w - 6, PT_SHADOW); vline(u, x + w - 2, y + 3, h - 6, PT_SHADOW);
    }
    if (label && *label)
        ui_text(u, x + w / 2, y + (h - size) / 2 - 1, size, FONT_BOLD, pressed ? PT_LIGHT : COL_TEXT, ALIGN_CENTER, "%s", label);
    ui_block(u, x, y, w, h);
    if (hov && u->pressed) return ui_take(u);
    return 0;
}

/* Bouton biseauté (barres d'outils Mac OS 8) : coins droits, relief épais */
int ui_bevel_button(Ui *u, int x, int y, int w, int h, const char *label, int size, int on)
{
    int hov = ui_hover(u, x, y, w, h), down = (u->down & 1) && hov;
    int in = on || down;
    if (ui_theme == THEME_PIXEL) {
        uint32_t f = in ? ui_tc(TC_PRESSED) : 0xFFFFF7E6u;
        ui_rect(u, x, y, w, h, 0, PT_BLACK);
        ui_rect(u, x + 2, y + 2, w - 4, h - 4, 0, f);
        if (!in) { ui_rect(u, x + 2, y + h - 4, w - 4, 2, 0, PT_MID); ui_rect(u, x + 4, y + 3, w - 8, 2, 0, 0xFFFFFFFFu); }
        else ui_rect(u, x + 2, y + 2, w - 4, 2, 0, shade_col(f, 7));
        if (hov && !in) ui_rect(u, x + 2, y + 2, w - 4, h - 4, 0, 0x30FFFFFFu);
        if (label && *label) ui_text(u, x + w / 2, y + (h - size) / 2 - 1 + in, size, FONT_BOLD, COL_TEXT, ALIGN_CENTER, "%s", label);
        ui_block(u, x, y, w, h);
        if (hov && u->pressed) return ui_take(u);
        return 0;
    }
    if (ui_theme == THEME_ORIGINAL) {
        og_button(u, x, y, w, h, in, down, hov);
        if (label && *label) ui_text(u, x + w / 2 + down, y + (h - size) / 2 - 1 + down, size, FONT_BOLD, in ? COL_TEXT : 0xFF0C2C65u, ALIGN_CENTER, "%s", label);
        ui_block(u, x, y, w, h);
        if (hov && u->pressed) return ui_take(u);
        return 0;
    }
    box(u, x, y, w, h, ui_theme == THEME_WIN31 ? PT_BLACK : PT_DARK);
    ui_rect(u, x + 1, y + 1, w - 2, h - 2, ui_theme == THEME_ORIGINAL ? 2 : 0,
            in ? (ui_theme == THEME_PLATINUM ? 0xFF999999u : ui_tc(TC_PRESSED)) : PT_FACE);
    bevel2(u, x + 1, y + 1, w - 2, h - 2, in);
    if (label && *label)
        ui_text(u, x + w / 2 + in, y + (h - size) / 2 - 1 + in, size, FONT_BOLD, in && ui_theme == THEME_PLATINUM ? PT_LIGHT : COL_TEXT, ALIGN_CENTER, "%s", label);
    ui_block(u, x, y, w, h);
    if (hov && u->pressed) return ui_take(u);
    return 0;
}

int ui_menu_title(Ui *u, int x, int y, int w, int h, const char *label, int on)
{
    int hov = ui_hover(u, x, y, w, h), down = (u->down & 1) && hov;
    uint32_t hl = ui_theme == THEME_ORIGINAL ? ui_tc(TC_PRESSED) : PT_HILITE;   /* Origine : titre ouvert en sable */
    if (hl == ui_tc(TC_MENUBAR))                       /* barre rouge (Pixel) : titre ouvert en rouge plus sombre */
        hl = 0xFF000000u | ((hl >> 16 & 255) * 6 / 10) << 16 | ((hl >> 8 & 255) * 6 / 10) << 8 | (hl & 255) * 6 / 10;
    if ((on || down) && ui_theme == THEME_ORIGINAL) {   /* Origine : pastille sable granuleuse, coins arrondis */
        ui_rect(u, x + 1, y + 2, w - 2, h - 3, 5, PT_SHADOW);
        face_fill_r(u, x + 2, y + 3, w - 4, h - 5, 4, PT_FACE);
    } else if (on || down) ui_rect(u, x, y, w, h, 0, hl);
    ui_text(u, x + w / 2, y + (h - 15) / 2 - 1, 15, FONT_BOLD, on || down ? (ui_theme == THEME_ORIGINAL ? COL_TEXT : 0xFFFFFFFFu) : ui_menubar_ink(), ALIGN_CENTER, "%s", label);
    ui_block(u, x, y, w, h);
    if (hov && u->pressed) return ui_take(u);
    return 0;
}

uint32_t ui_tab_face;                                   /* fond du panneau sous les onglets (0 : face du thème) */

int ui_tab(Ui *u, int x, int y, int w, int h, const char *label, int size, int selected)
{
    int hov = ui_hover(u, x, y, w, h);
    int yy = selected ? y : y + 3, hh = selected ? h + 1 : h - 3;
    if (ui_theme == THEME_PIXEL) {
        /* le bas de l'onglet est le haut du panneau (cadre de 2 points, dessiné AVANT les onglets) : l'onglet choisi
           prend le fond du panneau et efface son bord ; les autres restent derrière, posés sur le bord */
        uint32_t face = ui_tab_face ? ui_tab_face : ui_tc(TC_FACE);
        if (selected) {
            ui_rect(u, x + 2, y, w - 4, 2, 0, PT_BLACK);
            ui_rect(u, x, y + 2, 2, h, 0, PT_BLACK); ui_rect(u, x + w - 2, y + 2, 2, h, 0, PT_BLACK);
            ui_rect(u, x + 2, y + 2, w - 4, h + 2, 0, face);
            ui_rect(u, x + 2, y + 2, w - 4, 3, 0, ui_tc(TC_PRESSED));   /* liseré de couleur */
            ui_text(u, x + w / 2, y + 4 + (h - 4 - size) / 2, size, FONT_BOLD, COL_TEXT, ALIGN_CENTER, "%s", label);
        } else {
            int ty = y + 4;
            uint32_t f = hov ? lift_col(PT_MID, 2) : PT_MID;
            ui_rect(u, x + 4, ty, w - 8, 2, 0, PT_BLACK);
            ui_rect(u, x + 2, ty + 2, 2, y + h - ty - 2, 0, PT_BLACK); ui_rect(u, x + w - 4, ty + 2, 2, y + h - ty - 2, 0, PT_BLACK);
            ui_rect(u, x + 4, ty + 2, w - 8, y + h - ty - 2, 0, f);
            ui_text(u, x + w / 2, ty + (y + h - ty - size) / 2, size, FONT_BOLD, 0xFF5A5040u, ALIGN_CENTER, "%s", label);
        }
        ui_block(u, x, y, w, h);
        if (hov && u->pressed) return ui_take(u);
        return 0;
    }
    (void)yy; (void)hh;
    if (ui_theme == THEME_ORIGINAL) {
        /* Origine : l'onglet choisi est un morceau du panneau (bord orangé arrondi en haut, fond sable) qui
           recouvre le bord du panneau ; les autres sont des boutons bleus de 1994 posés sur le bord */
        uint32_t face = ui_tab_face ? ui_tab_face : ui_tc(TC_FACE);
        int sunk = face == 0xFFFFFFFFu;                    /* panneau creusé (liste) : bord haut orangé ; en relief : clair */
        if (sunk) face = ui_tc(TC_WELL);
        if (selected) {
            uint32_t a = sunk ? PT_SHADOW : PT_LIGHT, b = sunk ? PT_LIGHT : PT_SHADOW;
            ui_rect(u, x, y, w, h + 2, 6, b);                                     /* côté droit */
            ui_rect(u, x, y, w - 2, h + 2, 6, a);                                 /* haut et côté gauche */
            face_fill_r(u, x + 2, y + 2, w - 4, h + 2, 4, face);
            ui_rect(u, x + 2, y + h - 2, w - 4, 4, 0, face);                   /* le bord du panneau s'efface */
            ui_text(u, x + w / 2, y + (h - size) / 2 + 1, size, FONT_BOLD, COL_TEXT, ALIGN_CENTER, "%s", label);
        } else {
            og_button(u, x + 2, y + 4, w - 4, h - 4, 0, 0, hov);
            ui_text(u, x + w / 2, y + 4 + (h - 4 - size) / 2 - 1, size, FONT_BOLD, 0xFF0C2C65u, ALIGN_CENTER, "%s", label);
        }
        ui_block(u, x, y, w, h);
        if (hov && u->pressed) return ui_take(u);
        return 0;
    }
    /* même principe que Pixel : le panneau (dessiné avant) commence en y + h ; l'onglet choisi prend son fond et
       recouvre son bord (2 points), les autres restent en retrait, posés sur le bord ; coins du haut seuls arrondis */
    int r = ui_theme == THEME_WIN31 ? 0 : 4;
    uint32_t face = ui_tab_face ? ui_tab_face : ui_tc(TC_FACE);
    uint32_t off = ui_theme == THEME_ORIGINAL ? PT_MID : ui_theme == THEME_WIN31 ? 0xFFB4B4B4u : 0xFFD0D0D0u;
    if (selected) {
        ui_rect(u, x, y, w, h, r, PT_BLACK);
        ui_rect(u, x, y + h - r - 1, w, r + 3, 0, PT_BLACK);                 /* bas carré, côtés jusque sous le bord */
        ui_rect(u, x + 1, y + 1, w - 2, h - 1, r > 0 ? r - 1 : 0, face);
        ui_rect(u, x + 1, y + h - r - 1, w - 2, r + 4, 0, face);               /* le bord du panneau s'efface */
        hline(u, x + 1 + r / 2, y + 1, w - 2 - r, PT_LIGHT); vline(u, x + 1, y + 1 + r / 2, h + 2 - r / 2, PT_LIGHT);
        if (ui_theme == THEME_ORIGINAL) ui_rect(u, x + 2, y + 1, w - 4, 2, 0, ui_tc(TC_PRESSED));   /* liseré */
        ui_text(u, x + w / 2, y + (h - size) / 2 + 1, size, FONT_BOLD, COL_TEXT, ALIGN_CENTER, "%s", label);
    } else {
        int ty = y + 3, th = h - 3;
        uint32_t f = hov ? lift_col(off, 3) : off;
        ui_rect(u, x + 1, ty, w - 2, th, r, PT_BLACK);
        ui_rect(u, x + 1, y + h - r, w - 2, r, 0, PT_BLACK);
        ui_rect(u, x + 2, ty + 1, w - 4, th - 1, r > 0 ? r - 1 : 0, f);
        ui_rect(u, x + 2, y + h - r, w - 4, r, 0, f);
        hline(u, x + 2 + r / 2, ty + 1, w - 4 - r, lift_col(f, 2));
        ui_text(u, x + w / 2, ty + (th - size) / 2, size, FONT_BOLD, 0xFF505050u, ALIGN_CENTER, "%s", label);
    }
    ui_block(u, x, y, w, h);
    if (hov && u->pressed) return ui_take(u);
    return 0;
}

/* rayures de barre de titre (un filet blanc, un filet gris, un point d'écart) */
static void stripes(Ui *u, int x, int y, int w, int h)
{
    for (int k = 0; k + 2 <= h; k += 2) { hline(u, x, y + k, w, PT_LIGHT); hline(u, x, y + k + 1, w, 0xFFA5A5A5u); }
}

/* petite case de barre de titre (fermeture, repli) */
static int title_box(Ui *u, int x, int y, int s, int kind)
{
    int hov = ui_hover(u, x - 2, y - 2, s + 4, s + 4), down = hov && (u->down & 1);
    ui_rect(u, x - 3, y - 2, s + 6, s + 4, 0, PT_FACE);
    box(u, x, y, s, s, PT_BLACK);
    ui_rect(u, x + 1, y + 1, s - 2, s - 2, 0, down ? 0xFF888888u : PT_FACE);
    bevel2(u, x + 1, y + 1, s - 2, s - 2, down);
    if (kind == 1) { hline(u, x + 3, y + s / 2 - 1, s - 6, PT_BLACK); hline(u, x + 3, y + s / 2, s - 6, PT_BLACK); }   /* repli */
    return hov && u->pressed;
}

int ui_window_platinum(Ui *u, int x, int y, int w, int h, const char *title, int *close, int *shade, int active)
{
    return ui_window_accent(u, x, y, w, h, title, close, shade, active, 0);
}

/* Variante à couleur d'accent : rayures du titre teintées quand la fenêtre est au premier plan, liseré coloré
   sous la barre de titre et pastille à gauche du titre (couleur 0 : Platinum d'origine) */
static uint32_t mix(uint32_t a, uint32_t b, int t)        /* t / 256 de b */
{
    uint32_t r = (((a >> 16) & 255) * (256 - t) + ((b >> 16) & 255) * t) >> 8;
    uint32_t g = (((a >> 8) & 255) * (256 - t) + ((b >> 8) & 255) * t) >> 8;
    uint32_t bl = ((a & 255) * (256 - t) + (b & 255) * t) >> 8;
    return 0xFF000000u | r << 16 | g << 8 | bl;
}

int ui_window_accent(Ui *u, int x, int y, int w, int h, const char *title, int *close, int *shade, int active, uint32_t accent)
{
    ui_layer(u);
    int sh = shade && *shade, H = sh ? UI_TITLE_H + 2 : h;
    if (ui_theme == THEME_PIXEL) {
        enum { P = 3 };
        ui_px_box(u, x + P, y + 2 * P, w, H, P, 0x50000000u);                    /* ombre en blocs */
        ui_px_box(u, x, y, w, H, P, PT_BLACK);
        ui_px_box(u, x + P, y + P, w - 2 * P, H - 2 * P, P, PT_FACE);
        uint32_t tc = active ? (accent ? accent : ui_tc(TC_TITLE)) : 0xFF7C8396u;
        int bh = UI_TITLE_H - 4;
        ui_px_box(u, x + P, y + P, w - 2 * P, bh, P, tc);
        ui_rect(u, x + P, y + P + bh - 2 * P, w - 2 * P, 2 * P, 0, tc);          /* bas de la barre : angles droits */
        ui_rect(u, x + 3 * P, y + 2 * P, w - 6 * P, P, 0, lift_col(tc, 2));     /* reflet */
        ui_rect(u, x + P, y + bh, w - 2 * P, P, 0, shade_col(tc, 7));           /* tranche */
        if (!sh) ui_rect(u, x + P, y + P + bh, w - 2 * P, P, 0, PT_BLACK);
        int dark = px_dark(tc);
        ui_text(u, x + w / 2 + 1, y + P + (bh - 16) / 2, 16, FONT_BOLD, dark ? 0x90000000u : 0x40FFFFFFu, ALIGN_CENTER, "%s", title);
        ui_text(u, x + w / 2, y + P + (bh - 16) / 2 - 1, 16, FONT_BOLD, dark ? 0xFFFFFFFFu : COL_TEXT, ALIGN_CENTER, "%s", title);
        int cs = bh - 4 * P; if (cs < 12) cs = 12;
        int cy = y + P + (bh - P - cs) / 2, hit = 0;
        if (close) {
            int bx = x + 3 * P, hv = ui_hover(u, bx - 2, cy - 2, cs + 4, cs + 4); hit |= hv;
            ui_rect(u, bx, cy, cs, cs, 0, PT_BLACK);
            ui_rect(u, bx + 2, cy + 2, cs - 4, cs - 4, 0, hv ? 0xFFFFF7E6u : shade_col(tc, 6));
            for (int k = 0; k + 8 < cs; k += 2) {                                  /* croix en gros pixels */
                ui_rect(u, bx + 4 + k, cy + 4 + k, 2, 2, 0, hv ? PT_BLACK : 0xFFFFFFFFu);
                ui_rect(u, bx + cs - 6 - k, cy + 4 + k, 2, 2, 0, hv ? PT_BLACK : 0xFFFFFFFFu);
            }
            if (hv && u->pressed) { *close = 1; ui_take(u); }
        }
        if (shade) {
            int bx = x + w - 3 * P - cs, hv = ui_hover(u, bx - 2, cy - 2, cs + 4, cs + 4); hit |= hv;
            ui_rect(u, bx, cy, cs, cs, 0, PT_BLACK);
            ui_rect(u, bx + 2, cy + 2, cs - 4, cs - 4, 0, hv ? 0xFFFFF7E6u : shade_col(tc, 6));
            triangle(u, bx + cs / 2, cy + cs / 2, 4, *shade ? 2 : 0, hv ? PT_BLACK : 0xFFFFFFFFu);
            if (hv && u->pressed) { *shade = !*shade; ui_take(u); }
        }
        ui_block(u, x, y, w + P, H + 2 * P);
        return ui_hover(u, x, y, w, UI_TITLE_H) && !hit;
    }
    if (ui_theme == THEME_ORIGINAL) {                          /* panneau de 1994 : coins ronds, biseau orangé épais */
        enum { R = 12 };
        ui_rect(u, x + 3, y + 4, w, H, R, 0x50000000u);
        ui_rect(u, x, y, w, H, R, PT_BLACK);
        ui_rect(u, x + 1, y + 1, w - 2, H - 2, R - 1, PT_SHADOW);
        ui_rect(u, x + 1, y + 1, w - 5, H - 5, R - 1, PT_LIGHT);
        face_fill_r(u, x + 4, y + 4, w - 8, H - 8, R - 3, PT_FACE);
    } else {
    ui_rect(u, x + 2, y + H, w, 2, 0, 0x60000000u);              /* ombre portée d'un point, nette */
    ui_rect(u, x + w, y + 2, 2, H - 2, 0, 0x60000000u);
    box(u, x, y, w, H, PT_BLACK);
    face_fill(u, x + 1, y + 1, w - 2, H - 2, PT_FACE);
    hline(u, x + 1, y + 1, w - 2, PT_LIGHT); vline(u, x + 1, y + 2, H - 3, PT_LIGHT);
    hline(u, x + 2, y + H - 2, w - 3, PT_SHADOW); vline(u, x + w - 2, y + 2, H - 3, PT_SHADOW);
    }
    int ty = y + 7, th = UI_TITLE_H - 13;
    if (ui_theme != THEME_PLATINUM) {                          /* Windows 3.1 / origine : barre de titre pleine */
        int win = ui_theme == THEME_WIN31;
        if (win) { box(u, x + 3, y + 3, w - 6, H - 6, PT_BLACK); }
        int bx0 = x + (win ? 4 : 6), by0 = y + (win ? 4 : 5), bw = w - (win ? 8 : 12), bh = UI_TITLE_H - (win ? 5 : 6);
        uint32_t tc = active ? ui_tc(TC_TITLE) : (win ? 0xFFFFFFFFu : PT_MID);
        if (!win) og_button(u, bx0, by0, bw, bh, !active, 0, 0);   /* Origine : bandeau bleu des panneaux de 1994 */
        else ui_rect(u, bx0, by0, bw, bh, 0, tc);
        if (accent) ui_rect(u, bx0 + (win ? 30 : 34), by0 + bh / 2 - 4, 8, 8, 4, accent);
        ui_text(u, x + w / 2, y + (UI_TITLE_H - 16) / 2, 16, FONT_BOLD, active ? ui_tc(TC_TITLETEXT) : PT_BLACK, ALIGN_CENTER, "%s", title);
        int cs = 15, cy = by0 + (bh - cs) / 2, hit = 0;
        if (close) {                                           /* case de menu système (Win) / croix (origine) */
            int hv = ui_hover(u, bx0, by0, cs + 6, bh); hit |= hv;
            if (win) { ui_rect(u, bx0 + 2, cy, cs, cs, 0, PT_FACE); box(u, bx0 + 2, cy, cs, cs, PT_BLACK); ui_rect(u, bx0 + 5, cy + cs / 2 - 1, cs - 6, 3, 0, PT_LIGHT); box(u, bx0 + 5, cy + cs / 2 - 1, cs - 6, 3, PT_BLACK); }
            else {                                             /* croix rouge des écrans de 1994, sur une case sable */
                og_button(u, bx0 + 4, cy, cs, cs, 1, 0, hv);
                for (int k = 0; k < cs - 8; k++) {
                    ui_rect(u, bx0 + 8 + k, cy + 4 + k, 2, 2, 0, 0xFFB61010u);
                    ui_rect(u, bx0 + cs - 2 - k, cy + 4 + k, 2, 2, 0, 0xFFB61010u);
                }
            }
            if (hv && u->pressed) { *close = 1; ui_take(u); }
        }
        if (shade) {                                           /* flèche de réduction */
            int sx = bx0 + bw - cs - 2, hv = ui_hover(u, sx - 2, by0, cs + 4, bh); hit |= hv;
            if (win) { ui_rect(u, sx, cy, cs, cs, 0, PT_FACE); box(u, sx, cy, cs, cs, PT_BLACK); triangle(u, sx + cs / 2, cy + cs / 2, 5, *shade ? 2 : 0, PT_BLACK); }
            else { og_button(u, sx - 2, cy, cs, cs, 1, 0, hv); triangle(u, sx - 2 + cs / 2, cy + cs / 2, 4, *shade ? 2 : 0, 0xFFB61010u); }
            if (hv && u->pressed) { *shade = !*shade; ui_take(u); }
        }
        if (!sh && win) hline(u, x + 2, y + UI_TITLE_H, w - 4, PT_BLACK);
        ui_block(u, x, y, w + 2, H + 2);
        return ui_hover(u, x, y, w, UI_TITLE_H) && !hit;
    }
    if (active && !accent) stripes(u, x + 5, ty, w - 10, th);
    else if (active) {
        uint32_t lt = mix(PT_LIGHT, accent, 70), dk = mix(0xFFA5A5A5u, accent, 150);
        for (int k = 0; k + 2 <= th; k += 2) { hline(u, x + 5, ty + k, w - 10, lt); hline(u, x + 5, ty + k + 1, w - 10, dk); }
    }
    int lw = ui_text_width(u, title, 16, FONT_BOLD) + 24 + (accent ? 22 : 0);
    if (lw > w - 110) lw = w - 110;
    ui_rect(u, x + (w - lw) / 2, ty - 1, lw, th + 2, 0, PT_FACE);
    if (accent) {                                              /* pastille de couleur devant le titre */
        int tw = ui_text_width(u, title, 16, FONT_BOLD), dx = x + w / 2 - tw / 2 - 14, dy = y + UI_TITLE_H / 2 - 5;
        ui_rect(u, dx - 1, dy - 1, 10, 10, 5, PT_BLACK);
        ui_rect(u, dx, dy, 8, 8, 4, active ? accent : mix(accent, PT_FACE, 140));
    }
    ui_text(u, x + w / 2, y + (UI_TITLE_H - 16) / 2 - 1, 16, FONT_BOLD, active ? COL_TEXT : PT_SHADOW, ALIGN_CENTER, "%s", title);
    int cs = 13, cy = y + (UI_TITLE_H - cs) / 2, on = 0;
    if (close) { on |= ui_hover(u, x + 9, cy - 2, cs + 4, cs + 4); if (title_box(u, x + 11, cy, cs, 0)) { *close = 1; ui_take(u); } }
    if (shade) { on |= ui_hover(u, x + w - cs - 13, cy - 2, cs + 4, cs + 4); if (title_box(u, x + w - cs - 11, cy, cs, 1)) { *shade = !*shade; ui_take(u); } }
    if (!sh) { hline(u, x + 2, y + UI_TITLE_H, w - 4, PT_SHADOW); hline(u, x + 2, y + UI_TITLE_H + 1, w - 4, PT_LIGHT); }
    if (accent) ui_rect(u, x + 2, y + (sh ? H - 4 : UI_TITLE_H + 2), w - 4, 2, 0, active ? accent : mix(accent, PT_FACE, 140));
    ui_block(u, x, y, w + 2, H + 2);
    return ui_hover(u, x, y, w, UI_TITLE_H) && !on;
}

int ui_window_chrome(Ui *u, int x, int y, int w, int h, const char *title, int *close)
{
    return ui_window_platinum(u, x, y, w, h, title, close, NULL, 1);
}

int ui_palette(Ui *u, int x, int y, int w, int h, const char *title)
{
    ui_layer(u);
    if (ui_theme == THEME_PIXEL) {
        int th = 18;
        ui_px_box(u, x + 2, y + 4, w, h, 2, 0x50000000u);
        ui_px_box(u, x, y, w, h, 2, PT_BLACK);
        ui_px_box(u, x + 2, y + 2, w - 4, h - 4, 2, PT_FACE);
        ui_px_box(u, x + 2, y + 2, w - 4, th - 2, 2, ui_tc(TC_TITLE));
        ui_rect(u, x + 2, y + th, w - 4, 2, 0, PT_BLACK);
        if (title && *title) ui_text(u, x + w / 2, y + 3, 12, FONT_BOLD, ui_tc(TC_TITLETEXT), ALIGN_CENTER, "%s", title);
        ui_block(u, x, y, w, h);
        return th + 2;
    }
    box(u, x, y, w, h, PT_BLACK);
    face_fill(u, x + 1, y + 1, w - 2, h - 2, PT_FACE);
    hline(u, x + 1, y + 1, w - 2, PT_LIGHT); vline(u, x + 1, y + 2, h - 3, PT_LIGHT);
    int th = 16;
    if (ui_theme != THEME_PLATINUM) {
        if (ui_theme == THEME_ORIGINAL) og_button(u, x + 2, y + 2, w - 4, th - 1, 0, 0, 0);
        else ui_rect(u, x + 2, y + 2, w - 4, th - 2, 0, ui_tc(TC_TITLE));
        if (title && *title) ui_text(u, x + w / 2, y + 2, 12, FONT_BOLD, ui_tc(TC_TITLETEXT), ALIGN_CENTER, "%s", title);
        hline(u, x + 1, y + th, w - 2, PT_SHADOW); hline(u, x + 1, y + th + 1, w - 2, PT_LIGHT);
        ui_block(u, x, y, w, h);
        return th + 2;
    }
    stripes(u, x + 4, y + 4, w - 8, th - 6);
    if (title && *title) {
        int lw = ui_text_width(u, title, 12, FONT_BOLD) + 16;
        ui_rect(u, x + (w - lw) / 2, y + 2, lw, th - 2, 0, PT_FACE);
        ui_text(u, x + w / 2, y + 2, 12, FONT_BOLD, COL_TEXT, ALIGN_CENTER, "%s", title);
    }
    hline(u, x + 1, y + th, w - 2, PT_SHADOW); hline(u, x + 1, y + th + 1, w - 2, PT_LIGHT);
    ui_block(u, x, y, w, h);
    return th + 2;
}

void ui_progress(Ui *u, int x, int y, int w, int h, int pct, uint32_t fill)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    hline(u, x, y, w - 1, PT_SHADOW); vline(u, x, y + 1, h - 2, PT_SHADOW);
    hline(u, x + 1, y + h - 1, w - 1, PT_LIGHT); vline(u, x + w - 1, y, h - 1, PT_LIGHT);
    box(u, x + 1, y + 1, w - 2, h - 2, PT_BLACK);
    int iw = w - 4, fw = iw * pct / 100;
    ui_rect(u, x + 2, y + 2, iw, h - 4, 0, 0xFFEEEEEEu);
    hline(u, x + 2, y + 2, iw, PT_MID);
    if (fw > 0) {
        uint32_t lt = 0xFF000000u, dk = 0xFF000000u;
        for (int k = 0; k < 24; k += 8) { int c = (fill >> k) & 255; lt |= (uint32_t)(c + (255 - c) / 2) << k; dk |= (uint32_t)(c / 2) << k; }
        ui_rect(u, x + 2, y + 2, fw, h - 4, 0, fill);
        hline(u, x + 2, y + 2, fw, lt); hline(u, x + 2, y + 3, fw, lt);
        hline(u, x + 2, y + h - 3, fw, dk); vline(u, x + 1 + fw, y + 2, h - 4, dk);
    }
}

void ui_balloon(Ui *u, int x, int y, int w, int h, int tail_x)
{
    for (int k = 0; k < 9; k++) {                               /* pointe de la bulle, vers le haut */
        hline(u, tail_x - k / 2 - 1, y - 9 + k, k / 2 * 2 + 2, PT_BLACK);
        if (k > 1) hline(u, tail_x - k / 2, y - 9 + k, k / 2 * 2, 0xFFFFFFCCu);
    }
    ui_rect(u, x + 2, y + 2, w, h, 9, 0x50000000u);
    ui_rect(u, x, y, w, h, 9, PT_BLACK);
    ui_rect(u, x + 1, y + 1, w - 2, h - 2, 8, 0xFFFFFFCCu);
    hline(u, tail_x - 4, y + 1, 8, 0xFFFFFFCCu);
    ui_block(u, x, y, w, h);
}

/* Barre de défilement horizontale Platinum : flèches, rail creusé, curseur lavande à stries */
int ui_hscroll(Ui *u, int x, int y, int w, int pos, int max, int page)
{
    int h = 16, og = ui_theme == THEME_ORIGINAL;
    if (max < 0) max = 0;
    if (og) { ui_rect(u, x, y, w, h, 4, PT_SHADOW); ui_rect(u, x + 2, y + 2, w - 4, h - 4, 3, ui_tc(TC_WELL)); }   /* rail : champ sable */
    else {
    box(u, x, y, w, h, PT_BLACK);
    ui_rect(u, x + 1, y + 1, w - 2, h - 2, 0, 0xFFBBBBBBu);
    hline(u, x + 1, y + 1, w - 2, PT_SHADOW); vline(u, x + 1, y + 2, h - 3, PT_SHADOW);
    }
    for (int side = 0; side < 2; side++) {                      /* flèches */
        int bx = side ? x + w - h : x;
        int hov = ui_hover(u, bx, y, h, h), down = hov && (u->down & 1);
        if (og) og_button(u, bx, y, h, h, 0, down, hov);
        else {
        box(u, bx, y, h, h, PT_BLACK);
        ui_rect(u, bx + 1, y + 1, h - 2, h - 2, 0, down ? 0xFF999999u : PT_FACE);
        bevel2(u, bx + 1, y + 1, h - 2, h - 2, down);
        }
        triangle(u, bx + h / 2, y + h / 2, 4, side ? 1 : 3, og ? (max > 0 ? 0xFFB61010u : 0xFF3C79D7u) : max > 0 ? PT_BLACK : PT_SHADOW);
        if (down && max > 0) pos += side ? 8 : -8;              /* défilement continu tant qu'on appuie */
    }
    int track = w - 2 * h, tw = max > 0 ? track * page / (page + max) : track;
    if (tw < 24) tw = 24;
    if (max > 0) {
        if (u->sb_drag == 1) { if (u->down & 1) pos = (u->mx - u->sb_grab - x - h) * max / (track - tw > 0 ? track - tw : 1); else u->sb_drag = 0; }
        if (pos < 0) pos = 0;
        if (pos > max) pos = max;
        int tx = x + h + (track - tw) * pos / max;
        if (ui_hover(u, tx, y, tw, h) && u->pressed) { u->sb_drag = 1; u->sb_grab = u->mx - tx; }
        else if (ui_hover(u, x + h, y, track, h) && u->pressed) pos += u->mx < tx ? -page : page;
        if (pos < 0) pos = 0;
        if (pos > max) pos = max;
        tx = x + h + (track - tw) * pos / max;
        if (og) og_button(u, tx, y, tw, h, 0, u->sb_drag == 1, 0);   /* curseur : bouton bleu */
        else {
        box(u, tx, y, tw, h, PT_BLACK);
        ui_rect(u, tx + 1, y + 1, tw - 2, h - 2, 0, 0xFFCCCCFFu);
        bevel2(u, tx + 1, y + 1, tw - 2, h - 2, 0);
        for (int k = -2; k <= 2; k += 2) { vline(u, tx + tw / 2 + k, y + 4, h - 8, 0xFF666699u); vline(u, tx + tw / 2 + k + 1, y + 4, h - 8, PT_LIGHT); }
        }
    } else pos = 0;
    ui_block(u, x, y, w, h);
    return pos;
}

int ui_add_image(Ui *u, ImageRGBA img)
{
    if (u->nimages >= UI_MAX_IMAGES) return -1;
    u->images[u->nimages] = img;
    u->images_dirty++;
    return u->nimages++;
}

/* ---- police bitmap de secours (5x7, majuscules, chiffres, ponctuation) ---- */
static const char *G = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.,:;!?-+/()%'<>=_#&*\"";
static const uint8_t F[][7] = {
 {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},{30,17,17,17,17,17,30},
 {31,16,16,30,16,16,31},{31,16,16,30,16,16,16},{14,17,16,23,17,17,15},{17,17,17,31,17,17,17},
 {14,4,4,4,4,4,14},{7,2,2,2,2,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
 {17,27,21,21,17,17,17},{17,17,25,21,19,17,17},{14,17,17,17,17,17,14},{30,17,17,30,16,16,16},
 {14,17,17,17,21,18,13},{30,17,17,30,20,18,17},{15,16,16,14,1,1,30},{31,4,4,4,4,4,4},
 {17,17,17,17,17,17,14},{17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
 {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
 {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},{31,2,4,2,1,17,14},
 {2,6,10,18,31,2,2},{31,16,30,1,1,17,14},{6,8,16,30,17,17,14},{31,1,2,4,8,8,8},
 {14,17,17,14,17,17,14},{14,17,17,15,1,2,12},
 {0,0,0,0,0,12,12},{0,0,0,0,12,4,8},{0,12,12,0,12,12,0},{0,12,12,0,12,4,8},{4,4,4,4,4,0,4},
 {14,17,1,2,4,0,4},{0,0,0,31,0,0,0},{0,4,4,31,4,4,0},{1,1,2,4,8,16,16},{2,4,8,8,8,4,2},
 {8,4,2,2,2,4,8},{24,25,2,4,8,19,3},{4,4,8,0,0,0,0},{2,4,8,16,8,4,2},{8,4,2,1,2,4,8},
 {0,0,31,0,31,0,0},{0,0,0,0,0,0,31},{10,31,10,10,31,10,0},{12,18,20,8,21,18,13},{0,21,14,31,14,21,0},
 {10,10,0,0,0,0,0},
};

/* Décode l'UTF-8 et ramène les lettres accentuées à leur lettre de base */
static int next_char(const char **s)
{
    const unsigned char *p = (const unsigned char *)*s;
    unsigned u;
    if (*p < 0x80) { u = *p; *s += 1; }
    else if ((*p & 0xE0) == 0xC0 && p[1]) { u = (unsigned)(*p & 31) << 6 | (p[1] & 63); *s += 2; }
    else if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) { u = (unsigned)(*p & 15) << 12 | (unsigned)(p[1] & 63) << 6 | (p[2] & 63); *s += 3; }
    else { *s += 1; return '?'; }
    if (u == 0xA0) u = ' ';
    else if (u == 0xB7) u = '.';
    else if (u == 0xD7) u = 'X';
    else if (u == 0x2014 || u == 0x2013 || u == 0x2212) u = '-';
    else if (u >= 0xC0 && u <= 0xFF) {
        static const char *base = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo/ouuuuypy";
        u = (unsigned char)base[u - 0xC0];
    }
    if (u >= 'a' && u <= 'z') u -= 32;
    return u < 128 ? (int)u : '?';
}

int ui_bitmap_measure(void *ctx, const char *s, int size, int font)
{
    (void)ctx; (void)font;
    int px = size / 8 > 0 ? size / 8 : 1, n = 0;
    while (*s) { next_char(&s); n++; }
    return n * 6 * px;
}

void ui_bitmap_text(const char *s, int x, int y, int size, void (*plot)(void *, int, int, int, int), void *ctx)
{
    int px = size / 8 > 0 ? size / 8 : 1;
    y += (size - 7 * px) / 2;
    while (*s) {
        int ch = next_char(&s);
        const char *g = ch == ' ' ? NULL : strchr(G, ch);
        if (g) {
            const uint8_t *rows = F[g - G];
            for (int j = 0; j < 7; j++)
                for (int i = 0; i < 5; i++)
                    if (rows[j] & (16 >> i)) plot(ctx, x + i * px, y + j * px, px, px);
        }
        x += 6 * px;
    }
}

int ui_textfield(Ui *u, int id, int x, int y, int w, int h, char *buf, int cap, long blink)
{
    int hov = ui_hover(u, x, y, w, h), changed = 0;
    if (u->pressed) { if (hov) u->focus = id; else if (u->focus == id) u->focus = 0; }
    int on = u->focus == id;
    if (on) {
        for (int k = 0; k < u->backspace; k++) {      /* un caractère UTF-8 entier */
            int n = (int)strlen(buf);
            while (n > 0 && ((unsigned char)buf[n - 1] & 0xC0) == 0x80) n--;
            if (n > 0) n--;
            buf[n] = 0; changed = 1;
        }
        for (const char *p = u->typed; *p; p++) {
            int n = (int)strlen(buf);
            unsigned char c = (unsigned char)*p;
            if (c < 0x20) continue;
            int len = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
            if (n + len >= cap) break;
            memcpy(buf + n, p, (size_t)len); buf[n + len] = 0;
            p += len - 1; changed = 1;
        }
    }
    if (ui_theme == THEME_PIXEL) {                     /* contour 2 points (rouge si actif), ombre intérieure */
        ui_rect(u, x, y, w, h, 0, on ? PT_HILITE : PT_BLACK);
        ui_rect(u, x + 2, y + 2, w - 4, h - 4, 0, 0xFFFFFFFFu);
        ui_rect(u, x + 2, y + 2, w - 4, 2, 0, PT_MID);
    } else {
    hline(u, x, y, w - 1, PT_SHADOW); vline(u, x, y + 1, h - 2, PT_SHADOW);
    hline(u, x + 1, y + h - 1, w - 1, PT_LIGHT); vline(u, x + w - 1, y, h - 1, PT_LIGHT);
    box(u, x + 1, y + 1, w - 2, h - 2, on ? PT_HILITE : PT_BLACK);
    ui_rect(u, x + 2, y + 2, w - 4, h - 4, 0, 0xFFFFFFFFu);
    }
    int size = h >= 30 ? 16 : 14;
    ui_text(u, x + 8, y + (h - size) / 2 - 1, size, FONT_REGULAR, PT_BLACK, ALIGN_LEFT, "%s", buf);
    if (on && (blink / 30) % 2 == 0) {
        int cx = x + 9 + ui_text_width(u, buf, size, FONT_REGULAR);
        if (cx > x + w - 6) cx = x + w - 6;
        vline(u, cx, y + 5, h - 10, PT_BLACK);
    }
    ui_block(u, x, y, w, h);
    return changed;
}

/* ===================================================================== curseur */
static int slider_drag;                                  /* id du curseur tenu à la souris (0 : aucun) */
int ui_slider(Ui *u, int id, int x, int y, int w, int h, int *val, int lo, int hi, int step, uint32_t fill)
{
    if (hi < lo) hi = lo;
    if (step < 1) step = 1;
    int v = *val < lo ? lo : *val > hi ? hi : *val, old = *val;
    int kw = h >= 22 ? 14 : 12, tx = x + kw / 2, tw = w - kw;     /* piste utile (centre du bouton) */
    int hov = ui_hover(u, x, y - 2, w, h + 4);
    if (hov && u->pressed && hi > lo) { slider_drag = id; ui_take(u); }
    if (slider_drag == id && !(u->down & 1)) slider_drag = 0;
    if (slider_drag == id && hi > lo) {
        int nv = lo + (int)((long long)(u->mx - tx) * (hi - lo) / (tw > 0 ? tw : 1));
        nv = lo + (nv - lo + step / 2) / step * step;
        if (u->mx >= tx + tw) nv = hi;
        v = nv < lo ? lo : nv > hi ? hi : nv;
    } else if (hov && u->wheel && hi > lo) {
        v += (u->wheel > 0 ? 1 : -1) * step; u->wheel = 0;
        v = v < lo ? lo : v > hi ? hi : v;
    }
    int kx = tx + (hi > lo ? (int)((long long)(v - lo) * tw / (hi - lo)) : 0) - kw / 2;
    int ty = y + h / 2 - 4;
    if (ui_theme == THEME_PIXEL) {
        ui_rect(u, x, ty, w, 9, 0, PT_BLACK);
        ui_rect(u, x + 2, ty + 2, w - 4, 5, 0, PT_MID);
        if (kx + kw / 2 > x + 2) ui_rect(u, x + 2, ty + 2, kx + kw / 2 - x - 2, 5, 0, fill);
        ui_rect(u, x + 2, ty + 2, w - 4, 1, 0, 0x30000000u);
        ui_px_box(u, kx, y, kw, h, 2, PT_BLACK);
        ui_px_box(u, kx + 2, y + 2, kw - 4, h - 4, 1, slider_drag == id || hov ? 0xFFFFFFFFu : 0xFFFFF7E6u);
        ui_rect(u, kx + kw / 2 - 1, y + 5, 2, h - 10, 0, PT_SHADOW);
    } else {
        ui_rect(u, x, ty + 1, w, 7, 3, PT_SHADOW);
        ui_rect(u, x + 1, ty + 2, w - 2, 5, 2, 0xFFEEEEEEu);
        if (kx + kw / 2 > x + 1) ui_rect(u, x + 1, ty + 2, kx + kw / 2 - x - 1, 5, 2, fill);
        ui_rect(u, kx, y, kw, h, 3, PT_BLACK);
        ui_rect(u, kx + 1, y + 1, kw - 2, h - 2, 2, PT_FACE);
        ui_rect(u, kx + 2, y + 2, kw - 4, 1, 0, PT_LIGHT);
    }
    ui_block(u, x, y - 2, w, h + 4);
    *val = v;
    return v != old;
}
