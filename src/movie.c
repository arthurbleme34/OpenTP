#include "movie.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>

static unsigned u16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t u32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

int movie_open(Movie *m, const char *dir, const char *name)
{
    memset(m, 0, sizeof *m);
    char path[1024]; path[0] = 0;
    DIR *d = opendir(dir);                                  /* nom sans tenir compte de la casse */
    if (!d) return -1;
    struct dirent *e;
    while ((e = readdir(d))) if (!strcasecmp(e->d_name, name)) { snprintf(path, sizeof path, "%s/%s", dir, e->d_name); break; }
    closedir(d);
    if (!path[0]) return -1;                                /* 0x115DB : fichier absent → rien */
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    m->data = malloc((size_t)n + 16);
    if (!m->data || fread(m->data, 1, (size_t)n, f) != (size_t)n) { fclose(f); movie_close(m); return -1; }
    fclose(f);
    m->len = n;
    if (n < 12 || u16(m->data + 4) != 0xAF12) { movie_close(m); return -1; }
    m->nframes = (int)u16(m->data + 6);                     /* 0x60EF3 : images, largeur, hauteur */
    m->start = u32(m->data);
    m->pos = m->start;
    return 0;
}

void movie_rewind(Movie *m) { m->pos = m->start; m->frame = 0; }
void movie_close(Movie *m) { free(m->data); memset(m, 0, sizeof *m); }

static void ss2(Movie *m, const uint8_t *s, const uint8_t *end)         /* 7 */
{
    uint8_t *row = m->px, *lim = m->px + 64000;
    unsigned lines = u16(s); s += 2;
    while (lines-- && s + 2 <= end && row < lim) {
        unsigned op;
        for (;;) {
            op = u16(s); s += 2;
            if (!(op & 0x8000)) break;
            if (op & 0x4000) row += (long)(-(int16_t)op) * 320;
            else { if (row + 319 < lim) row[319] = (uint8_t)op; op = u16(s); s += 2; break; }
        }
        uint8_t *dd = row;
        for (unsigned k = 0; k < op && s + 2 <= end; k++) {
            dd += *s++;
            int8_t c = (int8_t)*s++;
            if (c > 0) { for (; c > 0; c--) { if (dd + 2 <= lim) { dd[0] = s[0]; dd[1] = s[1]; } dd += 2; s += 2; } }
            else if (c < 0) { for (; c < 0; c++) { if (dd + 2 <= lim) { dd[0] = s[0]; dd[1] = s[1]; } dd += 2; } s += 2; }
        }
        row += 320;
    }
}

static void lc(Movie *m, const uint8_t *s, const uint8_t *end)          /* 0x0C */
{
    unsigned y = u16(s), lines = u16(s + 2); s += 4;
    for (unsigned l = 0; l < lines && s < end && y < 200; l++, y++) {
        uint8_t *dd = m->px + y * 320, *lim = m->px + (y + 1) * 320;
        unsigned pk = *s++;
        while (pk-- && s < end) {
            dd += *s++;
            int8_t c = (int8_t)*s++;
            if (c > 0) { for (; c > 0; c--, s++) { if (dd < lim) *dd = *s; dd++; } }
            else if (c < 0) { uint8_t v = *s++; for (; c < 0; c++) { if (dd < lim) *dd = v; dd++; } }
        }
    }
}

static void brun(Movie *m, const uint8_t *s, const uint8_t *end)        /* 0x0F */
{
    for (int y = 0; y < 200 && s < end; y++) {
        uint8_t *dd = m->px + y * 320, *lim = dd + 320;
        s++;                                                /* nombre de paquets (ignoré) */
        while (dd < lim && s < end) {
            int8_t c = (int8_t)*s++;
            if (c > 0) { uint8_t v = *s++; for (; c > 0 && dd < lim; c--) *dd++ = v; }
            else if (c < 0) { for (; c < 0 && dd < lim; c++) *dd++ = *s++; }
        }
    }
}

static void pal(Movie *m, const uint8_t *s, const uint8_t *end)         /* 4 */
{
    unsigned pk = u16(s), idx = 0; s += 2;
    while (pk-- && s + 2 <= end) {
        idx += *s++;
        unsigned c = *s++; if (!c) c = 256;
        for (; c && idx < 256 && s + 3 <= end; c--, idx++, s += 3) memcpy(m->pal + idx * 3, s, 3);
    }
}

int movie_next(Movie *m)
{
    if (!m->data || m->frame >= m->nframes) return 0;
    while (m->pos + 16 <= m->len) {
        const uint8_t *f = m->data + m->pos;
        uint32_t sz = u32(f); unsigned ty = u16(f + 4);
        if (ty == 0xAF12) { if (sz < 6) return 0; m->pos += sz; continue; }
        if (ty != 0xF1FA) return 0;
        unsigned n = u16(f + 6);
        long q = m->pos + 16;
        for (unsigned k = 0; k < n && q + 6 <= m->len; k++) {
            uint32_t cs = u32(m->data + q); unsigned ct = u16(m->data + q + 4);
            if (cs < 6 || q + (long)cs > m->len) return 0;
            const uint8_t *b = m->data + q + 6, *e = m->data + q + cs;
            if (ct == 7) ss2(m, b, e);
            else if (ct == 0x0C) lc(m, b, e);
            else if (ct == 0x0F) brun(m, b, e);
            else if (ct == 4) pal(m, b, e);
            else if (ct == 0x10 && cs - 6 >= 64000) memcpy(m->px, b, 64000);
            q += cs;
        }
        m->pos = q;                                         /* 0x60E30 : la taille de l'image n'est pas lue */
        m->frame++;
        return 1;
    }
    return 0;
}

void movie_rgba(const Movie *m, uint32_t *out)
{
    for (int i = 0; i < 64000; i++) {
        const uint8_t *p = m->pal + m->px[i] * 3;
        out[i] = 0xFF000000u | (uint32_t)((p[0] & 63) * 255 / 63) << 16 | (uint32_t)((p[1] & 63) * 255 / 63) << 8 | (uint32_t)((p[2] & 63) * 255 / 63);
    }
}
