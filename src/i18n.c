#include "i18n.h"
#include <string.h>

int tr_lang = TR_FR;                    /* le code est écrit en français : rien à traduire par défaut (tests) */

typedef struct { const char *s[TR__COUNT]; } TrRow;   /* fr, en, de, it, es */
static const TrRow TR[] = {
#include "i18n_table.inc"
};
#define NROW ((int)(sizeof TR / sizeof TR[0]))
#define HSZ 4096
static short hidx[HSZ];
static int built;

static unsigned hash(const char *s) { unsigned x = 2166136261u; while (*s) x = (x ^ (unsigned char)*s++) * 16777619u; return x; }

const char *T(const char *s)
{
    if (!s || !*s || tr_lang == TR_FR || tr_lang < 0 || tr_lang >= TR__COUNT) return s;
    if (!built) {
        for (int k = 0; k < HSZ; k++) hidx[k] = -1;
        for (int i = 0; i < NROW; i++) {
            unsigned k = hash(TR[i].s[0]) & (HSZ - 1);
            while (hidx[k] >= 0) k = (k + 1) & (HSZ - 1);
            hidx[k] = (short)i;
        }
        built = 1;
    }
    for (unsigned k = hash(s) & (HSZ - 1); hidx[k] >= 0; k = (k + 1) & (HSZ - 1))
        if (!strcmp(TR[hidx[k]].s[0], s)) { const char *r = TR[hidx[k]].s[tr_lang + 1]; return r && *r ? r : s; }
    return s;
}

const char *tr_lang_name(int lang)
{
    static const char *N[TR__COUNT] = { "English", "Deutsch", "Italiano", "Español", "Français" };
    return lang >= 0 && lang < TR__COUNT ? N[lang] : "?";
}
