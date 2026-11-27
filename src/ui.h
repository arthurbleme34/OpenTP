/* OpenPark - interface en mode immédiat.
   Le cœur produit une liste de commandes (rectangles arrondis, textes, images) en
   coordonnées « interface » (UI_W x UI_H) ; chaque frontal les dessine à sa façon
   (SDL + polices TTF, ou rastériseur logiciel pour les tests). */
#ifndef OTP_UI_H
#define OTP_UI_H
#include <stdint.h>
#include "assets.h"

/* taille de l'interface en points : suit la fenêtre (1280 x 800 par défaut, et dans les tests) */
extern int ui_w, ui_h;
#define UI_W ui_w
#define UI_H ui_h
#define UI_REF_W 1280
#define UI_REF_H 800
#define UI_MAX_CMDS 16384   /* marge : à 4096, une liste pleine faisait disparaître les fenêtres dessinées ensuite */
#define UI_MAX_IMAGES 1024

enum { UC_RECT, UC_TEXT, UC_IMAGE, UC_TILE };   /* UC_TILE : image répétée dans le rectangle, à l'échelle size */
enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT };
enum { FONT_REGULAR, FONT_BOLD };

typedef struct {
    uint8_t type, align, font, _pad;
    int16_t x, y, w, h;      /* pour un texte : x,y = point d'ancrage (haut) */
    int16_t radius, size;    /* size = taille de police en pixels interface */
    uint32_t color;          /* 0xAARRGGBB */
    uint32_t color2;         /* rectangle : couleur du bas (dégradé vertical), 0 = uni */
    int image;
    char text[120];
} UiCmd;

/* Mesure de texte fournie par le frontal */
typedef int (*UiMeasureFn)(void *ctx, const char *utf8, int size, int font);

typedef struct {
    UiCmd cmds[UI_MAX_CMDS];
    int ncmds;
    ImageRGBA images[UI_MAX_IMAGES];
    int img_rev[UI_MAX_IMAGES];      /* incrémenté quand les pixels d'une image changent (texture à renvoyer) */
    int nimages;
    int images_dirty;           /* incrémenté quand une image est ajoutée */
    /* entrées de la frame */
    int mx, my, down, pressed, released, rpressed, wheel;
    int hot_blocked;            /* la souris est sur un élément d'interface */
    UiMeasureFn measure; void *measure_ctx;
    int clicks;                 /* boutons cliqués pendant la frame (son 0x80C80(0, 1)) */
    int suppress;               /* contenu d'une fenêtre repliée : rien n'est dessiné ni cliquable */
    int noinput;                /* fenêtre recouverte par une autre sous la souris : dessinée mais pas cliquable */
    int sb_drag, sb_grab;       /* barre de défilement en cours de glissement (identifiant, décalage) */
    char typed[64]; int backspace;   /* texte tapé et effacements de la frame (posés par le frontal) */
    int focus;                  /* champ de saisie actif (identifiant, 0 = aucun) */
    int layer, hit_layer, hit_next;   /* couches (fenêtres, panneaux) : seule la plus haute sous la souris (image d'avant) répond */
} Ui;

void ui_begin(Ui *u);
void ui_rect(Ui *u, int x, int y, int w, int h, int radius, uint32_t color);
void ui_grad(Ui *u, int x, int y, int w, int h, int radius, uint32_t top, uint32_t bottom);
void ui_text(Ui *u, int x, int y, int size, int font, uint32_t color, int align, const char *fmt, ...);
void ui_image(Ui *u, int image, int x, int y, int w, int h);
void ui_tile(Ui *u, int image, int x, int y, int w, int h, int scale);
extern int ui_tex_face, ui_tex_blue;   /* grain bleu : celui du grand panneau de la barre du bas (HPANEL-0 n° 21) */   /* thème Origine : grain de sable des écrans de 1994 (MREQ-0 n° 160), −1 sinon */
/* Image ajustée (proportions conservées) et centrée dans la boîte */
void ui_image_fit(Ui *u, int image, int x, int y, int w, int h);
int  ui_text_width(Ui *u, const char *s, int size, int font);
/* Zone qui capture la souris (le monde ne reçoit pas le clic) */
void ui_block(Ui *u, int x, int y, int w, int h);
int  ui_take(Ui *u);
void ui_layer(Ui *u);      /* début d'une couche : fenêtre, panneau, menu… (dans l'ordre du dessin) */       /* clic pris par un widget : compté (son) et effacé pour le reste de l'image */
int  ui_hover(const Ui *u, int x, int y, int w, int h);
/* Bouton : renvoie 1 si cliqué. style : 0 normal, 1 accentué, 2 discret, 3 sélectionné */
int  ui_button(Ui *u, int x, int y, int w, int h, const char *label, int size, int style);
int  ui_add_image(Ui *u, ImageRGBA img);

/* Mesure approximative (police bitmap) pour les frontaux sans TTF */
int  ui_bitmap_measure(void *ctx, const char *utf8, int size, int font);
/* Rastérise un texte avec la police bitmap intégrée : appelle plot(x,y,w,h) par pixel agrandi */
void ui_bitmap_text(const char *utf8, int x, int y, int size, void (*plot)(void *, int, int, int, int), void *ctx);

/* Thèmes de l'interface OpenPark : 0 Platinum (Mac OS 8/9), 1 Windows 3.1, 2 style d'origine
   (boutons bleu ciel / orangé de HPANEL-0), 3 Pixel (coins en escalier, contours noirs, comme l'écran d'accueil). Les couleurs de base suivent le thème courant. */
enum { THEME_PLATINUM, THEME_WIN31, THEME_ORIGINAL, THEME_PIXEL, THEME__COUNT };
enum { TC_FACE, TC_LIGHT, TC_MID, TC_SHADOW, TC_DARK, TC_BLACK, TC_HILITE, TC_TEXT, TC_WELL, TC_TITLE, TC_TITLETEXT,
       TC_DESK, TC_MENUBAR, TC_PRESSED, TC_MUTED, TC__COUNT };
extern int ui_theme;
uint32_t ui_tc(int k);
#define COL_PANEL      ui_tc(TC_FACE)
#define COL_PANEL2     ui_tc(TC_FACE)
#define COL_LINE       ui_tc(TC_SHADOW)
uint32_t ui_menubar_ink(void);
#define COL_TEXT       ui_tc(TC_TEXT)
#define COL_MUTED      ui_tc(TC_MUTED)
#define COL_ACCENT     0xFF3333CCu   /* bleu de sélection */
#define COL_ACCENT2    0xFF006B6Bu
#define COL_GOOD       0xFF00731Fu
#define COL_BAD        0xFFB40000u
#define COL_GOLD       0xFF6B4E00u
#define PL_LIGHT       ui_tc(TC_LIGHT)
#define PL_SHADOW      ui_tc(TC_SHADOW)
#define PL_DARK        ui_tc(TC_DARK)
#define PL_BLACK       ui_tc(TC_BLACK)
#define PL_WELL        ui_tc(TC_WELL)    /* fond creusé (listes, vignettes) */
#define PL_HILITE      0xFFCCCCFFu   /* surlignage Platinum */

/* Relief Platinum : 0 en relief, 1 creusé */
/* Rectangle « pixel art » : coins en escalier de deux marches de p points */
void ui_px_box(Ui *u, int x, int y, int w, int h, int p, uint32_t c);
void ui_bevel(Ui *u, int x, int y, int w, int h, int sunken, uint32_t face);
/* Cadre noir + relief */
void ui_frame(Ui *u, int x, int y, int w, int h, int sunken, uint32_t face);
/* --- Platinum (Mac OS 8/9) --- */
/* Fenêtre : case de fermeture à gauche, cases zoom / repli à droite ; renvoie 1 si la souris est sur la barre (glisser).
   shade (facultatif) : bascule quand on clique la case de repli ou double-clique la barre ; active : rayures ou non */
int  ui_window_platinum(Ui *u, int x, int y, int w, int h, const char *title, int *close, int *shade, int active);
int  ui_window_accent(Ui *u, int x, int y, int w, int h, const char *title, int *close, int *shade, int active, uint32_t accent);
/* Palette (fenêtre utilitaire à barre de titre fine) */
int  ui_palette(Ui *u, int x, int y, int w, int h, const char *title);
/* Bouton biseauté carré (barres d'outils) : renvoie 1 si cliqué ; on = enfoncé */
int  ui_bevel_button(Ui *u, int x, int y, int w, int h, const char *label, int size, int on);
/* Titre de menu de la barre des menus : renvoie 1 si cliqué ; on = surligné (inversé) */
int  ui_menu_title(Ui *u, int x, int y, int w, int h, const char *label, int on);
/* Barre de progression Platinum (pourcentage 0-100) */
void ui_progress(Ui *u, int x, int y, int w, int h, int pct, uint32_t fill);
/* Cadre gravé (groupe) avec titre facultatif */
void ui_group(Ui *u, int x, int y, int w, int h, const char *title);
/* Filet gravé horizontal */
void ui_etched_line(Ui *u, int x, int y, int w);
/* Bulle d'aide (Balloon Help) */
void ui_balloon(Ui *u, int x, int y, int w, int h, int tail_x);
/* Barre de défilement horizontale ; renvoie la nouvelle position (0..max) */
int  ui_hscroll(Ui *u, int x, int y, int w, int pos, int max, int page);
/* Champ de saisie Platinum (cadre creusé blanc, curseur clignotant) ; id ≠ 0 ; renvoie 1 si le texte a changé */
int  ui_textfield(Ui *u, int id, int x, int y, int w, int h, char *buf, int cap, long blink);
/* Fenêtre Platinum : barre de titre rayée, case de fermeture à gauche. Renvoie 1 si la souris est
   sur la barre de titre (hors case de fermeture) ; *close = 1 si la case est cliquée. */
#define UI_TITLE_H 30
int  ui_window_chrome(Ui *u, int x, int y, int w, int h, const char *title, int *close);
/* Onglet Platinum (barre des catégories) */
int  ui_tab(Ui *u, int x, int y, int w, int h, const char *label, int size, int selected);
extern uint32_t ui_tab_face;   /* fond du panneau sous les onglets (0 : face du thème) ; le panneau se dessine avant */
/* Curseur horizontal : *val entre lo et hi, par pas de step (hi est toujours atteignable). Glisser, cliquer sur la
   piste ou tourner la molette au-dessus. id unique par curseur (glisser). Renvoie 1 si la valeur a changé. */
int  ui_slider(Ui *u, int id, int x, int y, int w, int h, int *val, int lo, int hi, int step, uint32_t fill);

#endif
