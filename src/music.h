/* Musique d'OpenTP : morceaux HMP (archives DATA/MUSIC0-*.DAT + .TAB), séquenceur, et deux
   sorties au choix :
     - FM : synthèse façon OPL (AdLib / Sound Blaster) avec les instruments DATA/INST.BNK et DRUM.BNK
            (variante MUSIC0-0, celle du pilote FM du jeu) ;
     - MIDI : synthé General MIDI du système (Mac : AudioToolbox), variante MUSIC0-2.
   Aucune donnée du jeu n'est copiée dans le projet : tout est lu à l'exécution. */
#ifndef OTP_MUSIC_H
#define OTP_MUSIC_H
#include <stdint.h>

enum { MUSIC_OFF = 0, MUSIC_FM = 1, MUSIC_MIDI = 2 };

typedef struct Music Music;

/* Familles de sons (remake, Options > Son) : chacune a son volume en % (100 = niveau d'origine) */
enum { MUSIC_CAT_RIDE = 0,      /* musique des attractions (0x1B837 : le morceau de l'attraction à l'écran) */
       MUSIC_CAT_EVENT = 1,     /* autres musiques : ouverture, négociation, films, fin d'année… */
       MUSIC_CAT_SFX = 2,       /* bruitages du parc (attractions, visiteurs, employés, constructions) */
       MUSIC_CAT_AMB = 3,       /* ambiance : bruitages en boucle (foule, boucles des films) */
       MUSIC_CAT_UI = 4,        /* interface : clics des boutons */
       MUSIC_NCAT = 5 };
void   music_set_cat_gain(Music *m, int cat, int pct);   /* 0..200 % */
int    music_cat_gain(const Music *m, int cat);
void   music_play_cat(Music *m, int song, int cat);      /* music_play = famille « événements » */
void   music_sfx_cat(Music *m, int id, int once, int cat);   /* music_sfx = famille « bruitages » */
void   music_sfx_at(Music *m, int id, int once, int pan, int att);   /* bruitage placé : pan −127..127, att 0..256 */
void   music_render_stereo(Music *m, int16_t *lr, int n, int rate);  /* n paires gauche / droite */

/* Sortie MIDI externe (synthé du système) : envoi d'un message court */
typedef void (*MidiSink)(void *ctx, uint8_t status, uint8_t d1, uint8_t d2);

Music *music_new(const char *datadir);
void   music_free(Music *m);
void   music_set_mode(Music *m, int mode);
void   music_set_volume(Music *m, int v);          /* 0x800AB : volume de la musique 0..127 (touches [ et ]) */
int    music_volume(const Music *m);         /* MUSIC_OFF / MUSIC_FM / MUSIC_MIDI */
int    music_mode(const Music *m);
void   music_set_midi_sink(Music *m, MidiSink sink, void *ctx);   /* NULL : pas de synthé système */
int    music_has_midi(const Music *m);

/* 0x80A20 : jouer le morceau n (1 = RIDE1.HMP…) ; 0x80990 : arrêter ; 0x80E40 : tempo (100 = normal) */
void   music_play(Music *m, int song);
void   music_stop(Music *m);
void   music_floppy(Music *m, int ms);   /* bruit de lecteur de disquette (synthétisé) pendant ms millisecondes */
void   music_tempo(Music *m, int tempo);
/* 0x66BA0 / 0x66D18 : vibrato de hauteur d'une attraction usée (1) ou normal (0) */
void   music_worn(Music *m, int worn);
int    music_song(const Music *m);
int    music_laps(const Music *m);   /* fins de morceau depuis music_play (1 sans musique) */

/* Bruitages SNDS0-1 (22 050 Hz, 8 bits non signés ; fiche = nom[18], décalage +0x12, longueur +0x1A,
   dont 16 octets d'en-tête retirés par le jeu) :
   - music_sfx(id, 0) = 0x80C80 : joue toujours ; music_sfx(id, 1) = 0x80FE0 : pas si déjà en cours ;
   - music_sfx_loop = 0x805A4 : en boucle, monte vers le volume vol (0-127) ; vol 0 = 0x80350 (arrêt) ;
   - music_sfx_stop_all = 0x80DC0. */
void   music_sfx(Music *m, int id, int once);
void   music_sfx_loop_open(Music *m, int id, int vol);   /* 0x80568 : départ à mi-volume, fondu montant seulement */
void   music_sfx_loop(Music *m, int id, int vol);
void   music_sfx_stop_all(Music *m);
void   music_sfx_stop(Music *m, int id);             /* INTRO.EXE, ordre T : arrête ce bruitage */
/* Jeu de fichiers : 0 = MUSIC0-* / SNDS0-1 (le jeu), 1 = MUSIC1-* / SNDS1-1 (l'intro, ordres B / E de INTRO.EXE) */
void   music_set_bank(Music *m, int bank);
int    music_bank(const Music *m);
void   music_sfx_enable(Music *m, int on);
int    music_sfx_enabled(const Music *m);
void   music_sfx_set_gain(Music *m, int pct);   /* remake : volume des bruitages, 0..200 % (100 = plein niveau d'origine) */
int    music_sfx_gain(const Music *m);

/* Avance le séquenceur de ms millisecondes (appelé à chaque image, fil principal) */
void   music_update(Music *m, int ms);
/* Synthèse FM : remplit n échantillons mono 16 bits (fil audio) */
void   music_render(Music *m, int16_t *out, int n, int rate);
/* Verrou entre fil principal et fil audio (fourni par la plateforme, facultatif) */
void   music_set_lock(Music *m, void (*lock)(void *), void (*unlock)(void *), void *ctx);

#endif
