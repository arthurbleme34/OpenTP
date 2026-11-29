/* Musique : voir music.h.
   Archives : MUSIC0-v.TAB = fiches de 32 octets (nom[18], décalage u32, ?, longueur u32, 0x5A) ;
   la fiche 0 est vide. Variante v : 0 = pilote FM (avec INST.BNK / DRUM.BNK, 0x83420 si pilote < 0xA003),
   1 = 0xA003/0xA004, 2 = 0xA008.
   HMP (« HMIMIDIP ») : +0x30 nombre de pistes, +0x38 tempo ; pistes à partir de 0x308, chacune
   [u32 n°, u32 longueur avec en-tête, u32 ?] puis les événements MIDI. Les durées sont des nombres
   variables à l'envers : 7 bits par octet, poids faible d'abord, le dernier octet a le bit 7.
   Cadence : +0x38 = pas par seconde (120 : temps d'environ 44 pas, soit ~165 à la noire dans RIDE1).
   Non relu : le minuteur du pilote HMI (la cadence vient du champ +0x38 du fichier).
   BNK : format AdLib (« ADLIB- »), 128 instruments de 30 octets ; dans DRUM.BNK, l'octet de drapeau
   de chaque nom donne la note fixe de la percussion. */
#include "music.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef struct { uint32_t tick; uint8_t st, d1, d2; } Ev;
typedef struct { Ev *ev; int n; double tps; } Song;
typedef struct { char name[20]; Song song; int loaded; uint32_t off, len; } Entry;
typedef struct { uint8_t *dat; size_t len; Entry *e; int n; } Archive;

typedef struct {
    uint8_t ksl, mult, fb, ar, sl, eg, dr, rr, tl, am, vib, ksr, con, wave;
} OpDef;
typedef struct { OpDef op[2]; uint8_t fixed_note; int used; } Inst;

typedef struct { double phase, env; int stage; double out1, out2; } OpState;
typedef struct {
    int active, chan, note, vel, drum;
    const Inst *ins;
    OpState op[2];
    double freq; uint32_t age; int released;
} Voice;

#define NVOICE 18

typedef struct { int id, loop, once; uint64_t pos; int vol, target, cat, pan, att; } SfxChan;   /* pan −127..127, att 0..256 (remake) */   /* pos en 16.16, sur 64 bits : en 32 bits la position
   revenait à 0 après 65 536 échantillons (3 s), et les sons plus longs (bus, 4 s) tournaient en boucle sans fin */

struct Music {
    Archive arc[3];
    Archive snd;                 /* SNDS0-1 */
    char dir[1024]; int bank;    /* dossier DATA ; jeu de fichiers en cours (0 jeu, 1 intro) */
    SfxChan sc[32]; int sfx_on;
    int fl_left, fl_seg, fl_click, fl_step, fl_on; uint32_t fl_rng; float fl_env, fl_ph;   /* lecteur de disquette synthétisé */
    int sfx_gain;                /* (ancien réglage unique, = gain de la catégorie « bruitages du parc ») */
    int cat_gain[MUSIC_NCAT];    /* remake, Options > Son : volume de chaque famille de sons en % (100 = niveau d'origine) */
    int song_cat;                /* famille du morceau en cours : MUSIC_CAT_RIDE ou MUSIC_CAT_EVENT */
    int next_pan, next_att;      /* position du prochain bruitage (music_sfx_at) */
    int mvol, cc7[16];           /* 0x800AB : volume général de la musique (0xB1513, 0..127) × volume de chaque voie >> 7 */
    Inst inst[128], drum[128];
    int have_bnk;
    int mode, song, tempo, worn, worn_cnt, worn_bend, worn_step;
    int var;                     /* variante en cours */
    int laps;                    /* fins de morceau depuis music_play */
    const Song *cur; int pos; double ticks;
    MidiSink sink; void *sink_ctx;
    void (*lock)(void *); void (*unlock)(void *); void *lock_ctx;
    /* synthé FM */
    struct { int prog, vol, expr; double bend; } ch[16];
    Voice v[NVOICE]; uint32_t age;
    double t;                    /* temps du synthé (s) pour vibrato / trémolo */
};

static uint8_t *load_file(const char *dir, const char *name, size_t *n)
{
    char p[1024]; snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *d = malloc(l > 0 ? (size_t)l : 1);
    if (d && fread(d, 1, (size_t)l, f) != (size_t)l) { free(d); d = NULL; }
    fclose(f);
    if (n) *n = d ? (size_t)l : 0;
    return d;
}
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static void archive_load(Archive *a, const char *dir, int bank, int v)
{
    char dn[32], tn[32];
    snprintf(dn, sizeof dn, "MUSIC%d-%d.DAT", bank, v); snprintf(tn, sizeof tn, "MUSIC%d-%d.TAB", bank, v);
    size_t tl;
    uint8_t *t = load_file(dir, tn, &tl);
    a->dat = load_file(dir, dn, &a->len);
    if (!t || !a->dat) { free(t); free(a->dat); a->dat = NULL; return; }
    a->n = (int)(tl / 32);
    a->e = calloc((size_t)a->n, sizeof *a->e);
    for (int i = 0; i < a->n; i++) {
        const uint8_t *q = t + i * 32;
        memcpy(a->e[i].name, q, 18); a->e[i].name[18] = 0;
        a->e[i].off = rd32(q + 18); a->e[i].len = rd32(q + 26);
    }
    free(t);
}

static int ev_cmp(const void *a, const void *b)
{
    const Ev *x = a, *y = b;
    if (x->tick != y->tick) return x->tick < y->tick ? -1 : 1;
    /* à temps égal : les fins de note d'abord */
    int ox = (x->st & 0xF0) == 0x80 || ((x->st & 0xF0) == 0x90 && x->d2 == 0);
    int oy = (y->st & 0xF0) == 0x80 || ((y->st & 0xF0) == 0x90 && y->d2 == 0);
    return oy - ox;
}

static void song_parse(Song *s, const uint8_t *h, uint32_t len)
{
    s->ev = NULL; s->n = 0; s->tps = 40;
    if (len < 0x308 || memcmp(h, "HMIMIDIP", 8)) return;
    uint32_t nt = rd32(h + 0x30), tempo = rd32(h + 0x38);
    if (tempo == 0) tempo = 120;
    s->tps = tempo;
    int cap = 1024;
    s->ev = malloc(sizeof *s->ev * (size_t)cap);
    uint32_t p = 0x308;
    for (uint32_t k = 0; k < nt && p + 12 <= len; k++) {
        uint32_t tl = rd32(h + p + 4);
        if (tl < 12 || p + tl > len) break;
        uint32_t q = p + 12, end = p + tl, tick = 0;
        uint8_t run = 0;
        while (q < end) {
            uint32_t d = 0; int sh = 0;
            while (q < end) { uint8_t b = h[q++]; d |= (uint32_t)(b & 0x7F) << sh; sh += 7; if (b & 0x80) break; }
            tick += d;
            if (q >= end) break;
            uint8_t st = h[q];
            if (st & 0x80) { q++; if (st < 0xF0) run = st; } else st = run;
            if (st == 0xFF) {
                if (q >= end) break;
                uint8_t ty = h[q++];
                uint32_t l = 0; while (q < end) { uint8_t b = h[q++]; l = (l << 7) | (b & 0x7F); if (!(b & 0x80)) break; }
                q += l;
                if (ty == 0x2F) break;
                continue;
            }
            if (st == 0xF0 || st == 0xF7) {
                uint32_t l = 0; while (q < end) { uint8_t b = h[q++]; l = (l << 7) | (b & 0x7F); if (!(b & 0x80)) break; }
                q += l; continue;
            }
            if (!(st & 0x80)) break;
            int nb = ((st & 0xF0) == 0xC0 || (st & 0xF0) == 0xD0) ? 1 : 2;
            if (q + (uint32_t)nb > end) break;
            Ev e = { tick, st, h[q], nb == 2 ? h[q + 1] : 0 };
            q += (uint32_t)nb;
            if (s->n == cap) { cap *= 2; s->ev = realloc(s->ev, sizeof *s->ev * (size_t)cap); }
            s->ev[s->n++] = e;
        }
        p += tl;
    }
    qsort(s->ev, (size_t)s->n, sizeof *s->ev, ev_cmp);
}

static const Song *get_song(Music *m, int v, int n)
{
    Archive *a = &m->arc[v];
    if (!a->dat || n <= 0 || n >= a->n) return NULL;
    Entry *e = &a->e[n];
    if (!e->loaded) {
        e->loaded = 1;
        if (e->off + e->len <= a->len) song_parse(&e->song, a->dat + e->off, e->len);
    }
    return e->song.n ? &e->song : NULL;
}

static void bnk_load(Inst *dst, const char *dir, const char *name, int drum)
{
    size_t n;
    uint8_t *b = load_file(dir, name, &n);
    if (!b || n < 28 || memcmp(b + 2, "ADLIB-", 6)) { free(b); return; }
    int cnt = b[10] | b[11] << 8;
    uint32_t no = rd32(b + 12), dof = rd32(b + 16);
    for (int i = 0; i < cnt && i < 256; i++) {
        if (no + (uint32_t)i * 12 + 12 > n) break;
        const uint8_t *r = b + no + i * 12;
        int idx = r[0] | r[1] << 8;
        if (idx < 0 || dof + (uint32_t)idx * 30 + 30 > n) continue;
        int slot = i < 128 ? i : -1;
        if (slot < 0) continue;
        const uint8_t *d = b + dof + idx * 30;
        Inst *in = &dst[slot];
        for (int o = 0; o < 2; o++) {
            const uint8_t *q = d + 2 + o * 13;
            OpDef *op = &in->op[o];
            op->ksl = q[0] & 3; op->mult = q[1] & 15; op->fb = q[2] & 7; op->ar = q[3] & 15; op->sl = q[4] & 15;
            op->eg = q[5] & 1; op->dr = q[6] & 15; op->rr = q[7] & 15; op->tl = q[8] & 63; op->am = q[9] & 1;
            op->vib = q[10] & 1; op->ksr = q[11] & 1; op->con = q[12] & 1;
            op->wave = d[28 + o] & 3;
        }
        in->fixed_note = drum ? r[2] : 0;
        in->used = 1;
    }
    free(b);
}

/* bruitages : même format de table que la musique ; SNDSn-1 (n = 0 le jeu, 1 l'intro) */
static void snd_load(Archive *a, const char *dir, int bank)
{
    char dn[32], tn[32];
    snprintf(dn, sizeof dn, "SNDS%d-1.DAT", bank); snprintf(tn, sizeof tn, "SNDS%d-1.TAB", bank);
    size_t tl; uint8_t *t = load_file(dir, tn, &tl);
    a->dat = load_file(dir, dn, &a->len);
    if (t && a->dat) {
        a->n = (int)(tl / 32);
        a->e = calloc((size_t)a->n, sizeof *a->e);
        for (int i = 0; i < a->n; i++) {
            const uint8_t *q = t + i * 32;
            memcpy(a->e[i].name, q, 18);
            a->e[i].off = rd32(q + 18); a->e[i].len = rd32(q + 26);
        }
    }
    free(t);
}
static void archive_free(Archive *a)
{
    for (int i = 0; i < a->n; i++) free(a->e[i].song.ev);
    free(a->e); free(a->dat); memset(a, 0, sizeof *a);
}

Music *music_new(const char *datadir)
{
    Music *m = calloc(1, sizeof *m);
    if (m) { m->mvol = 127; m->sfx_gain = 100; for (int c = 0; c < 16; c++) m->cc7[c] = 100; for (int k = 0; k < MUSIC_NCAT; k++) m->cat_gain[k] = 100; m->song_cat = MUSIC_CAT_EVENT; m->next_att = 256; }
    if (!m) return NULL;
    snprintf(m->dir, sizeof m->dir, "%s", datadir ? datadir : ".");
    archive_load(&m->arc[0], datadir, 0, 0);
    archive_load(&m->arc[2], datadir, 0, 2);
    snd_load(&m->snd, datadir, 0);
    m->sfx_on = 1;
    bnk_load(m->inst, datadir, "INST.BNK", 0);
    bnk_load(m->drum, datadir, "DRUM.BNK", 1);
    m->have_bnk = m->inst[0].used;
    m->tempo = 100; m->mode = MUSIC_FM;
    for (int c = 0; c < 16; c++) { m->ch[c].vol = 100; m->ch[c].expr = 127; }
    return m;
}

void music_free(Music *m)
{
    if (!m) return;
    for (int v = 0; v < 3; v++) archive_free(&m->arc[v]);
    archive_free(&m->snd);
    free(m);
}

void music_set_lock(Music *m, void (*lock)(void *), void (*unlock)(void *), void *ctx)
{
    if (!m) return;
    m->lock = lock; m->unlock = unlock; m->lock_ctx = ctx;
}
static void L(Music *m) { if (m->lock) m->lock(m->lock_ctx); }
static void U(Music *m) { if (m->unlock) m->unlock(m->lock_ctx); }

/* ------------------------------------------------------------- synthé FM */

static const double MULT[16] = { 0.5, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 10, 12, 12, 15, 15 };
/* durées OPL approchées : attaque 0 -> plein (ms), chute de 96 dB en décroissance/relâchement (ms) */
static const double ATK[16] = { 1e9, 2826, 1413, 706, 353, 176, 88, 44, 22, 11, 5.5, 2.8, 1.4, 0.7, 0.38, 0.0 };
static const double DEC[16] = { 1e9, 39280, 19640, 9820, 4910, 2455, 1227, 614, 307, 153, 77, 38, 19, 9.6, 4.8, 2.4 };
static const double KSLDB[4] = { 0, 1.5, 3.0, 6.0 };
static const double FBC[8] = { 0, 2.0 / 64, 2.0 / 32, 2.0 / 16, 2.0 / 8, 2.0 / 4, 2.0 / 2, 2.0 };

static double wave(int w, double ph)
{
    ph -= floor(ph);
    double s = sin(2 * M_PI * ph);
    switch (w) {
    case 1: return s > 0 ? s : 0;
    case 2: return fabs(s);
    case 3: return (ph < 0.25 || (ph >= 0.5 && ph < 0.75)) ? fabs(s) : 0;
    }
    return s;
}

static void voice_off(Voice *v)
{
    if (!v->active || v->released) return;
    v->released = 1;
    for (int o = 0; o < 2; o++) if (v->op[o].stage < 3) v->op[o].stage = 3;
}

static void fm_note_on(Music *m, int c, int note, int vel)
{
    const Inst *in = c == 9 ? &m->drum[note & 127] : &m->inst[m->ch[c].prog & 127];
    if (!in->used) return;
    int best = -1; uint32_t oldest = 0xFFFFFFFF;
    for (int i = 0; i < NVOICE; i++) if (!m->v[i].active) { best = i; break; }
    if (best < 0) for (int i = 0; i < NVOICE; i++) if (m->v[i].released && m->v[i].age < oldest) { oldest = m->v[i].age; best = i; }
    if (best < 0) for (int i = 0; i < NVOICE; i++) if (m->v[i].age < oldest) { oldest = m->v[i].age; best = i; }
    Voice *v = &m->v[best];
    memset(v, 0, sizeof *v);
    v->active = 1; v->chan = c; v->note = note; v->vel = vel; v->ins = in; v->drum = c == 9;
    v->age = ++m->age;
    int pn = v->drum && in->fixed_note ? in->fixed_note : note;
    v->freq = 440.0 * pow(2.0, (pn - 69) / 12.0);
    for (int o = 0; o < 2; o++) { v->op[o].env = 96; v->op[o].stage = 0; }
}

static void fm_note_off(Music *m, int c, int note)
{
    for (int i = 0; i < NVOICE; i++)
        if (m->v[i].active && !m->v[i].released && m->v[i].chan == c && m->v[i].note == note) voice_off(&m->v[i]);
}

static void fm_all_off(Music *m)
{
    for (int i = 0; i < NVOICE; i++) m->v[i].active = 0;
}

static void fm_midi(Music *m, uint8_t st, uint8_t d1, uint8_t d2)
{
    int c = st & 15;
    switch (st & 0xF0) {
    case 0x80: fm_note_off(m, c, d1); break;
    case 0x90: if (d2) fm_note_on(m, c, d1, d2); else fm_note_off(m, c, d1); break;
    case 0xB0:
        if (d1 == 7) m->ch[c].vol = d2;
        else if (d1 == 11) m->ch[c].expr = d2;
        else if (d1 == 121) { m->ch[c].vol = 100; m->ch[c].expr = 127; m->ch[c].bend = 0; }
        else if (d1 == 120 || d1 == 123) for (int i = 0; i < NVOICE; i++) if (m->v[i].chan == c) voice_off(&m->v[i]);
        break;
    case 0xC0: m->ch[c].prog = d1; break;
    case 0xE0: m->ch[c].bend = ((d1 | d2 << 7) - 8192) / 8192.0 * 2.0; break;
    }
}

static void op_env(OpState *s, const OpDef *d, double dt)
{
    switch (s->stage) {
    case 0: {
        double t = ATK[d->ar];
        if (t <= 0.0) { s->env = 0; s->stage = 1; break; }
        double a = pow(10.0, -s->env / 20.0) + dt * 1000.0 / t;
        if (a >= 1.0) { s->env = 0; s->stage = 1; } else s->env = -20.0 * log10(a > 1e-5 ? a : 1e-5);
        break;
    }
    case 1: {
        double sl = d->sl == 15 ? 93 : d->sl * 3.0;
        s->env += 96.0 * dt * 1000.0 / DEC[d->dr];
        if (s->env >= sl) { s->env = sl; s->stage = d->eg ? 2 : 3; }
        break;
    }
    case 2: break;
    case 3:
        s->env += 96.0 * dt * 1000.0 / DEC[d->rr];
        if (s->env >= 96) { s->env = 96; s->stage = 4; }
        break;
    }
}

static void sfx_mix(Music *m, int16_t *out, int n, int rate);
static void fm_render(Music *m, int16_t *out, int n, int rate);

void music_render(Music *m, int16_t *out, int n, int rate)
{
    memset(out, 0, sizeof *out * (size_t)n);
    if (!m) return;
    if (m->mode == MUSIC_FM && m->have_bnk) fm_render(m, out, n, rate);
    sfx_mix(m, out, n, rate);
}

static void fm_render(Music *m, int16_t *out, int n, int rate)
{
    double dt = 1.0 / rate;
    for (int k = 0; k < n; k++) {
        m->t += dt;
        double vib = 1.0 + 0.004 * sin(2 * M_PI * 6.1 * m->t);
        double trem = 0.5 + 0.5 * sin(2 * M_PI * 3.7 * m->t);
        double mix = 0;
        for (int i = 0; i < NVOICE; i++) {
            Voice *v = &m->v[i];
            if (!v->active) continue;
            const Inst *in = v->ins;
            double f = v->freq * pow(2.0, m->ch[v->chan].bend / 12.0);
            double oct = log2(f / 32.7); if (oct < 0) oct = 0;
            double gain = (v->vel / 127.0) * (m->ch[v->chan].vol / 127.0) * (m->ch[v->chan].expr / 127.0);
            double o[2];
            for (int p = 0; p < 2; p++) {
                const OpDef *d = &in->op[p];
                OpState *s = &v->op[p];
                op_env(s, d, dt);
                double ff = f * MULT[d->mult] * (d->vib ? vib : 1.0);
                s->phase += ff * dt;
                if (s->phase > 1e6) s->phase -= floor(s->phase);
                double att = s->env + d->tl * 0.75 + KSLDB[d->ksl] * oct + (d->am ? trem : 0.0);
                double amp = att >= 96 ? 0 : pow(10.0, -att / 20.0);
                double mod = 0;
                if (p == 0) mod = (s->out1 + s->out2) * 0.5 * FBC[in->op[0].fb];
                else if (!in->op[0].con) mod = o[0] * 2.0;
                o[p] = amp * wave(d->wave, s->phase + mod);
                if (p == 0) { s->out2 = s->out1; s->out1 = o[0]; }
            }
            double y = in->op[0].con ? (o[0] + o[1]) * gain : o[1] * gain;
            mix += y;
            if (v->op[1].stage == 4 && (!in->op[0].con || v->op[0].stage == 4)) v->active = 0;
        }
        mix *= 0.12 * 32767.0;
        if (mix > 32767) mix = 32767;
        if (mix < -32768) mix = -32768;
        out[k] = (int16_t)mix;
    }
}

/* ------------------------------------------------------------- séquenceur */

static void send(Music *m, uint8_t st, uint8_t d1, uint8_t d2)
{
    if ((st & 0xF0) == 0xB0 && d1 == 7) {                /* 0x800AB, puis le gain de la famille du morceau (remake) */
        m->cc7[st & 15] = d2;
        int v = (d2 * m->mvol >> 7) * m->cat_gain[m->song_cat] / 100;
        d2 = (uint8_t)(v > 127 ? 127 : v);
    }
    if (m->mode == MUSIC_FM) { L(m); fm_midi(m, st, d1, d2); U(m); }
    else if (m->mode == MUSIC_MIDI && m->sink) m->sink(m->sink_ctx, st, d1, d2);
}

static void silence(Music *m)
{
    L(m); fm_all_off(m); for (int c = 0; c < 16; c++) { m->ch[c].bend = 0; } U(m);
    if (m->sink) for (int c = 0; c < 16; c++) { m->sink(m->sink_ctx, (uint8_t)(0xB0 | c), 123, 0); m->sink(m->sink_ctx, (uint8_t)(0xE0 | c), 0, 0x40); }
}

static void start(Music *m)
{
    m->cur = NULL; m->pos = 0; m->ticks = 0;
    if (!m->song || m->mode == MUSIC_OFF) return;
    m->var = (m->mode == MUSIC_MIDI && m->arc[2].dat) ? 2 : 0;
    m->cur = get_song(m, m->var, m->song);
}

void music_set_mode(Music *m, int mode)
{
    if (!m || mode == m->mode) return;
    silence(m);
    if (mode == MUSIC_MIDI && !m->sink) mode = MUSIC_FM;
    m->mode = mode;
    start(m);
}
int  music_mode(const Music *m) { return m ? m->mode : MUSIC_OFF; }
void music_set_volume(Music *m, int v)
{
    if (!m) return;
    m->mvol = v < 0 ? 0 : v > 127 ? 127 : v;
    for (int c = 0; c < 16; c++) send(m, (uint8_t)(0xB0 | c), 7, (uint8_t)m->cc7[c]);
}
int music_volume(const Music *m) { return m ? m->mvol : 127; }
void music_set_midi_sink(Music *m, MidiSink sink, void *ctx) { if (m) { m->sink = sink; m->sink_ctx = ctx; } }
int  music_has_midi(const Music *m) { return m && m->sink != NULL; }
int  music_song(const Music *m) { return m ? m->song : 0; }
int  music_laps(const Music *m) { return m ? m->laps : 1; }

static void apply_vol(Music *m) { for (int c = 0; c < 16; c++) send(m, (uint8_t)(0xB0 | c), 7, (uint8_t)m->cc7[c]); }
void music_play_cat(Music *m, int song, int cat)
{
    if (!m) return;
    if (cat < 0 || cat > MUSIC_CAT_EVENT) cat = MUSIC_CAT_EVENT;
    if (song == m->song) { if (cat != m->song_cat) { m->song_cat = cat; apply_vol(m); } return; }
    silence(m);
    m->song = song; m->tempo = 100; m->laps = 0; m->song_cat = cat;
    start(m);
    apply_vol(m);
}
void music_play(Music *m, int song) { music_play_cat(m, song, MUSIC_CAT_EVENT); }
void music_set_cat_gain(Music *m, int cat, int pct)
{
    if (!m || cat < 0 || cat >= MUSIC_NCAT) return;
    pct = pct < 0 ? 0 : pct > 200 ? 200 : pct;
    L(m); m->cat_gain[cat] = pct; if (cat == MUSIC_CAT_SFX) m->sfx_gain = pct; U(m);
    if (cat == m->song_cat) apply_vol(m);
}
int music_cat_gain(const Music *m, int cat) { return m && cat >= 0 && cat < MUSIC_NCAT ? m->cat_gain[cat] : 100; }

void music_stop(Music *m)
{
    if (!m || !m->song) return;
    silence(m);
    m->song = 0; m->cur = NULL;
}

void music_tempo(Music *m, int tempo) { if (m && tempo > 0) m->tempo = tempo; }

void music_worn(Music *m, int worn)
{
    if (!m || !m->song) return;
    if (!worn) {
        if (m->worn) { for (int c = 1; c < 9; c++) send(m, (uint8_t)(0xE0 | c), 0, 0x40); }
        m->worn = 0;
        return;
    }
    if (!m->worn) { m->worn = 1; m->worn_bend = 0x2000; m->worn_cnt = 0; m->worn_step = -500; }
    if (++m->worn_cnt > 0x31) {                 /* 0x66BA0 : toutes les 50 images, ±500, entre 500 et 12 000 */
        m->worn_cnt = 0;
        m->worn_bend += m->worn_step;
        if (m->worn_bend > 11999) m->worn_step = -m->worn_step;
        if (m->worn_bend < 0x1F5) m->worn_step = -m->worn_step;
        for (int c = 1; c < 9; c++) send(m, (uint8_t)(0xE0 | c), (uint8_t)(m->worn_bend & 0x7F), (uint8_t)((m->worn_bend >> 7) & 0x7F));
    }
}

void music_update(Music *m, int ms)
{
    if (!m || !m->cur || m->mode == MUSIC_OFF) return;
    m->ticks += ms / 1000.0 * m->cur->tps * m->tempo / 100.0;
    while (m->pos < m->cur->n && m->cur->ev[m->pos].tick <= m->ticks) {
        const Ev *e = &m->cur->ev[m->pos++];
        send(m, e->st, e->d1, e->d2);
    }
    if (m->pos >= m->cur->n) {                   /* fin du morceau */
        m->laps++;
        /* 0x11C77 → 0x801A0 : seuls les morceaux 1 à 0x11 (attractions) sont relancés à la fin ; les autres
           (0x12 négociation, 0x13 fanfare d'ouverture, 0x14 / 0x16 fins de partie…) ne se jouent qu'une fois */
        if (m->song > 0x11) { music_stop(m); return; }
        double over = m->ticks - (m->cur->n ? m->cur->ev[m->cur->n - 1].tick : 0);
        m->pos = 0; m->ticks = over > 0 ? 0 : 0;
    }
}

/* ------------------------------------------------------------- bruitages */

static int snd_len(const Music *m, int id, const uint8_t **pcm)
{
    if (!m->snd.dat || id <= 0 || id >= m->snd.n) return 0;
    const Entry *e = &m->snd.e[id];
    if (e->len <= 16 || e->off + e->len > m->snd.len) return 0;
    *pcm = m->snd.dat + e->off;
    return (int)e->len - 16;
}

/* Bruitages : échantillons 8 bits non signés à 22 050 Hz (SNDS0-1). L'original les jouait sur la sortie numérique de la
   carte son, chacun à plein niveau (0x7FFF), à côté de la musique FM : ils ne sont plus divisés par 2 (ils passaient
   alors trois fois sous la musique). Somme sur 32 bits, puis limiteur doux sur le mélange (musique + bruitages). */
static int16_t soft_clip(int32_t x)
{
    const int32_t knee = 24000;                /* au-delà, compression progressive vers ±32 767 */
    int32_t a = x < 0 ? -x : x;
    if (a > knee) { double over = (double)(a - knee), room = 32767.0 - knee; a = knee + (int32_t)(room * over / (over + room)); }
    return (int16_t)(x < 0 ? -a : a);
}

static void sfx_mix(Music *m, int16_t *out, int n, int rate)
{
    if (!m->sfx_on) return;
    uint32_t step = (uint32_t)((22050.0 / rate) * 65536.0);
    int32_t acc[1024];
    for (int base = 0; base < n; base += 1024) {
        int len = n - base < 1024 ? n - base : 1024;
        for (int k = 0; k < len; k++) acc[k] = out[base + k];
        for (int c = 0; c < 32; c++) {
            SfxChan *ch = &m->sc[c];
            if (!ch->id) continue;
            const uint8_t *pcm; int slen = snd_len(m, ch->id, &pcm);
            if (!slen) { ch->id = 0; continue; }
            for (int k = 0; k < len; k++) {
                if (ch->vol != ch->target) {           /* fondu des boucles (minuterie 0x803E0) */
                    int d = ch->target - ch->vol, s = 32767 / (rate / 2) + 1;
                    ch->vol += d > s ? s : d < -s ? -s : d;
                    if (ch->vol <= 0 && ch->target <= 0) { ch->id = 0; break; }
                }
                uint64_t i = ch->pos >> 16;
                if (i >= (uint64_t)slen) {
                    if (ch->loop) { ch->pos = 0; i = 0; } else { ch->id = 0; break; }
                }
                acc[k] += (int32_t)(((int64_t)((int)pcm[i] - 128) * 256 * ch->vol / 32767) * m->cat_gain[ch->cat] / 100);
                ch->pos += step;
            }
        }
        for (int k = 0; k < len; k++) out[base + k] = soft_clip(acc[k]);
    }
}

/* Version stéréo (remake, son positionnel) : la musique au centre, chaque bruitage selon pan / att ; sans position
   (pan 0, att 256) les deux voies reçoivent exactement le mélange mono. */
static void sfx_mix_st(Music *m, const int16_t *mono, int16_t *lr, int n, int rate)
{
    uint32_t step = (uint32_t)((22050.0 / rate) * 65536.0);
    int32_t accl[512], accr[512];
    for (int base = 0; base < n; base += 512) {
        int len = n - base < 512 ? n - base : 512;
        for (int k = 0; k < len; k++) accl[k] = accr[k] = mono[base + k];
        for (int c = 0; m->sfx_on && c < 32; c++) {
            SfxChan *ch = &m->sc[c];
            if (!ch->id) continue;
            const uint8_t *pcm; int slen = snd_len(m, ch->id, &pcm);
            if (!slen) { ch->id = 0; continue; }
            int gl = ch->pan > 0 ? 256 - ch->pan * 2 : 256, gr = ch->pan < 0 ? 256 + ch->pan * 2 : 256;
            gl = gl * ch->att / 256; gr = gr * ch->att / 256;
            for (int k = 0; k < len; k++) {
                if (ch->vol != ch->target) {
                    int d = ch->target - ch->vol, st = 32767 / (rate / 2) + 1;
                    ch->vol += d > st ? st : d < -st ? -st : d;
                    if (ch->vol <= 0 && ch->target <= 0) { ch->id = 0; break; }
                }
                uint64_t i = ch->pos >> 16;
                if (i >= (uint64_t)slen) {
                    if (ch->loop) { ch->pos = 0; i = 0; } else { ch->id = 0; break; }
                }
                int32_t v = (int32_t)(((int64_t)((int)pcm[i] - 128) * 256 * ch->vol / 32767) * m->cat_gain[ch->cat] / 100);
                accl[k] += v * gl / 256; accr[k] += v * gr / 256;
                ch->pos += step;
            }
        }
        for (int k = 0; k < len; k++) { lr[2 * (base + k)] = soft_clip(accl[k]); lr[2 * (base + k) + 1] = soft_clip(accr[k]); }
    }
}
/* Bruit de lecteur de disquette, synthétisé (aucun échantillon) : rafales de pas du moteur de la tête (clics secs à
   80..200 par seconde), entrecoupées de silences où ronronne le moteur de rotation */
void music_floppy(Music *m, int ms) { if (m) { m->fl_left = ms; m->fl_seg = 0; m->fl_rng = 0x1234567u; m->fl_env = 0; } }
static void floppy_mix(Music *m, int16_t *lr, int n, int rate)
{
    if (!m || m->fl_left <= 0) return;
    for (int k = 0; k < n; k++) {
        if (m->fl_seg <= 0) {                          /* nouveau segment : rafale de pas ou pause */
            m->fl_rng = m->fl_rng * 1664525u + 1013904223u;
            m->fl_on = !m->fl_on;
            m->fl_seg = rate * (m->fl_on ? 120 + (int)(m->fl_rng >> 24) % 300 : 60 + (int)(m->fl_rng >> 25) % 250) / 1000;
            m->fl_step = rate / (80 + (int)((m->fl_rng >> 16) & 127));
            m->fl_click = 0;
        }
        m->fl_seg--;
        float v = 0.0f;
        if (m->fl_on) {
            if (m->fl_click-- <= 0) { m->fl_click = m->fl_step; m->fl_env = 1.0f; }
            m->fl_rng = m->fl_rng * 1664525u + 1013904223u;
            float noise = (float)(int32_t)m->fl_rng / 2147483648.0f;
            v += m->fl_env * (0.55f * noise + 0.45f * (m->fl_env > 0.6f ? 1.0f : -0.5f));
            m->fl_env *= 0.93f;
        }
        m->fl_ph += 2.0f * 3.14159265f * 47.0f / (float)rate;   /* moteur de rotation */
        if (m->fl_ph > 6.2831853f) m->fl_ph -= 6.2831853f;
        v += 0.05f * sinf(m->fl_ph);
        int s = (int)(v * 7000.0f);
        for (int c = 0; c < 2; c++) { int x = lr[2 * k + c] + s; lr[2 * k + c] = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x); }
    }
    m->fl_left -= n * 1000 / rate;
}

void music_render_stereo(Music *m, int16_t *lr, int n, int rate)
{
    static int16_t mono[8192];
    memset(lr, 0, sizeof *lr * (size_t)n * 2);
    if (!m) return;
    for (int base = 0; base < n; base += 8192) {
        int len = n - base < 8192 ? n - base : 8192;
        memset(mono, 0, sizeof *mono * (size_t)len);
        if (m->mode == MUSIC_FM && m->have_bnk) fm_render(m, mono, len, rate);
        sfx_mix_st(m, mono, lr + 2 * base, len, rate);
        floppy_mix(m, lr + 2 * base, len, rate);
    }
}
void music_sfx_at(Music *m, int id, int once, int pan, int att)
{
    if (!m) return;
    L(m); m->next_pan = pan < -127 ? -127 : pan > 127 ? 127 : pan; m->next_att = att < 0 ? 0 : att > 256 ? 256 : att; U(m);
    music_sfx_cat(m, id, once, MUSIC_CAT_SFX);
    L(m); m->next_pan = 0; m->next_att = 256; U(m);
}

void music_sfx_set_gain(Music *m, int pct) { music_set_cat_gain(m, MUSIC_CAT_SFX, pct); }
int  music_sfx_gain(const Music *m) { return music_cat_gain(m, MUSIC_CAT_SFX); }

void music_sfx(Music *m, int id, int once) { music_sfx_cat(m, id, once, MUSIC_CAT_SFX); }
void music_sfx_cat(Music *m, int id, int once, int cat)
{
    if (cat < MUSIC_CAT_SFX || cat >= MUSIC_NCAT) cat = MUSIC_CAT_SFX;
    if (!m || !m->sfx_on) return;
    const uint8_t *pcm;
    if (!snd_len(m, id, &pcm)) return;
    L(m);
    int free_c = -1;
    for (int c = 0; c < 32; c++) {
        if (once && m->sc[c].id == id) { U(m); return; }
        if (!m->sc[c].id && free_c < 0) free_c = c;
    }
    if (free_c >= 0) m->sc[free_c] = (SfxChan){ id, 0, once, 0, 0x7FFF, 0x7FFF, cat, m->next_pan, m->next_att };
    m->next_pan = 0; m->next_att = 256;
    if (free_c >= 0 && getenv("OTP_SNDLOG")) fprintf(stderr, "son %d %s\n", id, m->snd.e[id].name);   /* diagnostic */
    U(m);
}

void music_sfx_loop(Music *m, int id, int vol)
{
    if (!m) return;
    L(m);
    int tgt = vol * 0x7FFF / 127, found = 0, free_c = -1;
    for (int c = 0; c < 32; c++) {
        if (m->sc[c].id == id && m->sc[c].loop) { m->sc[c].target = tgt; found = 1; }
        if (!m->sc[c].id && free_c < 0) free_c = c;
    }
    if (!found && vol > 0 && m->sfx_on && free_c >= 0) m->sc[free_c] = (SfxChan){ id, 1, 0, 0, 0, tgt, MUSIC_CAT_AMB, 0, 256 };
    if (!found && vol > 0 && m->sfx_on && free_c >= 0 && getenv("OTP_SNDLOG")) fprintf(stderr, "boucle %d %s\n", id, m->snd.n > id ? m->snd.e[id].name : "?");
    U(m);
}

/* 0x80568 → 0x805A4 : boucle avec fondu vers vol (0..127). Déjà en cours : le fondu ne fait que monter (0x803E0 :
   +0x200 tous les 1/20 s jusqu'à vol × 256), le volume ne baisse pas. Sinon, voie neuve jouée au volume 0x4100 (moitié)
   et, si vol vaut 0, laissée ainsi. C'est le bruit de foule à l'ouverture du parc (0x20FF5). */
void music_sfx_loop_open(Music *m, int id, int vol)
{
    if (!m || !m->sfx_on) return;
    const uint8_t *pcm;
    if (!snd_len(m, id, &pcm)) return;
    L(m);
    /* 0x80568(…, 3, volume) → 0x805A4 : la boucle monte vers le volume donné (0xBED58, ici celui de la foule 0xB14B4) ;
       parc vide → volume 0, on n'entend rien. Le remake partait d'au moins la moitié du volume : foule à l'ouverture
       d'un parc encore vide */
    int tgt = vol > 0 ? vol * 0x7FFF / 127 : 0, free_c = -1;
    for (int c = 0; c < 32; c++) {
        if (m->sc[c].id == id && m->sc[c].loop) { m->sc[c].target = tgt > m->sc[c].vol ? tgt : m->sc[c].vol; U(m); return; }
        if (!m->sc[c].id && free_c < 0) free_c = c;
    }
    if (free_c >= 0 && tgt > 0) m->sc[free_c] = (SfxChan){ id, 1, 0, 0, 0, tgt, MUSIC_CAT_AMB, 0, 256 };
    U(m);
}

/* INTRO.EXE (0x13A60 / 0x13B80, ordres B et E de son script) : data/music<n>-<v> et data/snds<n>-<q> */
void music_set_bank(Music *m, int bank)
{
    if (!m || bank == m->bank) return;
    Archive a0 = { 0 }, a2 = { 0 }, sd = { 0 };
    archive_load(&a0, m->dir, bank, 0); archive_load(&a2, m->dir, bank, 2); snd_load(&sd, m->dir, bank);
    silence(m);
    L(m);
    m->song = 0; m->cur = NULL;
    for (int c = 0; c < 32; c++) m->sc[c].id = 0;
    Archive o0 = m->arc[0], o2 = m->arc[2], os = m->snd;
    m->arc[0] = a0; m->arc[2] = a2; m->snd = sd; m->bank = bank;
    U(m);
    archive_free(&o0); archive_free(&o2); archive_free(&os);
}
int music_bank(const Music *m) { return m ? m->bank : 0; }

void music_sfx_stop(Music *m, int id)
{
    if (!m) return;
    L(m); for (int c = 0; c < 32; c++) if (m->sc[c].id == id) m->sc[c].id = 0; U(m);
}

void music_sfx_stop_all(Music *m)
{
    if (!m) return;
    L(m); for (int c = 0; c < 32; c++) m->sc[c].id = 0; U(m);
}

void music_sfx_enable(Music *m, int on) { if (m) { if (!on) music_sfx_stop_all(m); m->sfx_on = on; } }
int  music_sfx_enabled(const Music *m) { return m && m->sfx_on; }
