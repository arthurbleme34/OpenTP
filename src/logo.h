/* OpenTP - logo du menu d'accueil, dessiné par le programme */
#ifndef OTP_LOGO_H
#define OTP_LOGO_H
#include <stdint.h>
#include "assets.h"

/* image RGBA (fond transparent) de largeur w ; la hauteur suit le dessin. 0 si tout va bien. */
int otp_logo(ImageRGBA *out, int w);

#endif
