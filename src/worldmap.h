#ifndef OTP_WORLDMAP_H
#define OTP_WORLDMAP_H
#include "assets.h"
/* Carte du monde du remake (dessinée par le programme) */
int  worldmap_image(ImageRGBA *out, int w, int h);
void worldmap_project(double lon, double lat, int w, int h, double *x, double *y);
int  worldmap_country_pos(int name, double *lon, double *lat);
#endif
