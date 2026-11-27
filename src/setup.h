/* OpenPark - premier lancement : où sont les fichiers de Theme Park ?
   Comme CorsixTH, rien n'est fourni : le joueur montre le dossier de sa copie du jeu (GOG, CD…).
   Ce module ne dépend que de l'interface (ui.h) : testable sans fenêtre. */
#ifndef OTP_SETUP_H
#define OTP_SETUP_H
#include "ui.h"

#define SETUP_PATH 1024
#define SETUP_MAXDIR 512

/* Vérifie un dossier DATA : MPALETTE.DAT dedans, MAIN.EXE dans le dossier parent */
int  setup_data_ok(const char *datadir);
/* Cherche le dossier DATA à partir d'un dossier choisi (le dossier du jeu, GAME, DATA lui-même…) ;
   renvoie 1 et le chemin absolu dans out */
int  setup_find_data(const char *root, char *out, size_t n);
/* Recherche automatique (dossier du programme, dossier courant, installations GOG courantes) */
int  setup_autodetect(const char *basepath, char *out, size_t n);
/* Lit / écrit la clé « donnees= » de reglages.cfg (les autres lignes sont gardées) ;
   lecture : 1 chemin lu, 0 pas de clé, −1 clé vide (le joueur veut rechoisir : pas de recherche automatique) */
int  setup_cfg_read(const char *cfgpath, char *out, size_t n);
void setup_cfg_write(const char *cfgpath, const char *datadir);
/* Langue du système (code « fr », « en »…) → TR_xx */
int  setup_lang_from_locale(const char *code);

typedef struct {
    char path[SETUP_PATH];             /* dossier affiché ("" sous Windows : la liste des lecteurs) */
    char names[SETUP_MAXDIR][128]; int n;
    int scroll, listed;
    char found[SETUP_PATH];            /* dossier DATA trouvé à partir de path ("" : rien) */
    int quit;                          /* le joueur a choisi Quitter */
    long frame;
} SetupState;

void setup_init(SetupState *s, const char *start);
void setup_goto(SetupState *s, const char *path);   /* aussi pour un dossier (ou un fichier) glissé sur la fenêtre */
/* Une image de l'écran ; renvoie 1 quand le joueur a validé un dossier (chemin DATA dans s->found) */
int  setup_frame(SetupState *s, Ui *u);
#endif
