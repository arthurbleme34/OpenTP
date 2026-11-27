/* Carte du monde du remake : dessinée ici, de zéro (pas l'image du jeu d'origine).
   Continents en polygones simplifiés (longitude, latitude), projection équirectangulaire,
   rendu « pixel » : océan dégradé à graticule, terres teintées selon la latitude, côtes soulignées. */
#include "worldmap.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define LAT_TOP 84.0
#define LAT_BOT (-72.0)

typedef struct { const float *p; int n; int kind; } Poly;   /* kind : 0 terre, 1 glace, 2 eau */

static const float NAM[] = { -166,68, -156,71, -141,70, -128,70, -117,69, -105,68, -96,70, -88,69, -82,70, -80,63,
    -76,62, -70,61, -64,60, -61,56, -56,52, -60,48, -65,45, -70,43, -70,41, -74,40, -76,37, -76,35, -81,31,
    -80,26, -82,27, -84,30, -89,30, -94,29, -97,26, -97,22, -94,18, -91,19, -87,21, -88,16, -84,15, -83,10,
    -79,9, -77,8, -80,7, -84,9, -86,12, -91,14, -96,16, -105,20, -106,23, -110,24, -112,29, -114,31, -117,32,
    -121,35, -124,40, -124,46, -124,49, -130,55, -135,58, -140,60, -147,61, -152,59, -158,57, -163,55,
    -158,58, -162,60, -165,62, -163,64 };
static const float HUDSON[] = { -94,61, -88,64, -81,63, -78,60, -79,53, -83,55, -90,57, -95,59 };
static const float BAFFIN[] = { -80,73, -68,70, -62,66, -72,62, -78,65 };
static const float VICTORIA[] = { -118,72, -102,73, -102,69, -115,69 };
static const float ELLES[] = { -92,80, -62,83, -75,77, -88,76 };
static const float CUBA[] = { -85,22, -78,23, -74,20, -78,20 };
static const float HISP[] = { -74,20, -69,19.5, -69,18, -74,18 };
static const float SAM[] = { -78,8, -72,12, -64,10, -60,8, -52,5, -50,0, -44,-2, -35,-5, -35,-9, -39,-14, -40,-21,
    -45,-23, -49,-27, -53,-34, -58,-35, -57,-38, -62,-39, -65,-42, -65,-47, -68,-50, -69,-53, -68,-55,
    -72,-54, -75,-50, -74,-44, -73,-38, -71,-30, -70,-18, -76,-14, -80,-6, -81,-3, -80,1, -77,4 };
static const float AFR[] = { -17,21, -16,28, -10,32, -6,36, 0,36, 10,37, 11,33, 20,31, 25,32, 32,31, 35,28,
    43,12, 51,12, 51,10, 44,0, 40,-5, 40,-15, 35,-22, 33,-27, 27,-34, 20,-35, 17,-29, 12,-17, 13,-8, 9,-1,
    9,4, 5,5, -2,5, -8,4, -13,8, -17,14 };
static const float MADA[] = { 44,-16, 50,-15, 48,-25, 44,-24 };
static const float EURASIA[] = { -9,37, -9,43, -2,44, -5,48, -2,49, 3,51, 8,54, 9,57, 11,56, 13,55, 20,55,
    21,57, 24,60, 30,60, 23,61, 21,63, 25,65, 22,66, 17,62, 19,59, 16,56, 12,56, 10,59, 6,58, 5,62, 10,64,
    14,67, 18,69, 28,71, 40,68, 44,66, 54,69, 60,70, 70,73, 80,73, 90,76, 105,78, 115,74, 130,72, 140,72,
    150,71, 160,70, 170,70, 180,68, 180,65, 178,62, 170,60, 163,56, 160,53, 156,51, 156,57, 150,59, 142,59,
    137,54, 140,48, 135,43, 130,42, 128,38, 126,35, 121,40, 118,38, 121,36, 120,32, 122,30, 119,25, 111,21,
    108,22, 106,18, 109,12, 105,9, 103,10, 100,13, 99,8, 103,1, 100,3, 98,8, 98,16, 94,17, 92,22, 87,22,
    80,15, 77,8, 73,17, 72,21, 67,24, 61,25, 57,26, 56,24, 59,22, 52,17, 45,13, 43,15, 39,21, 35,28, 32,31,
    35,33, 36,36, 30,36, 27,37, 26,40, 23,40, 22,37, 20,40, 19,42, 13,45, 16,41, 18,40, 16,38, 12,42, 9,44,
    5,43, 3,42, 0,39, -5,36 };
static const float BLACK[] = { 28,41, 41,41, 41,44, 37,47, 31,46, 28,43 };
static const float CASPIAN[] = { 47,37, 54,37, 53,42, 52,46, 48,47, 47,43, 49,40 };
static const float GULF[] = { 48,30, 50,27, 56,25, 52,24, 50,26 };
static const float UK[] = { -5,50, 1,51, 2,53, 0,54, -2,56, -2,58, -5,58.5, -6,56, -5,55, -3,54, -4,53, -5,52 };
static const float IRL[] = { -10,52, -6,52, -6,55, -8,55, -10,54 };
static const float ICE[] = { -24,64, -22,66, -16,66.5, -13,65, -15,64, -19,63.5 };
static const float GREEN[] = { -73,78, -60,82, -30,83, -20,81, -18,76, -22,70, -32,68, -40,65, -43,60, -48,61,
    -52,65, -54,69, -58,75, -66,76 };
static const float JAP[] = { 130,31, 132,34, 135,34, 140,35, 141,38, 142,41, 141,43, 145,44, 142,45, 140,42,
    140,39, 137,37, 133,35, 130,33 };
static const float AUS[] = { 114,-22, 114,-34, 118,-35, 124,-33, 131,-31, 135,-35, 138,-34, 140,-38, 146,-39,
    150,-37, 153,-31, 153,-25, 146,-19, 142,-11, 141,-17, 136,-12, 130,-12, 126,-14, 122,-17 };
static const float TAS[] = { 145,-41, 148,-41, 147,-43.5, 145,-43 };
static const float NZN[] = { 172,-34, 178,-37, 176,-41, 174,-41, 174,-37 };
static const float NZS[] = { 172,-41, 174,-42, 171,-45, 167,-46, 168,-44 };
static const float SUMA[] = { 95,5, 98,4, 106,-6, 102,-4 };
static const float BORNEO[] = { 109,1, 116,6, 119,1, 116,-4, 110,-3 };
static const float JAVA[] = { 105,-6, 114,-7, 114,-8.5, 106,-7.5 };
static const float CELEB[] = { 119,1, 125,1, 121,-2, 122,-5, 119,-5 };
static const float GUINEA[] = { 131,-1, 141,-3, 150,-10, 142,-9, 138,-8 };
static const float PHIL[] = { 120,18, 122,18, 126,7, 122,7 };
static const float SRI[] = { 80,10, 82,7, 80,6 };
static const float TAIW[] = { 120,25, 122,25, 121,22 };
static const float SAKH[] = { 142,46, 144,54, 143,54, 142,51 };
static const float SVAL[] = { 11,79, 22,80, 27,78, 16,77 };
static const float NZEM[] = { 52,71, 62,76, 69,77, 56,73 };
static const float ANT[] = { -180,-70, -150,-75, -120,-72, -90,-72, -60,-65, -45,-77, -30,-75, 0,-70, 30,-69,
    60,-67, 90,-66, 120,-66, 150,-68, 180,-70, 180,-90, -180,-90 };

#define P(a, k) { a, (int)(sizeof a / sizeof a[0] / 2), k }
static const Poly POLYS[] = {
    P(NAM, 0), P(HUDSON, 2), P(BAFFIN, 0), P(VICTORIA, 0), P(ELLES, 0), P(CUBA, 0), P(HISP, 0), P(SAM, 0),
    P(AFR, 0), P(MADA, 0), P(EURASIA, 0), P(BLACK, 2), P(CASPIAN, 2), P(GULF, 2), P(UK, 0), P(IRL, 0),
    P(ICE, 0), P(GREEN, 1), P(JAP, 0), P(AUS, 0), P(TAS, 0), P(NZN, 0), P(NZS, 0), P(SUMA, 0), P(BORNEO, 0),
    P(JAVA, 0), P(CELEB, 0), P(GUINEA, 0), P(PHIL, 0), P(SRI, 0), P(TAIW, 0), P(SAKH, 0), P(SVAL, 1),
    P(NZEM, 1), P(ANT, 1),
};

void worldmap_project(double lon, double lat, int w, int h, double *x, double *y)
{
    *x = (lon + 180.0) / 360.0 * w;
    *y = (LAT_TOP - lat) / (LAT_TOP - LAT_BOT) * h;
}

static uint32_t hash2(int x, int y)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
static double vnoise(double x, double y)       /* bruit de valeur lissé, 0..1 */
{
    int ix = (int)floor(x), iy = (int)floor(y);
    double fx = x - ix, fy = y - iy;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    double a = (hash2(ix, iy) & 0xFFFF) / 65535.0, b = (hash2(ix + 1, iy) & 0xFFFF) / 65535.0;
    double c = (hash2(ix, iy + 1) & 0xFFFF) / 65535.0, d = (hash2(ix + 1, iy + 1) & 0xFFFF) / 65535.0;
    return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy;
}
static double fbm(double x, double y) { return vnoise(x, y) * 0.55 + vnoise(x * 2.1, y * 2.1) * 0.3 + vnoise(x * 4.3, y * 4.3) * 0.15; }

static uint32_t mix(uint32_t a, uint32_t b, double t)
{
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    uint32_t r = 0xFF000000u;
    for (int k = 0; k < 24; k += 8) { int ca = (a >> k) & 255, cb = (b >> k) & 255; r |= (uint32_t)(ca + (cb - ca) * t + 0.5) << k; }
    return r;
}

/* remplissage pair-impair d'un polygone dans le masque */
static void fill_poly(uint8_t *mask, int w, int h, const Poly *p, uint8_t val)
{
    double *xs = malloc(sizeof(double) * p->n), *ys = malloc(sizeof(double) * p->n);
    for (int i = 0; i < p->n; i++) worldmap_project(p->p[2 * i], p->p[2 * i + 1], w, h, &xs[i], &ys[i]);
    double cross[256];
    for (int y = 0; y < h; y++) {
        double sy = y + 0.5; int nc = 0;
        for (int i = 0, j = p->n - 1; i < p->n; j = i++) {
            if ((ys[i] > sy) != (ys[j] > sy) && nc < 256)
                cross[nc++] = xs[i] + (sy - ys[i]) * (xs[j] - xs[i]) / (ys[j] - ys[i]);
        }
        for (int a = 1; a < nc; a++) for (int b = a; b > 0 && cross[b] < cross[b - 1]; b--) { double t = cross[b]; cross[b] = cross[b - 1]; cross[b - 1] = t; }
        for (int k = 0; k + 1 < nc; k += 2) {
            int x0 = (int)ceil(cross[k] - 0.5), x1 = (int)floor(cross[k + 1] - 0.5);
            if (x0 < 0) x0 = 0;
            if (x1 >= w) x1 = w - 1;
            for (int x = x0; x <= x1; x++) mask[y * w + x] = val;
        }
    }
    free(xs); free(ys);
}

int worldmap_image(ImageRGBA *out, int w, int h)
{
    uint8_t *m = calloc((size_t)w * h, 1);          /* 0 mer, 1 terre, 2 glace */
    uint32_t *px = malloc(sizeof(uint32_t) * (size_t)w * h);
    if (!m || !px) { free(m); free(px); return -1; }
    for (size_t i = 0; i < sizeof POLYS / sizeof POLYS[0]; i++)
        fill_poly(m, w, h, &POLYS[i], POLYS[i].kind == 2 ? 0 : POLYS[i].kind == 1 ? 2 : 1);
    /* distance à la mer (chanfrein 3-4), pour placer les déserts à l'intérieur des terres */
    int *dist = malloc(sizeof(int) * (size_t)w * h);
    for (int i = 0; i < w * h; i++) dist[i] = m[i] ? 1 << 20 : 0;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        int *d = &dist[y * w + x];
        if (x > 0 && d[-1] + 3 < *d) *d = d[-1] + 3;
        if (y > 0 && d[-w] + 3 < *d) *d = d[-w] + 3;
        if (x > 0 && y > 0 && d[-w - 1] + 4 < *d) *d = d[-w - 1] + 4;
        if (x < w - 1 && y > 0 && d[-w + 1] + 4 < *d) *d = d[-w + 1] + 4;
    }
    for (int y = h - 1; y >= 0; y--) for (int x = w - 1; x >= 0; x--) {
        int *d = &dist[y * w + x];
        if (x < w - 1 && d[1] + 3 < *d) *d = d[1] + 3;
        if (y < h - 1 && d[w] + 3 < *d) *d = d[w] + 3;
        if (x < w - 1 && y < h - 1 && d[w + 1] + 4 < *d) *d = d[w + 1] + 4;
        if (x > 0 && y < h - 1 && d[w - 1] + 4 < *d) *d = d[w - 1] + 4;
    }
    double px_deg = (double)w / 360.0;
    for (int y = 0; y < h; y++) {
        double lat = LAT_TOP - (y + 0.5) / h * (LAT_TOP - LAT_BOT);
        for (int x = 0; x < w; x++) {
            double lon = (x + 0.5) / w * 360.0 - 180.0, n = fbm(lon / 9.0, lat / 9.0);
            uint32_t c;
            int k = m[y * w + x];
            if (k == 0) {
                /* océan : plus profond vers les pôles, reflets légers, une ligne sur deux un peu plus sombre (rendu d'écran) */
                double t = fabs(lat) / 80.0;
                c = mix(0xFF2F78B8u, 0xFF173F78u, t * 0.8 + (n - 0.5) * 0.25);
                if (y % 2) c = mix(c, 0xFF000000u, 0.06);
                /* bord des côtes : eau peu profonde */
                int near = 0;
                for (int dy = -3; dy <= 3 && !near; dy++) for (int dx = -3; dx <= 3 && !near; dx++) {
                    int xx = x + dx, yy = y + dy;
                    if (xx >= 0 && yy >= 0 && xx < w && yy < h && m[yy * w + xx]) near = abs(dx) + abs(dy) <= 3 ? 2 : 1;
                }
                if (near) c = mix(c, 0xFF5AA6D8u, near == 2 ? 0.45 : 0.2);
                /* graticule pointillé, tous les 30° */
                double gl = fmod(lon + 180.0, 30.0), gt = fmod(lat + 90.0, 30.0);
                if (((gl < 360.0 / w) || (gt < (LAT_TOP - LAT_BOT) / h)) && ((x + y) & 3) == 0) c = mix(c, 0xFFFFFFFFu, 0.35);
            } else if (k == 2) {
                c = mix(0xFFF4F8FCu, 0xFFC8D8E8u, n);
            } else {
                double al = fabs(lat);
                /* déserts : bande sèche de 15° à 33°, plus marquée à l'intérieur des terres (bruit) */
                double band = (al > 12 && al < 38) ? 1.0 - fabs(al - 25) / 13.0 : 0.0;
                double inland = dist[y * w + x] / 3.0 / px_deg / 9.0;     /* en degrés, ~1 à 9° des côtes */
                double dry = band * (inland > 1 ? 1 : inland) * 1.7 - 0.45 + (n - 0.5) * 0.8;
                double t = al + (n - 0.5) * 8;                   /* forêts tropicales → prairies → taïga → toundra */
                uint32_t green = t < 20 ? mix(0xFF237A33u, 0xFF4C9A3Cu, t / 20.0)
                               : t < 52 ? mix(0xFF4C9A3Cu, 0xFF4F8A40u, (t - 20) / 32.0)
                               : t < 64 ? mix(0xFF4F8A40u, 0xFF3F6E44u, (t - 52) / 12.0)
                               : mix(0xFF3F6E44u, 0xFF8C9468u, (t - 64) / 8.0);
                c = mix(green, 0xFFD8B865u, dry);
                if (al > 64) c = mix(c, 0xFFE8EEF2u, (al - 64) / 10.0 + (n - 0.5) * 0.6);
                /* relief : éclairage venant du nord-ouest */
                double e = fbm(lon / 7.0, lat / 7.0) - fbm((lon + 0.9) / 7.0, (lat - 0.9) / 7.0);
                c = mix(c, e > 0 ? 0xFFFFFFFFu : 0xFF000000u, fabs(e) * 1.6);
            }
            px[y * w + x] = c;
        }
    }
    /* côtes : un trait sombre côté terre */
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        if (!m[y * w + x]) continue;
        int edge = 0;
        if (x > 0 && !m[y * w + x - 1]) edge = 1;
        if (x < w - 1 && !m[y * w + x + 1]) edge = 1;
        if (y > 0 && !m[(y - 1) * w + x]) edge = 1;
        if (y < h - 1 && !m[(y + 1) * w + x]) edge = 1;
        if (edge) px[y * w + x] = mix(px[y * w + x], 0xFF1A3320u, 0.7);
    }
    free(m); free(dist);
    out->w = w; out->h = h; out->px = px;
    return 0;
}

/* Position des pays (longitude, latitude) d'après leur nom (n° LANG du groupe des pays) : géographie réelle */
int worldmap_country_pos(int name, double *lon, double *lat)
{
    static const struct { int n; float lon, lat; } T[] = {
        { 1, 8, 48 }, { 2, -119, 36.5 }, { 3, 79, 22 }, { 4, -18.5, 65 }, { 45, -40, 72 }, { 46, -150, 64 },
        { 47, -100, 46 }, { 48, -77, 39 }, { 49, -75, -10 }, { 50, -50, -10 }, { 51, -64, -35 }, { 52, -2, 53 },
        { 53, 15, 63 }, { 54, 8, 9 }, { 55, 25, -30 }, { 56, 0, -79 }, { 57, 30, 26.5 }, { 58, 47.5, 29.3 },
        { 59, 42, 56 }, { 60, 104, 34 }, { 61, 130, 62 }, { 62, 139, 36 }, { 63, 134, -25 }, { 64, 172, -42 },
    };
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++)
        if (T[i].n == name) { *lon = T[i].lon; *lat = T[i].lat < LAT_BOT + 4 ? LAT_BOT + 4 : T[i].lat; return 1; }
    return 0;
}
