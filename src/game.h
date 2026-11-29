/* OpenTP - état du jeu, indépendant de la plateforme */
#ifndef OTP_GAME_H
#define OTP_GAME_H
#include "assets.h"
#include "exe.h"
#include "lang.h"
#include "ui.h"
#include "sim.h"
#include "cutscene.h"

/* vue du parc, en pixels du jeu d'origine (affichée x2) : la moitié de la taille de l'interface */
extern int world_w, world_h, world_zoom;
#define WORLD_W world_w
#define WORLD_H world_h
#define MAX_DEFS 80
#define TOP_H 52             /* barre du haut (coordonnées interface) */
#define BOTTOM_H 176         /* panneau de construction */
#define BUILD_MIN_H 26       /* panneau de construction replié : la barre de titre seule */

enum { K_LEFT, K_RIGHT, K_UP, K_DOWN, K_TAB, K_PGUP, K_PGDN, K_ENTER, K_ESC, K_SPACE,
       K_1, K_2, K_3, K_4, K_P, K_F, K_O, K_F1, K_F2, K_F3, K_F4, K_F5, K_F6, K_F7, K_PLUS, K_MINUS, K_R,
       K_F8, K_HOME, K_END, K_SLASH, K_M, K_N, K_S, K_L, K_B, K_T, K_C, K_Z, K_LBR, K_RBR, K_8, K_H, K_F9, K__COUNT };

enum { SCREEN_MENU, SCREEN_GAME, SCREEN_SETUP, SCREEN_WORLD };
/* Éléments du menu de construction */
enum { ITEM_RIDE, ITEM_SHOP, ITEM_PATH, ITEM_QUEUE, ITEM_TREE, ITEM_TOILET, ITEM_STAFF, ITEM_LOOP, ITEM_FENCE, ITEM_LAKE, ITEM_ONEWAY };
enum { TOOL_NONE, TOOL_ITEM, TOOL_DOOR, TOOL_BULLDOZE, TOOL_SIGN, TOOL_TRACK };
enum { CAT_RIDES, CAT_SHOPS, CAT_PATHS, CAT_STAFF, CAT_BULLDOZE, CAT__COUNT };
enum { WIN_NONE, WIN_PARK, WIN_FIN, WIN_RESEARCH, WIN_THOUGHTS, WIN_STOCK, WIN_GRAPH, WIN_ORDERS, WIN_LISTS, WIN_MAP };   /* 8 : conseiller (à part) */

typedef struct {
    int kind, model, cat;
    int cost, anim;
    int image, name_lang;                /* name_lang : texte LANG du nom (−1 : nom écrit par le remake) */
    char name[48];
} ItemDef;

typedef struct {
    const char *datadir;
    int data_forget;              /* Options : redemander le dossier du jeu au prochain lancement */
    Palette pal;
    SpriteSet mreq, hpanel;              /* MREQ-0 (0xD3B54) et HPANEL-0 pour l'affichage Legacy */
    int lg_gsel, lg_gscale;              /* graphiques d'origine : séries affichées (0xBA0C9) et échelle (0xD77A3) */
    SpriteSet blk, spr, pointer, font;   /* font = MFONT-0 (0xD3B64), facultative */
    int font_ok;
    int adv_img, bub_img[3], face_img[3], adv_bubble;   /* conseiller : MREQ-0 n° 20 ; bulle HPANEL-0 n° 81-83 ; visages n° 26-28 ; durée d'affichage de la bulle */
    AnimSet anim;
    Lang lang;
    ExeObject exe;
    Rules rules;
    World w;
    Sim sim;

    ItemDef defs[MAX_DEFS];
    int ndefs;
    int thought_img[2][32];            /* icônes des bulles de la légende des pensées */

    int screen, paused, speed, quit;
    int no_news_popup;
    int rclick_destroy;
    int ui_zoom;                         /* taille de l'interface en % (Options), 100 à 200 */
    int lang_id;                         /* langue (TR_EN… TR_FR) : fichier LANGn-0.DAT et textes du remake */
    int dem_obj;            /* écran 0x4A : démolition à confirmer (0x205D7 → 0x78B7E), attraction ou boutique */     /* clic droit sur le parc : 0 = annuler l'outil / déplacer la vue (remake), 1 = démolir (1994) ; Legacy : toujours 1 */
    int legacy, theme, opt_open;
    int hp_img[84], legacy_sel;
    int mreq_img[260];                 /* MREQ-0 en images (boutons et fond des écrans d'origine) */
    int lg_save, lg_newk, lg_newm, lg_staffcyc;                         /* valeur gardée pour « annuler » (code 4) */
    int lg_selobj, lg_tick, lg_click_t, lg_click_o;   /* Legacy : objet choisi (0xD6678), défilement du nom (0xD6636), double clic */
    int lg_obj, lg_row, lg_top, lg_sort, lg_camx, lg_camy, lg_back;   /* écrans d'origine : objet affiché, ligne choisie, haut de liste, tri (1..3), caméra sauvée, écran de retour */
    int lg_scr, lg_cur;                /* écran d'achat d'origine ouvert (1 attractions, 2 boutiques, 3 personnel, 4 décor) et article courant */
    int mf_img[2][48]; uint32_t mf_col[2];   /* glyphes MFONT-0 en images, par couleur */        /* HPANEL-0 en images ; icône Legacy choisie (entrée 4..13 de 0xB93C3, −1 aucune) */       /* interface : 0 OpenTP (thème Platinum / Windows 3.1 / origine), 1 Legacy (jeu de 1994) */                 /* option : pas de fenêtre d'annonce (seulement l'icône clignotante, comme l'original) */
    int menu_open, window, selected;   /* fenêtres ; selected = objet affiché dans la fiche */
    int cat, tool, tool_def, scroll;
    int track_ride, track_model;
    int winx[20], winy[20], winset[20], drag_win, drag_dx, drag_dy;
    int winshade[20], top_win;
    int graph_kind, graph_scale, order_q[8];
    int lg_tool, pince, pince_state; int32_t pince_clk;
    int send_staff, slots_mode, rn_enter;   /* mécanicien à envoyer (outil 0x15) ; fenêtre des sauvegardes : 1 sauver, 2 charger */   /* outil d'origine 0x13 (pince) / 0x15 (envoyer) ; employé tenu, son état (B+0x5D2) */
    /* fenêtres multiples : ouvertes, ordre d'empilement (dernier = devant), celle sous la souris */
    int open[20], zord[20], nz, owner_win, winw[20], winh[20];
    int title_click_id; long title_click_frame; int prev_selected;
    int ride_details;
    int graph_mask, fin_tab;      /* séries superposées des graphiques ; onglet de la fenêtre Finances */             /* fiche d'attraction : statistiques dépliées (bouton 0x0E) */
    int aw_seen;                  /* dernière année de récompenses affichée */
    /* fin de partie (0x5C7D1) : 1 faillite, 2 rachat d'un concurrent ; alerte de faillite (état 100) */
    Cutscene cut; int cut_kind, cut_img, cut_wait; long cut_t; int bk_shown;
    struct Movie *mv; int mv_kind, mv_ride, mv_loop, mv_scr, mv_si, mv_acc, mv_arg0;   /* films FLC (0x5C04F) */
    int in_n, in_wait; int16_t in_fr[256]; uint8_t in_op[256]; int32_t in_arg[256];   /* intro : script lu dans INTRO.EXE (0x40710) */
    /* météo (affichage 0x47606 / 0x47A27) : palette de la vue (assombrie par l'orage), flocons, éclairs */
    struct {                  /* feux d'artifice (0x6D4B7..0x6E7B2) : particules en 16.16, perspective par z */
        int32_t x[1001], y[1001], z[1001], vy[1001], life[1001];
        int16_t vx[1001], vz[1001]; uint16_t fl[1001];
        int n, active; uint16_t seed; int on;
    } fw;
    Palette vpal; int16_t snow[1600][4]; int nsnow; uint32_t wrng; int fl_count, fl_target, fl_phase, last_weather;
    /* vente du parc aux enchères (0x7C36D / 0x7B73E) et parc suivant */
    int auc_on, auc_confirm, auc_bidder, auc_left, auc_last, auc_done;
    long auc_price, auc_paid;
    int restart;                  /* game_new depuis RECOMMENCER (ordre 0x3A) */
    long carry;                   /* argent de départ du parc suivant (0xD6718), −1 : aucun */
    unsigned char owned[32]; int nparks;   /* 0xD66F8 (pays possédés), 0xD671C */
    char adv_hist[12][240]; int adv_hday[12], adv_hmon[12], adv_hn, adv_unread, adv_open; float ticker;   /* conseiller */          /* fenêtre repliée (Windowshade) ; fenêtre au premier plan (rayures) */   /* fenêtres déplaçables */                    /* station dont on pose le circuit (outil 8 / 9 de 0x149A4) */
    int16_t sign_target;           /* cible du panneau en cours de pose (0xD4704) */
    struct Music *music;           /* musique (music.h) ; NULL sans son */
    int lg_svga;                         /* Legacy, touche R (0x140AF) : vue du parc en 640 × 436 points (SVGA, 0xDE5F6 = 8) au lieu de 320 × 218 × 2 */
    int lg_adv_off;                      /* menu OPTIONS > CONSEILLER décoché (0xD778D) */
    const Palette *ptr_pal;              /* palette de l'écran plein cadre pour le pointeur (NULL : celle du jeu) */
    int ye_mute;
    int land_ask, land_asked, land_press;   /* 0x7401C : « racheter votre terrain ? » avant la fin d'année */                         /* fin d'année / enchère : son coupé (0x40D3E) */
    int kmod;                            /* touches de contrôle tenues : 1 Maj, 2 Ctrl, 4 Alt (0x13BF3, octet +0x14) */
    int ospd, spd_acc, spd_flag;         /* 0xD6634 vitesse d'origine (−n : 1 tic / n images, n ≥ 0 : n + 1 tics), compteur 0xD7766 ; coche du menu VITESSE (0..3) */
    int quit_ask;
    int bus_ask;
    int bus_manual;
    uint32_t enh;                    /* remake, Options > Améliorations : bits E_* (ignorés en Legacy) */
    int enh_save_months, enh_last_save;   /* sauvegarde automatique : tous les n mois de jeu ; mois de la dernière */
    int heat_mode, heat_menu;        /* statistique coloriée sur le parc (0 aucune) ; menu « Vues » ouvert */
    int hist_n, hist_last; int32_t hist[4][120];   /* historique mensuel : présents, bonheur %, saleté, argent */
    int wm_on;
    int tiny;
    int mouse_out;
    int lgf_quiet;                                 /* formulaire Legacy : sons du parc de fond déjà coupés */
    int boot_t;                                    /* écran DOS au lancement d'une partie Legacy (images restantes) */
    int open_saves;                                /* demande d'ouvrir le dossier des sauvegardes (Finder / Explorateur) */
    char egg[8];                                   /* œuf de Pâques du menu : dernières lettres tapées */
    int demo_on, demo_t, demo_mx, demo_my, fr_idle;   /* démo automatique 0x5B55A / 0x5B5D0 (0xD7760, 0xD787C, 0xD6606) */                       /* la souris a quitté la fenêtre (pas de défilement au bord) */
    int edge_t;                          /* 0xB14E9 : début du séjour au bord de l'écran (images), −1 = hors bord */
    int np_age, np_sex;                  /* formulaire d'origine : ÂGE 0xD66F3, SEXE 0xD66F4 */                            /* Maj + T : « rendre tout petit » (0xD7762) */                           /* touche M : carte du monde 0x560D2 pendant la partie */                      /* réglage « bus : manuel » (0xD7763 = 0), copié dans Sim.autobus_off */                         /* écran 0x54 : amélioration du bus (0x78CEF), après un double-clic sur l'arrêt */
    long dbl_frame; int dbl_tx, dbl_ty;  /* double-clic sur la vue (0xDE5A0) */                        /* Alt + Échap : « VOULEZ-VOUS VRAIMENT QUITTER ? » */
    char mbox[200];                      /* écran 0x56 : boîte de message (0x78F89 sur B+0x1B1) */
    int ptr_force;                       /* pointeur imposé par l'écran de l'image (0 : selon l'outil) */
    int click_snd;                       /* bruit des clics de l'image (BUTTON ; BUTTON2/3/6 selon l'écran d'origine) */
    int music_ride, music_state, atmos_vol;   /* 0xD3AE8 / 0xD6632 : attraction dont on entend la musique */
    int held[K__COUNT];
    int drag, dragx, dragy, painting, lastx, lasty;
    int hover_tx, hover_ty;
    char toast[240]; int toast_timer;
    int build_min;                              /* palette Construction repliée (thème OpenTP, Tab) */
    int has_save, new_diff, new_mode, ng_pick;   /* ng_pick : cartes OpenTP / Legacy de « Nouvelle partie » */
    /* nouvelle partie : formulaire (LANG groupe 22) et carte du monde */
    char np_name[32], np_nick[32], np_park[40];
    int new_vis, new_rivals, new_force, form_init, new_played;   /* new_played : « Déjà joué ? » 0 oui, 1 non */
    /* didacticiel (0x59C85, 0xBA0F8) : étape (−1 éteint), échéance, argent tenu, disponibilités sauvées,
       surlignages du pas en cours (onglet, vignette, bouton du parc, deux cases du parc) */
    int tut; long tut_t; int32_t tut_money; uint8_t tut_ravail[MAX_RIDE_MODELS], tut_savail[MAX_SHOP_MODELS];
    int tut_tab, tut_card, tut_gate, tut_tx[2], tut_ty[2], tut_nt;
    int map_img, sel_country, hover_country;
    char save_path[512];
    long frame_count;

    Surface8 fb;               /* vue du parc, 8 bits */
    Ui ui;
    uint8_t c_white, c_green, c_red, c_black, c_yellow, c_brown, c_vomit;
} Game;

/* Améliorations (remake, désactivées par défaut, sans effet en Legacy) ; mêmes bits qu'avant pour reglages.cfg */
enum { E_FAST = 1 << 0, E_AUTOSAVE = 1 << 2, E_HEAT = 1 << 6, E_PEEPINFO = 1 << 7, E_QUEUETIME = 1 << 8, E_GRAPHS = 1 << 9,
       E_PANSND = 1 << 15, E_RCLICK = 1 << 16, E_REBUILD = 1 << 17, E_TRAINGO = 1 << 18,
       E_ALL = E_FAST | E_AUTOSAVE | E_HEAT | E_PEEPINFO | E_QUEUETIME | E_GRAPHS | E_PANSND | E_RCLICK | E_REBUILD | E_TRAINGO };
static inline int game_enh(const Game *g, uint32_t bit) { return !g->legacy && (g->enh & bit); }

int  game_init(Game *g, const char *datadir);
void game_demo_rebuilt(Game *g);   /* parc de démonstration reconstruit par le remake (test de non-régression) */
void game_free(Game *g);
void game_set_save_path(Game *g, const char *path);
void game_settings_load(Game *g);   /* après game_set_save_path et l'ouverture du son */
void game_key(Game *g, int key, int down);
/* Une frame : traite l'interface (entrées déjà dans g->ui), fait avancer le jeu, dessine */
void game_frame(Game *g);
void game_lg_vinit(Game *g);
void game_lg_sinit(Game *g);
void game_lg_rinit(Game *g);
void game_lg_stinit(Game *g);
int  game_world_scale(const Game *g);
int  game_pointer(const Game *g);   /* image MPOINTER à afficher (0 : aucune) */
int  game_ui_zoom(const Game *g);
void game_set_lang(Game *g, int id);   /* recharge LANGn-0.DAT et traduit les textes du remake */   /* taille de l'interface en % (100, 125, 150, 175, 200) */
void game_test_qw(Game *g, int k, int *x, int *y, int *n);
void game_test_win(Game *g, int kind);
int  game_test_slot(Game *g, int k, int save);
int  game_test_movie(Game *g, int kind, int idx, int ride);
int  game_test_pince(Game *g, int i, int phase, int x, int y);
void game_resize(Game *g, int w, int h);   /* nouvelle taille de l'interface, en points */
void game_new(Game *g);
int  game_save(Game *g);
int  game_load(Game *g);

/* Pour les tests : pose l'élément de menu `def` en (tx,ty) comme un clic ; renvoie > 0 si posé */
int  game_place(Game *g, int def, int tx, int ty);
int  game_find_def(Game *g, int kind, int model);
void game_tick(Game *g);

void game_adv_text(Game *g, char *out, size_t n);   /* message courant du conseiller, mis en forme */
void win_toggle_pub(Game *g, int w);
#endif
