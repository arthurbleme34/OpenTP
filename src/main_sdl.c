/* OpenTP - frontal SDL2 : fenêtre, entrées, rendu du monde et de l'interface.
   Textes en polices TTF du système (SDL2_ttf) si disponible, sinon police bitmap. */
#include "game.h"
#include "music.h"
#include "setup.h"
#include "i18n.h"
#include <SDL.h>
#ifdef OTP_HAVE_TTF
#include <SDL_ttf.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SDL_Renderer *ren;

/* ---------------------------------------------------------------- son */
static SDL_AudioDeviceID audio_dev;
static int audio_rate = 44100, audio_ch = 1;
static void audio_cb(void *ud, Uint8 *stream, int len)
{
    if (audio_ch == 2) music_render_stereo((Music *)ud, (int16_t *)stream, len / 4, audio_rate);   /* son positionnel possible */
    else music_render((Music *)ud, (int16_t *)stream, len / 2, audio_rate);
}
static void audio_lock(void *ctx) { (void)ctx; if (audio_dev) SDL_LockAudioDevice(audio_dev); }
static void audio_unlock(void *ctx) { (void)ctx; if (audio_dev) SDL_UnlockAudioDevice(audio_dev); }
#ifdef __APPLE__
void *mac_midi_open(void);
void  mac_midi_close(void *ctx);
void  mac_midi_send(void *ctx, uint8_t st, uint8_t d1, uint8_t d2);
#endif
#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#elif defined(_WIN32)
#include <windows.h>
#endif
/* hauteur du curseur du système, en points (Mac : taille réglée dans Accessibilité > Affichage > Pointeur) */
static float os_cursor_pts(void)
{
#ifdef __APPLE__
    float k = 1.0f;
    CFPropertyListRef v = CFPreferencesCopyAppValue(CFSTR("mouseDriverCursorSize"), CFSTR("com.apple.universalaccess"));
    if (v) { if (CFGetTypeID(v) == CFNumberGetTypeID()) CFNumberGetValue((CFNumberRef)v, kCFNumberFloatType, &k); CFRelease(v); }
    if (k < 1.0f) k = 1.0f;
    return 24.0f * k;
#elif defined(_WIN32)
    int h = GetSystemMetrics(SM_CYCURSOR);
    return h > 0 ? h * 0.75f : 24.0f;
#else
    const char *e = getenv("XCURSOR_SIZE");
    return e && atoi(e) > 0 ? (float)atoi(e) : 24.0f;
#endif
}
static float hidpi = 1.0f;          /* pixels réels par unité d'interface (K) */
static float ui_scale = 1.0f;       /* unités d'interface par point de fenêtre (< 1 : petite fenêtre) */

/* ---------------------------------------------------------------- textes */
#ifdef OTP_HAVE_TTF
static const char *FONT_PATHS[2][8] = {
    { "/System/Library/Fonts/Geneva.ttf", "/System/Library/Fonts/Supplemental/Verdana.ttf", "/System/Library/Fonts/Supplemental/Arial.ttf",
      "/System/Library/Fonts/Helvetica.ttc", "/Library/Fonts/Arial.ttf",
      "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "C:/Windows/Fonts/segoeui.ttf", NULL },
    { "/System/Library/Fonts/Supplemental/Arial Narrow Bold.ttf", "/System/Library/Fonts/Supplemental/Arial Rounded Bold.ttf", "/System/Library/Fonts/Supplemental/Verdana Bold.ttf",
      "/System/Library/Fonts/Supplemental/Arial Bold.ttf", "/Library/Fonts/Arial Bold.ttf",
      "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "C:/Windows/Fonts/segoeuib.ttf", NULL },
};
static const char *font_file[2];
static struct { int px; TTF_Font *f; } fonts[2][24];
static int nfonts[2];

static TTF_Font *get_font(int which, int px)
{
    if (!font_file[which]) return NULL;
    for (int i = 0; i < nfonts[which]; i++) if (fonts[which][i].px == px) return fonts[which][i].f;
    if (nfonts[which] >= 24) {                     /* cache plein (redimensionnements) : on repart de zéro */
        for (int i = 0; i < nfonts[which]; i++) TTF_CloseFont(fonts[which][i].f);
        nfonts[which] = 0;
    }
    TTF_Font *f = TTF_OpenFont(font_file[which], px);
    if (f) { fonts[which][nfonts[which]].px = px; fonts[which][nfonts[which]++].f = f; }
    return f;
}

typedef struct { char text[120]; int size, font; uint32_t color; SDL_Texture *tex; int w, h; unsigned last; } TextEntry;
#define TCACHE 512
static TextEntry tcache[TCACHE];
static unsigned tclock;

static TextEntry *text_tex(const char *s, int size, int font, uint32_t color)
{
    tclock++;
    TextEntry *lru = &tcache[0];
    for (int i = 0; i < TCACHE; i++) {
        TextEntry *e = &tcache[i];
        if (e->tex && e->size == size && e->font == font && e->color == color && !strcmp(e->text, s)) { e->last = tclock; return e; }
        if (!e->tex || e->last < lru->last) lru = e;
    }
    TTF_Font *f = get_font(font, (int)(size * hidpi + 0.5f));
    if (!f) return NULL;
    SDL_Color c = { (Uint8)(color >> 16), (Uint8)(color >> 8), (Uint8)color, 255 };
    SDL_Surface *surf = TTF_RenderUTF8_Blended(f, s, c);
    if (!surf) return NULL;
    if (lru->tex) SDL_DestroyTexture(lru->tex);
    lru->tex = SDL_CreateTextureFromSurface(ren, surf);
    SDL_SetTextureAlphaMod(lru->tex, (Uint8)(color >> 24));
    lru->w = surf->w; lru->h = surf->h;
    SDL_FreeSurface(surf);
    snprintf(lru->text, sizeof lru->text, "%s", s);
    lru->size = size; lru->font = font; lru->color = color; lru->last = tclock;
    return lru;
}

static void text_flush(void)
{
    for (int i = 0; i < TCACHE; i++) if (tcache[i].tex) { SDL_DestroyTexture(tcache[i].tex); tcache[i].tex = NULL; }
}

static int ttf_measure(void *ctx, const char *s, int size, int font)
{
    (void)ctx;
    TTF_Font *f = get_font(font, (int)(size * hidpi + 0.5f));
    int w = 0, h = 0;
    if (!f || TTF_SizeUTF8(f, s, &w, &h)) return ui_bitmap_measure(NULL, s, size, font);
    return (int)(w / hidpi + 0.5f);
}
#endif

static uint32_t plot_color;
static void plot(void *ctx, int x, int y, int w, int h)
{
    (void)ctx;
    SDL_FRect r = { x * hidpi, y * hidpi, w * hidpi, h * hidpi };
    SDL_SetRenderDrawColor(ren, (Uint8)(plot_color >> 16), (Uint8)(plot_color >> 8), (Uint8)plot_color, (Uint8)(plot_color >> 24));
    SDL_RenderFillRectF(ren, &r);
}

static void draw_text(const UiCmd *c, int use_ttf)
{
#ifdef OTP_HAVE_TTF
    if (use_ttf) {
        TextEntry *e = text_tex(c->text, c->size, c->font, c->color);
        if (e) {
            float w = e->w / hidpi, h = e->h / hidpi;
            float x = c->align == ALIGN_CENTER ? c->x - w / 2 : c->align == ALIGN_RIGHT ? c->x - w : c->x;
            SDL_FRect dst = { (float)(int)(x * hidpi + 0.5f), (float)(int)((c->y - (h - c->size) / 2 - 1) * hidpi + 0.5f), (float)e->w, (float)e->h };
            SDL_RenderCopyF(ren, e->tex, NULL, &dst);
            return;
        }
    }
#endif
    (void)use_ttf;
    int w = ui_bitmap_measure(NULL, c->text, c->size, c->font);
    int x = c->align == ALIGN_CENTER ? c->x - w / 2 : c->align == ALIGN_RIGHT ? c->x - w : c->x;
    plot_color = c->color;
    ui_bitmap_text(c->text, x, c->y, c->size, plot, NULL);
}

/* rectangle arrondi (dégradé vertical facultatif), tracé en pixels réels ligne par ligne :
   coins lisses et dégradés sans paliers, quelle que soit la taille de la fenêtre */
static void fill_round(int ux, int uy, int uw, int uh, int ur, uint32_t c, uint32_t c2)
{
    int x = (int)(ux * hidpi + 0.5f), y = (int)(uy * hidpi + 0.5f);
    int w = (int)((ux + uw) * hidpi + 0.5f) - x, h = (int)((uy + uh) * hidpi + 0.5f) - y;
    float r = ur * hidpi;
    if (w <= 0 || h <= 0) return;
    if (r * 2 > h) r = h / 2.0f;
    if (r * 2 > w) r = w / 2.0f;
    if (r < 1 && !c2) {
        SDL_SetRenderDrawColor(ren, (Uint8)(c >> 16), (Uint8)(c >> 8), (Uint8)c, (Uint8)(c >> 24));
        SDL_Rect q = { x, y, w, h }; SDL_RenderFillRect(ren, &q); return;
    }
    int ri = (int)(r + 0.5f);
    if (!c2) {                                   /* uni : un grand rectangle + les lignes des coins */
        SDL_SetRenderDrawColor(ren, (Uint8)(c >> 16), (Uint8)(c >> 8), (Uint8)c, (Uint8)(c >> 24));
        SDL_Rect mid = { x, y + ri, w, h - 2 * ri }; SDL_RenderFillRect(ren, &mid);
    }
    for (int j = 0; j < h; j++) {
        int inner = j >= ri && j < h - ri;
        if (!c2 && inner) continue;
        float inset = 0;
        if (!inner) { float dy = (j < ri ? ri - j : j - (h - ri - 1)) - 0.5f; float t = r * r - dy * dy; inset = r - (t > 0 ? SDL_sqrtf(t) : 0); }
        uint32_t col = c;
        if (c2) {
            float t = h > 1 ? (float)j / (h - 1) : 0; col = 0;
            for (int k = 0; k < 32; k += 8) { int a = (c >> k) & 255, b = (c2 >> k) & 255; col |= (uint32_t)(a + (b - a) * t + 0.5f) << k; }
        }
        SDL_SetRenderDrawColor(ren, (Uint8)(col >> 16), (Uint8)(col >> 8), (Uint8)col, (Uint8)(col >> 24));
        SDL_FRect line = { x + inset, (float)(y + j), w - 2 * inset, 1 };
        if (line.w > 0) SDL_RenderFillRectF(ren, &line);
    }
}

static int map_key(SDL_Keycode k)
{
    switch (k) {
    case SDLK_LEFT: return K_LEFT;  case SDLK_RIGHT: return K_RIGHT;
    case SDLK_UP: return K_UP;      case SDLK_DOWN: return K_DOWN;
    case SDLK_TAB: return K_TAB;    case SDLK_RETURN: return K_ENTER;
    case SDLK_ESCAPE: return K_ESC; case SDLK_SPACE: return K_SPACE;
    case SDLK_1: return K_1; case SDLK_2: return K_2; case SDLK_3: return K_3; case SDLK_4: return K_4;
    case SDLK_p: return K_P; case SDLK_f: return K_F; case SDLK_o: return K_O; case SDLK_r: return K_R;
    case SDLK_F8: return K_F8; case SDLK_F9: return K_F9; case SDLK_HOME: return K_HOME; case SDLK_END: return K_END;
    case SDLK_PAGEUP: return K_PGUP; case SDLK_PAGEDOWN: return K_PGDN;
    case SDLK_SLASH: case SDLK_KP_DIVIDE: return K_SLASH; case SDLK_m: return K_M; case SDLK_n: return K_N;
    case SDLK_s: return K_S; case SDLK_l: return K_L; case SDLK_b: return K_B; case SDLK_t: return K_T;
    case SDLK_c: return K_C; case SDLK_h: return K_H; case SDLK_z: return K_Z; case SDLK_8: case SDLK_KP_8: return K_8;
    case SDLK_LEFTBRACKET: return K_LBR; case SDLK_RIGHTBRACKET: return K_RBR;
    case SDLK_F1: return K_F1; case SDLK_F2: return K_F2; case SDLK_F3: return K_F3; case SDLK_F4: return K_F4;
    case SDLK_F5: return K_F5; case SDLK_F6: return K_F6; case SDLK_F7: return K_F7;
    case SDLK_PLUS: case SDLK_KP_PLUS: case SDLK_EQUALS: return K_PLUS;
    case SDLK_MINUS: case SDLK_KP_MINUS: return K_MINUS;
    default: return -1;
    }
}

/* commandes d'interface → écran (images : textures gardées d'une image à l'autre) */
static void draw_cmds(Ui *u, int use_ttf, SDL_Texture **imgtex, int *texrev)
{
    for (int i = 0; i < u->ncmds; i++) {
        const UiCmd *c = &u->cmds[i];
        if (c->type == UC_RECT) fill_round(c->x, c->y, c->w, c->h, c->radius, c->color, c->color2);
        else if (c->type == UC_TEXT) draw_text(c, use_ttf);
        else if (c->type == UC_IMAGE && c->image >= 0 && c->image < u->nimages) {
            if (imgtex[c->image] && texrev[c->image] != u->img_rev[c->image]) {
                const ImageRGBA *im = &u->images[c->image];
                SDL_UpdateTexture(imgtex[c->image], NULL, im->px, im->w * 4);
                texrev[c->image] = u->img_rev[c->image];
            }
            if (!imgtex[c->image]) {
                const ImageRGBA *im = &u->images[c->image];
                imgtex[c->image] = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, im->w, im->h);
                SDL_UpdateTexture(imgtex[c->image], NULL, im->px, im->w * 4);
                SDL_SetTextureBlendMode(imgtex[c->image], SDL_BLENDMODE_BLEND); texrev[c->image] = u->img_rev[c->image];
            }
            SDL_Rect dst = { (int)(c->x * hidpi + 0.5f), (int)(c->y * hidpi + 0.5f), (int)(c->w * hidpi + 0.5f), (int)(c->h * hidpi + 0.5f) };
            SDL_RenderCopy(ren, imgtex[c->image], NULL, &dst);
        } else if (c->type == UC_TILE && c->image >= 0 && c->image < u->nimages) {   /* mosaïque, découpée au rectangle */
            const ImageRGBA *im = &u->images[c->image];
            if (!imgtex[c->image]) {
                imgtex[c->image] = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, im->w, im->h);
                SDL_UpdateTexture(imgtex[c->image], NULL, im->px, im->w * 4);
                SDL_SetTextureBlendMode(imgtex[c->image], SDL_BLENDMODE_BLEND); texrev[c->image] = u->img_rev[c->image];
            }
            SDL_Rect clip = { (int)(c->x * hidpi + 0.5f), (int)(c->y * hidpi + 0.5f), (int)(c->w * hidpi + 0.5f), (int)(c->h * hidpi + 0.5f) };
            SDL_RenderSetClipRect(ren, &clip);
            int tw = im->w * c->size, th = im->h * c->size;
            for (int ty = 0; ty < c->h; ty += th) for (int tx = 0; tx < c->w; tx += tw) {
                SDL_Rect d = { (int)((c->x + tx) * hidpi + 0.5f), (int)((c->y + ty) * hidpi + 0.5f), (int)(tw * hidpi + 0.5f), (int)(th * hidpi + 0.5f) };
                SDL_RenderCopy(ren, imgtex[c->image], NULL, &d);
            }
            SDL_RenderSetClipRect(ren, NULL);
        }
    }
}

/* langue avant le chargement du jeu : celle des réglages, sinon celle du système */
static int start_lang(const char *cfg)
{
    FILE *f = fopen(cfg, "r");
    if (f) {
        char line[256]; int v, lang = -1;
        while (fgets(line, sizeof line, f)) if (sscanf(line, "langue=%d", &v) == 1) lang = v;
        fclose(f);
        if (lang >= 0 && lang < TR__COUNT) return lang;
    }
#if SDL_VERSION_ATLEAST(2, 0, 14)
    SDL_Locale *loc = SDL_GetPreferredLocales();
    if (loc) { int l = setup_lang_from_locale(loc[0].language); SDL_free(loc); return l; }
#endif
    return TR_EN;
}

/* Premier lancement (comme CorsixTH) : le joueur montre le dossier de Theme Park. Renvoie 0 s'il quitte. */
static int setup_loop(SDL_Window *win, int use_ttf, char *datadir, size_t n)
{
    static SetupState st; static Ui su;
    setup_init(&st, NULL);
    int keep = ui_theme; ui_theme = THEME_PIXEL;
#ifdef OTP_HAVE_TTF
    if (use_ttf) su.measure = ttf_measure;
#endif
    SDL_Texture *imgtex[1] = { 0 }; int texrev[1] = { 0 };
    for (;;) {
        int ow, oh, pw, ph;
        SDL_GetRendererOutputSize(ren, &ow, &oh); SDL_GetWindowSize(win, &pw, &ph);
        ui_w = pw < 800 ? 800 : pw; ui_h = ph < 500 ? 500 : ph;
        ui_scale = (float)ui_w / (pw > 0 ? pw : 1);
        float k = (float)ow / ui_w; k = (int)(k * 8 + 0.5f) / 8.0f;
#ifdef OTP_HAVE_TTF
        if (k != hidpi) text_flush();
#endif
        hidpi = k;
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            switch (ev.type) {
            case SDL_QUIT: ui_theme = keep; return 0;
            case SDL_MOUSEMOTION: su.mx = (int)(ev.motion.x * ui_scale); su.my = (int)(ev.motion.y * ui_scale); break;
            case SDL_MOUSEBUTTONDOWN:
                su.mx = (int)(ev.button.x * ui_scale); su.my = (int)(ev.button.y * ui_scale);
                if (ev.button.button == SDL_BUTTON_LEFT) { su.down |= 1; su.pressed = 1; }
                break;
            case SDL_MOUSEBUTTONUP: if (ev.button.button == SDL_BUTTON_LEFT) { su.down &= ~1; su.released = 1; } break;
            case SDL_MOUSEWHEEL: su.wheel += ev.wheel.y; break;
            case SDL_KEYDOWN: if (ev.key.keysym.sym == SDLK_ESCAPE) { ui_theme = keep; return 0; } break;
            case SDL_DROPFILE: setup_goto(&st, ev.drop.file); SDL_free(ev.drop.file); break;
            }
        }
        ui_begin(&su);
        int done = setup_frame(&st, &su);
        su.pressed = su.released = su.wheel = 0;
        if (st.quit) { ui_theme = keep; return 0; }
        if (done) { snprintf(datadir, n, "%s", st.found); ui_theme = keep; return 1; }
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255); SDL_RenderClear(ren);
        draw_cmds(&su, use_ttf, imgtex, texrev);
        SDL_RenderPresent(ren);
        SDL_Delay(16);
    }
}

int main(int argc, char **argv)
{
    static Game g;
    if (SDL_Init(SDL_INIT_VIDEO) != 0) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    char pref[1024] = "", cfg[1100], sav[1100];
    { char *pp = SDL_GetPrefPath("OpenTP", "OpenTP"); if (pp) { snprintf(pref, sizeof pref, "%s", pp); SDL_free(pp); } }
    {   /* le projet s'est appelé OpenThemePark puis OpenPark : réglages et sauvegardes de l'ancien dossier repris une fois */
        static const char *OLD[2] = { "OpenPark", "OpenThemePark" };
        char a1[1200], b1[1200];
        snprintf(a1, sizeof a1, "%sreglages.cfg", pref);
        FILE *t = pref[0] ? fopen(a1, "rb") : NULL;
        if (t) fclose(t);
        else for (int o = 0; o < 2 && pref[0]; o++) {
            char oldp[1100] = "", *k = strstr(pref, "OpenTP"), *k2 = k ? strstr(k + 6, "OpenTP") : NULL;
            if (!k2) break;
            snprintf(oldp, sizeof oldp, "%.*s%s%.*s%s%s", (int)(k - pref), pref, OLD[o], (int)(k2 - k - 6), k + 6, OLD[o], k2 + 6);
            snprintf(a1, sizeof a1, "%sreglages.cfg", oldp);
            if (!(t = fopen(a1, "rb"))) continue;
            fclose(t);
            for (int n = -2; n <= 9; n++) {                 /* −2 : reglages.cfg, −1 : partie.sav, 1..9 : partieN.sav */
                if (n == 0) continue;
                const char *nm = n == -2 ? "reglages.cfg" : n == -1 ? "partie.sav" : NULL; char nb[32];
                if (!nm) { snprintf(nb, sizeof nb, "partie%d.sav", n); nm = nb; }
                snprintf(a1, sizeof a1, "%s%s", oldp, nm); snprintf(b1, sizeof b1, "%s%s", pref, nm);
                FILE *fi = fopen(a1, "rb"); if (!fi) continue;
                FILE *fo = fopen(b1, "wb"); char buf[8192]; size_t r;
                if (fo) { while ((r = fread(buf, 1, sizeof buf, fi)) > 0) fwrite(buf, 1, r, fo); fclose(fo); }
                fclose(fi);
            }
            break;
        }
    }
    snprintf(cfg, sizeof cfg, "%sreglages.cfg", pref); snprintf(sav, sizeof sav, "%spartie.sav", pref);
    tr_lang = start_lang(cfg);

    /* dossier DATA du jeu : argument, puis réglages, puis recherche automatique, sinon l'écran de premier lancement */
    static char datadir[1024], tmp[1024];
    int found = argc > 1 && setup_find_data(argv[1], datadir, sizeof datadir);
    int cr = found ? 0 : setup_cfg_read(cfg, tmp, sizeof tmp);
    if (cr > 0) found = setup_find_data(tmp, datadir, sizeof datadir);
    if (!found && cr >= 0) { char *bp = SDL_GetBasePath(); found = setup_autodetect(bp, datadir, sizeof datadir); SDL_free(bp); }

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    SDL_SetHint("SDL_MOUSE_FOCUS_CLICKTHROUGH", "1");   /* le 1er clic sur la fenêtre compte */
    SDL_Window *win = SDL_CreateWindow("OpenTP", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       UI_W, UI_H, SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    ren = win ? SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC) : NULL;
    if (!win || !ren) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    SDL_SetWindowMinimumSize(win, 800, 500);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);

    int use_ttf = 0;
#ifdef OTP_HAVE_TTF
    if (TTF_Init() == 0) {
        for (int k = 0; k < 2; k++)
            for (int i = 0; FONT_PATHS[k][i]; i++) {
                SDL_RWops *rw = SDL_RWFromFile(FONT_PATHS[k][i], "rb");
                if (rw) { SDL_RWclose(rw); font_file[k] = FONT_PATHS[k][i]; break; }
            }
        if (!font_file[1]) font_file[1] = font_file[0];
        if (!font_file[0]) font_file[0] = font_file[1];
        use_ttf = font_file[0] != NULL;
    }
    if (!use_ttf) fprintf(stderr, "Aucune police TTF trouvée : police bitmap de secours.\n");
#else
    fprintf(stderr, "Compilé sans SDL2_ttf : police bitmap de secours (brew install sdl2_ttf).\n");
#endif

    for (;;) {
        if (!found && !setup_loop(win, use_ttf, datadir, sizeof datadir)) { SDL_DestroyRenderer(ren); SDL_DestroyWindow(win); SDL_Quit(); return 0; }
        int r = game_init(&g, datadir);
        if (!r) break;
        char m[1300]; snprintf(m, sizeof m, "%s\n%s", T("Pas de Theme Park dans ce dossier."), datadir);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "OpenTP", m, win);
        found = 0;                                     /* fichiers illisibles : on redemande */
    }
    setup_cfg_write(cfg, datadir);                     /* retenu pour les prochains lancements */
    ui_w = UI_REF_W; ui_h = UI_REF_H;
    game_set_save_path(&g, sav);
    if (use_ttf) {
#ifdef OTP_HAVE_TTF
        g.ui.measure = ttf_measure;
#endif
    }

    /* Musique : synthé FM (fil audio SDL) et, sur Mac, synthé MIDI du système */
    void *midi = NULL;
    if (g.music) {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
            SDL_AudioSpec want, have;
            SDL_zero(want);
            want.freq = 44100; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024;
            want.callback = audio_cb; want.userdata = g.music;
            audio_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
            if (audio_dev) { audio_rate = have.freq; audio_ch = have.channels == 2 ? 2 : 1; music_set_lock(g.music, audio_lock, audio_unlock, NULL); SDL_PauseAudioDevice(audio_dev, 0); }
            else fprintf(stderr, "Son : %s\n", SDL_GetError());
        }
#ifdef __APPLE__
        midi = mac_midi_open();
        if (midi) music_set_midi_sink(g.music, mac_midi_send, midi);
#endif
    }
    game_settings_load(&g);                            /* aussi sans son (avant : seulement si la musique était là) */
    (void)midi;
    SDL_StartTextInput();                /* champs de saisie (nom du parc…) */
    SDL_Texture *world = NULL;
    int tex_w = 0, tex_h = 0;
    Uint32 *argb = NULL;

    SDL_Texture *imgtex[UI_MAX_IMAGES] = { 0 }; int texrev[UI_MAX_IMAGES] = { 0 };
    Uint32 next = SDL_GetTicks();

    while (!g.quit) {
        /* l'interface suit la taille de la fenêtre : 1 unité = 1 point (réduite seulement si la fenêtre
           est plus petite que 1180 x 740), et tout est tracé en pixels réels (Retina compris) */
        int ow, oh, pw, ph;
        SDL_GetRendererOutputSize(ren, &ow, &oh);
        SDL_GetWindowSize(win, &pw, &ph);
        if (pw < 1) pw = 1;
        if (ph < 1) ph = 1;
        /* taille de l'interface (Options, thème OpenTP) : 1 unité = f points, sans descendre sous 960 × 600 unités */
        float f = g.legacy ? 1.0f : game_ui_zoom(&g) / 100.0f, mw = f > 1.0f ? 960.0f : 1180.0f, mh = f > 1.0f ? 600.0f : 740.0f;
        float sc = f;
        if (pw / sc < mw) sc = pw / mw;
        if (ph / sc < mh && ph / mh < sc) sc = ph / mh;
        if (sc > f) sc = f;
        int uw = (int)(pw / sc + 0.5f), uh = (int)(ph / sc + 0.5f);
        game_resize(&g, uw, uh);
        ui_scale = (float)UI_W / pw;
        float k = (float)ow / UI_W;
        k = (int)(k * 8 + 0.5f) / 8.0f;               /* arrondi au 1/8 : moins de tailles de police */
        if (k != hidpi) {
#ifdef OTP_HAVE_TTF
            text_flush();
#endif
            hidpi = k;
        }
        if (!world || tex_w != WORLD_W || tex_h != WORLD_H) {
            if (world) SDL_DestroyTexture(world);
            world = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, WORLD_W, WORLD_H);
            tex_w = WORLD_W; tex_h = WORLD_H;
            free(argb); argb = malloc(sizeof *argb * (size_t)tex_w * (size_t)tex_h);
            if (!world || !argb) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
        }

        if (g.open_saves) {                            /* « Ouvrir le dossier des sauvegardes » (fenêtre Charger / Sauver) */
            g.open_saves = 0;
            char url[1200]; snprintf(url, sizeof url, "file://%s", pref);
#if SDL_VERSION_ATLEAST(2, 0, 14)
            SDL_OpenURL(url);
#endif
        }
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            switch (ev.type) {
            case SDL_QUIT: g.quit = 1; break;
            case SDL_WINDOWEVENT:
                if (ev.window.event == SDL_WINDOWEVENT_LEAVE || ev.window.event == SDL_WINDOWEVENT_FOCUS_LOST) g.mouse_out = 1;
                else if (ev.window.event == SDL_WINDOWEVENT_ENTER || ev.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) g.mouse_out = 0;
                break;
            case SDL_KEYDOWN:
                if (ev.key.keysym.sym == SDLK_BACKSPACE) g.ui.backspace++;   /* répétition comprise */
                {
                    SDL_Keymod km = SDL_GetModState();
                    g.kmod = (km & KMOD_SHIFT ? 1 : 0) | (km & KMOD_CTRL ? 2 : 0) | (km & KMOD_ALT ? 4 : 0);
                    int k = map_key(ev.key.keysym.sym);   /* répétition du clavier : seulement le volume */
                    if (!ev.key.repeat || k == K_LBR || k == K_RBR)
                        game_key(&g, k, 1);
                }
                break;
            case SDL_TEXTINPUT: {
                size_t n = strlen(g.ui.typed), m = strlen(ev.text.text);
                if (n + m < sizeof g.ui.typed) memcpy(g.ui.typed + n, ev.text.text, m + 1);
                break;
            }
            case SDL_KEYUP: game_key(&g, map_key(ev.key.keysym.sym), 0); break;
            case SDL_MOUSEMOTION: g.ui.mx = (int)(ev.motion.x * ui_scale); g.ui.my = (int)(ev.motion.y * ui_scale); break;
            case SDL_MOUSEBUTTONDOWN:
                g.ui.mx = (int)(ev.button.x * ui_scale); g.ui.my = (int)(ev.button.y * ui_scale);
                if (ev.button.button == SDL_BUTTON_LEFT) { g.ui.down |= 1; g.ui.pressed = 1; }
                if (ev.button.button == SDL_BUTTON_RIGHT) { g.ui.down |= 2; g.ui.rpressed = 1; }
                break;
            case SDL_MOUSEBUTTONUP:
                if (ev.button.button == SDL_BUTTON_LEFT) { g.ui.down &= ~1; g.ui.released = 1; }
                if (ev.button.button == SDL_BUTTON_RIGHT) g.ui.down &= ~2;
                break;
            case SDL_MOUSEWHEEL: g.ui.wheel += ev.wheel.y - ev.wheel.x; break;
            }
        }

        /* jeu à 30 images/s, affichage à la fréquence de l'écran */
        Uint32 now = SDL_GetTicks();
        if ((Sint32)(now - next) >= 0) {
            game_frame(&g);
            /* les clics ne sont effacés qu'une fois lus par le jeu */
            g.ui.pressed = g.ui.released = g.ui.rpressed = g.ui.wheel = 0;
            g.ui.typed[0] = 0; g.ui.backspace = 0;
            next += 1000 / 30;
            if ((Sint32)(now - next) > 200) next = now;
        } else {
            SDL_Delay(1);
            continue;
        }

        {   /* pointeur d'origine (MPOINTER) en curseur système : refait si l'image, la taille ou la palette change */
            static SDL_Cursor *cur = NULL; static int cur_i = -1, cur_k = 0, os_tick = 0; static uint32_t cur_h = 0; static float os_pts = 24.0f;
            int pi = game_pointer(&g);
            if (os_tick-- <= 0) { os_pts = os_cursor_pts(); os_tick = 60; }   /* relu toutes les 2 s : suit le réglage du système */
            int pk = (int)(os_pts / 12.0f + 0.5f);          /* image de 16 points × pk : 2 pour le curseur standard (24 points) */
            if (pk < 1) pk = 1;
            uint32_t ph = 2166136261u;
            const Palette *cpal = g.ptr_pal ? g.ptr_pal : &g.vpal;   /* l'écran plein cadre impose sa palette (couleurs du pointeur) */
            for (int i = 0; i < 768; i++) ph = (ph ^ cpal->rgb[i]) * 16777619u;
            if (pi != cur_i || pk != cur_k || ph != cur_h) {
                cur_i = pi; cur_k = pk; cur_h = ph;
                SDL_Cursor *nc = NULL;
                if (pi > 0) {
                    const SpriteEntry e = g.pointer.e[pi];
                    uint8_t a[64 * 64], b[64 * 64];
                    Surface8 sa = { a, e.w, e.h }, sb = { b, e.w, e.h };
                    if (e.w && e.h && e.w <= 64 && e.h <= 64) {
                        memset(a, 0, sizeof a); memset(b, 0xFF, sizeof b);
                        spr_draw(&sa, &g.pointer, pi, 0, 0); spr_draw(&sb, &g.pointer, pi, 0, 0);   /* deux fonds : les trous en ressortent */
                        SDL_Surface *cs = SDL_CreateRGBSurfaceWithFormat(0, e.w * pk, e.h * pk, 32, SDL_PIXELFORMAT_ARGB8888);
                        if (cs) {
                            Uint32 *px = (Uint32 *)cs->pixels;
                            for (int y = 0; y < e.h * pk; y++) for (int x = 0; x < e.w * pk; x++) {
                                int k = (y / pk) * e.w + x / pk; const uint8_t *c = &cpal->rgb[a[k] * 3];
                                px[y * (cs->pitch / 4) + x] = a[k] != b[k] ? 0 : 0xFF000000u | (Uint32)c[0] << 16 | (Uint32)c[1] << 8 | c[2];
                            }
                            nc = SDL_CreateColorCursor(cs, 0, 0);
                            SDL_FreeSurface(cs);
                        }
                    }
                }
                SDL_SetCursor(nc ? nc : SDL_GetDefaultCursor());
                if (cur) SDL_FreeCursor(cur);
                cur = nc;
            }
        }
        if (tex_w != WORLD_W || tex_h != WORLD_H) {       /* la vue a pu changer de taille pendant la frame (Legacy) */
            if (world) SDL_DestroyTexture(world);
            world = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, WORLD_W, WORLD_H);
            tex_w = WORLD_W; tex_h = WORLD_H;
            free(argb); argb = malloc(sizeof *argb * (size_t)tex_w * (size_t)tex_h);
            if (!world || !argb) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
        }
        for (int i = 0; i < WORLD_W * WORLD_H; i++) {
            const uint8_t *c = &g.vpal.rgb[g.fb.px[i] * 3];
            argb[i] = 0xFF000000u | (Uint32)c[0] << 16 | (Uint32)c[1] << 8 | c[2];
        }
        SDL_UpdateTexture(world, NULL, argb, WORLD_W * 4);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        int wz = game_world_scale(&g);                    /* ×2, ou le zoom du thème OpenTP */
        SDL_Rect wdst = { 0, 0, (int)(WORLD_W * wz * hidpi + 0.5f), (int)(WORLD_H * wz * hidpi + 0.5f) };
        SDL_RenderCopy(ren, world, NULL, &wdst);

        draw_cmds(&g.ui, use_ttf, imgtex, texrev);
        SDL_RenderPresent(ren);
    }

    for (int i = 0; i < UI_MAX_IMAGES; i++) if (imgtex[i]) SDL_DestroyTexture(imgtex[i]);
    if (audio_dev) SDL_CloseAudioDevice(audio_dev);
    game_free(&g);
#ifdef __APPLE__
    if (midi) mac_midi_close(midi);
#endif
    if (world) SDL_DestroyTexture(world);
    free(argb);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
