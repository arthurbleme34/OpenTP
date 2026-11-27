/* Langues : celles des fichiers LANGn-0.DAT du jeu (0 anglais, 1 allemand, 2 italien, 3 espagnol, 4 français).
   Les textes propres au remake sont écrits en français dans le code ; T() rend leur traduction dans la langue
   choisie (table i18n_table.inc), ou le texte tel quel s'il n'y figure pas. */
#ifndef OTP_I18N_H
#define OTP_I18N_H
enum { TR_EN, TR_DE, TR_IT, TR_ES, TR_FR, TR__COUNT };
extern int tr_lang;
#if defined(__GNUC__) || defined(__clang__)
__attribute__((format_arg(1)))
#endif
const char *T(const char *fr);
const char *tr_lang_name(int lang);   /* nom de la langue, écrit dans cette langue */
#endif
