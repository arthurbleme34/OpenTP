/* OpenTP - logo du menu d'accueil, entièrement dessiné par le programme (aucune donnée du jeu d'origine).
   « Open » en jaune, « TP » en rouge : lettres grasses et rondes, chacune un peu penchée et décalée (la vague),
   contour marine, liseré blanc façon autocollant, ombre portée. Le « O » est une grande roue : rayons, moyeu,
   nacelles de couleur sur la jante. Rendu par distance aux traits, suréchantillonné 4 × 4. */
#include "logo.h"
#include <math.h>
#include <stdlib.h>

#define NSEG 400
typedef struct { float ax, ay, bx, by; int l; } Seg;

static Seg sg[NSEG];
static int ns;

static void seg(float ax, float ay, float bx, float by, int l)
{
    if (ns < NSEG) { sg[ns].ax = ax; sg[ns].ay = ay; sg[ns].bx = bx; sg[ns].by = by; sg[ns].l = l; ns++; }
}

static void arc(float cx, float cy, float rx, float ry, float a0, float a1, int l)
{
    int k = 28;
    for (int q = 0; q < k; q++) {
        float t0 = a0 + (a1 - a0) * q / k, t1 = a0 + (a1 - a0) * (q + 1) / k;
        seg(cx + rx * cosf(t0), cy + ry * sinf(t0), cx + rx * cosf(t1), cy + ry * sinf(t1), l);
    }
}

static float dseg(const Seg *s, float px, float py)
{
    float bx = s->bx - s->ax, by = s->by - s->ay, l2 = bx * bx + by * by;
    float t = l2 > 0 ? ((px - s->ax) * bx + (py - s->ay) * by) / l2 : 0;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    float ex = px - s->ax - t * bx, ey = py - s->ay - t * by;
    return sqrtf(ex * ex + ey * ey);
}

enum { NL = 6 };
static float lcx[NL], lcy[NL], bb[NL][4];     /* centre de rotation et boîte de chaque lettre */

/* unités de dessin : ligne de base y = 0, hauteur d'x 36, capitales 54, y vers le haut ; R = demi-épaisseur */
static const float R = 7.5f;
static float wheel_x, wheel_y, wheel_r;

static void build(void)
{
    const float PI = 3.14159265f;
    ns = 0;
    float x = 0;
    const float TILT[NL] = { -0.06f, 0.11f, -0.07f, 0.09f, -0.10f, 0.07f };
    const float WAVE[NL] = { 2.0f, -2.5f, 1.5f, -1.5f, 3.0f, -1.0f };
    int first[NL + 1];
    /* O : la grande roue */
    first[0] = ns; wheel_r = 25; wheel_x = x + 27; wheel_y = 27 + WAVE[0];
    arc(wheel_x, wheel_y, wheel_r, wheel_r, 0, 2 * PI, 0);
    lcx[0] = wheel_x; lcy[0] = wheel_y; x += 59;
    /* p */
    first[1] = ns; { float b = WAVE[1];
        seg(x + 7, 36 + b, x + 7, -20 + b, 1); arc(x + 22, 18 + b, 14, 17, PI * 0.95f, -PI * 0.95f, 1);
        lcx[1] = x + 20; lcy[1] = 10 + b; } x += 44;
    /* e */
    first[2] = ns; { float b = WAVE[2];
        seg(x + 4, 18 + b, x + 32, 18 + b, 2); arc(x + 18, 18 + b, 14, 17, 0, 2 * PI - 1.0f, 2);
        lcx[2] = x + 18; lcy[2] = 18 + b; } x += 42;
    /* n */
    first[3] = ns; { float b = WAVE[3];
        seg(x + 6, 0 + b, x + 6, 36 + b, 3); arc(x + 18, 22 + b, 12, 13, PI, 0, 3); seg(x + 30, 22 + b, x + 30, 0 + b, 3);
        lcx[3] = x + 18; lcy[3] = 18 + b; } x += 60;
    /* T */
    first[4] = ns; { float b = WAVE[4];
        seg(x + 2, 54 + b, x + 38, 54 + b, 4); seg(x + 20, 54 + b, x + 20, 0 + b, 4);
        lcx[4] = x + 20; lcy[4] = 27 + b; } x += 42;
    /* P */
    first[5] = ns; { float b = WAVE[5];
        seg(x + 7, 0 + b, x + 7, 54 + b, 5); seg(x + 7, 54 + b, x + 20, 54 + b, 5);
        arc(x + 20, 39.5f + b, 14.5f, 14.5f, PI / 2, -PI / 2, 5); seg(x + 20, 25 + b, x + 7, 25 + b, 5);
        lcx[5] = x + 20; lcy[5] = 27 + b; }
    first[NL] = ns;
    for (int l = 0; l < NL; l++) {
        float ca = cosf(TILT[l]), sa = sinf(TILT[l]);
        bb[l][0] = 1e9f; bb[l][1] = 1e9f; bb[l][2] = -1e9f; bb[l][3] = -1e9f;
        for (int k = first[l]; k < first[l + 1]; k++) {
            float *p[4] = { &sg[k].ax, &sg[k].ay, &sg[k].bx, &sg[k].by };
            for (int e = 0; e < 4; e += 2) {
                float dx = *p[e] - lcx[l], dy = *p[e + 1] - lcy[l];
                *p[e] = lcx[l] + dx * ca - dy * sa; *p[e + 1] = lcy[l] + dx * sa + dy * ca;
                if (*p[e] < bb[l][0]) bb[l][0] = *p[e];
                if (*p[e + 1] < bb[l][1]) bb[l][1] = *p[e + 1];
                if (*p[e] > bb[l][2]) bb[l][2] = *p[e];
                if (*p[e + 1] > bb[l][3]) bb[l][3] = *p[e + 1];
            }
        }
    }
}

/* distance minimale aux traits, et la lettre la plus proche */
static float dist(float px, float py, float lim, int *lt)
{
    float d = 1e9f; *lt = -1;
    for (int k = 0; k < ns; k++) {
        int l = sg[k].l;
        if (px < bb[l][0] - lim || px > bb[l][2] + lim || py < bb[l][1] - lim || py > bb[l][3] + lim) continue;
        float e = dseg(&sg[k], px, py);
        if (e < d) { d = e; *lt = l; }
    }
    return d;
}

typedef struct { float r, g, b, a; } C4;
static C4 hex(uint32_t c, float a) { C4 o = { (c >> 16 & 255) / 255.f, (c >> 8 & 255) / 255.f, (c & 255) / 255.f, a }; return o; }
static C4 mix(C4 a, C4 b, float t) { C4 o = { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t }; return o; }

static const float OL = 4.5f, WH = 3.5f;   /* contour marine, liseré blanc */

/* couleur d'un point (unités de dessin, y vers le haut) */
static C4 shade(float px, float py)
{
    const C4 navy = hex(0x0C2C65, 1), white = hex(0xFFFFFF, 1);
    int lt; float d = dist(px, py, R + OL + WH + 1, &lt);
    /* la grande roue, dans le O : rayons, moyeu, nacelles sur la jante */
    float wx = px - wheel_x, wy = py - wheel_y, wr = sqrtf(wx * wx + wy * wy);
    if (lt == 0 || wr < wheel_r - R) {
        for (int k = 0; k < 8; k++) {                       /* nacelles */
            float a = k * 3.14159265f / 4 + 0.39f;
            float cx = wheel_x + wheel_r * cosf(a), cy = wheel_y + wheel_r * sinf(a);
            float e = sqrtf((px - cx) * (px - cx) + (py - cy) * (py - cy));
            static const uint32_t CAB[4] = { 0xD8403A, 0x3B7DD8, 0x3FA45A, 0xEF8641 };
            if (e < 4.0f) { C4 c = hex(CAB[k & 3], 1); return py > cy + 1.5f ? mix(c, white, 0.35f) : c; }
            if (e < 4.0f + 2.0f) return navy;
        }
    }
    if (wr < wheel_r - R) {
        if (wr < 4.5f) return hex(0xD8403A, 1);             /* moyeu */
        if (wr < 6.5f) return navy;
        float a = atan2f(wy, wx);
        for (int k = 0; k < 8; k++) {                       /* rayons */
            float t = k * 3.14159265f / 4 + 0.39f, dd = fabsf(wx * sinf(t) - wy * cosf(t));
            if (dd < 1.1f && wx * cosf(t) + wy * sinf(t) > 0) return navy;
        }
        (void)a;
        if (wr > wheel_r - R - 2.2f) return navy;           /* bord intérieur de la jante */
        return hex(0xFFFFFF, 0);                            /* le fond passe au travers */
    }
    if (d < R) {                                            /* remplissage : dégradé vertical, reflet en haut */
        float t = (py + 20) / 80; t = t < 0 ? 0 : t > 1 ? 1 : t;
        C4 top, bot;
        if (lt >= 4) { top = hex(0xFF7A5C, 1); bot = hex(0xB61010, 1); }
        else { top = hex(0xFFF3B0, 1); bot = hex(0xEF8641, 1); }
        C4 c = mix(bot, top, t);
        /* reflet : le côté haut-gauche du trait, éclairci */
        int l2; float dx = dist(px + 2.2f, py - 2.6f, R + 4, &l2);
        if (dx > R - 0.5f && d < R - 1.5f) c = mix(c, white, 0.55f);
        return c;
    }
    if (d < R + OL) return navy;
    if (d < R + OL + WH) return white;
    {   /* ombre portée */
        int l3; float ds = dist(px - 3.0f, py + 4.5f, R + OL + WH + 1, &l3);
        if (ds < R + OL + WH) return hex(0x06142E, 0.55f);
    }
    return hex(0, 0);
}

int otp_logo(ImageRGBA *out, int w)
{
    build();
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (int l = 0; l < NL; l++) {
        if (bb[l][0] < x0) x0 = bb[l][0];
        if (bb[l][1] < y0) y0 = bb[l][1];
        if (bb[l][2] > x1) x1 = bb[l][2];
        if (bb[l][3] > y1) y1 = bb[l][3];
    }
    float m = R + OL + WH + 6;
    x0 -= m; x1 += m; y0 -= m + 4; y1 += m;
    float sc = (x1 - x0) / w;
    int h = (int)((y1 - y0) / sc + 0.5f);
    out->w = w; out->h = h; out->px = malloc((size_t)w * h * 4);
    if (!out->px) return -1;
    enum { SS = 4 };
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        float r = 0, g = 0, b = 0, a = 0;
        for (int sy = 0; sy < SS; sy++) for (int sx = 0; sx < SS; sx++) {
            C4 c = shade(x0 + (x + (sx + 0.5f) / SS) * sc, y1 - (y + (sy + 0.5f) / SS) * sc);
            r += c.r * c.a; g += c.g * c.a; b += c.b * c.a; a += c.a;
        }
        uint32_t A = (uint32_t)(a * 255 / (SS * SS) + 0.5f), Rr = 0, G = 0, B = 0;
        if (a > 0) { Rr = (uint32_t)(r / a * 255 + 0.5f); G = (uint32_t)(g / a * 255 + 0.5f); B = (uint32_t)(b / a * 255 + 0.5f); }
        out->px[y * w + x] = A << 24 | Rr << 16 | G << 8 | B;
    }
    return 0;
}
