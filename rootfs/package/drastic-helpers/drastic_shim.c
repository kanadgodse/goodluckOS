/* drastic_shim: LD_PRELOAD helper for DraStic (r2.5.0.4, armhf SDL2) on goodluckOS.
 *
 * 1. Game screens: DraStic creates them with format 0 (unknown) until High
 *    Resolution 3D is toggled, then ARGB8888. Its pixels are XRGB8888 with a
 *    junk 4th byte. With a GLES renderer that gives swapped colours and, as
 *    alpha, stripes. Create them as RGB888 (XRGB8888) instead.
 *
 * 2. Menu: DraStic draws its menu at 1:1 into an 800x480 RGB565 image (made for
 *    the Pandora) and shows it with an 800x480 logical size, so on a 640x480
 *    screen it is small and letterboxed. Zoom its text to the full screen and
 *    show the game preview small in a corner (only where it covers no text).
 *
 * Set DRASTIC_SHIM_LOG=1 to log to /tmp/shim.log. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL2/SDL.h>

#define MENU_W 800
#define MENU_H 480
#define PAD 6

static int want_log = -1;
static FILE *logf_;
static void logmsg(const char *fmt, ...) {
    if (want_log < 0) want_log = getenv("DRASTIC_SHIM_LOG") != NULL;
    if (!want_log) return;
    if (!logf_) { logf_ = fopen("/tmp/shim.log", "w"); if (!logf_) { want_log = 0; return; } setvbuf(logf_, NULL, _IOLBF, 0); }
    va_list ap; va_start(ap, fmt); vfprintf(logf_, fmt, ap); va_end(ap);
}

#define REAL(ret, name, args) static ret (*real) args; if (!real) real = (ret (*) args)dlsym(RTLD_NEXT, name)

static SDL_Texture *menu_tex;
static int win_w = 640, win_h = 480;          /* logical size DraStic uses for the screen */

/* DraStic r2.5.0.4's menu image (800x480): the game preview at (472,48) 256x192,
 * a "Version" line above y=214, and the menu text below it. Only the text is
 * zoomed. The box starts as the biggest page seen (Change Options) so the zoom
 * stays the same between pages, and grows if a page needs more room. */
#define PREV_X 472
#define PREV_Y 48
#define PREV_W 256
#define PREV_H 192
#define TEXT_TOP 214
#define BOX_X0 88
#define BOX_Y0 218
#define BOX_X1 384
#define BOX_Y1 443
static int bx0 = BOX_X0, by0 = BOX_Y0, bx1 = BOX_X1, by1 = BOX_Y1;  /* text box, inclusive */
static int cx0, cy0, cx1 = -1, cy1 = -1;                  /* this frame's text */
static int dx0, dy0, dx1 = -1, dy1 = -1;                  /* save-state date under the preview */

SDL_Texture *SDL_CreateTexture(SDL_Renderer *r, Uint32 format, int access, int w, int h) {
    REAL(SDL_Texture *, "SDL_CreateTexture", (SDL_Renderer *, Uint32, int, int, int));
    Uint32 asked = format;
    if (format == SDL_PIXELFORMAT_UNKNOWN || (format == SDL_PIXELFORMAT_ARGB8888 && w >= 256 && h >= 192))
        format = SDL_PIXELFORMAT_RGB888;
    SDL_Texture *t = real(r, format, access, w, h);
    logmsg("CreateTexture %s -> %s %dx%d %p\n", SDL_GetPixelFormatName(asked), SDL_GetPixelFormatName(format), w, h, (void *)t);
    if (w == MENU_W && h == MENU_H && format == SDL_PIXELFORMAT_RGB565) menu_tex = t;
    return t;
}

void SDL_DestroyTexture(SDL_Texture *t) {
    REAL(void, "SDL_DestroyTexture", (SDL_Texture *));
    if (t == menu_tex) menu_tex = NULL;
    real(t);
}

/* Find this frame's text: anything not background below the Version line and
 * left of the preview column. The box is the default box grown to hold it,
 * worked out afresh each frame. Whatever sits in the preview column under the
 * preview (the save-state date) is found separately. */
static void scan_menu(const Uint16 *px, int pitch) {
    int stride = pitch / 2;
    Uint16 bg = px[0];
    int x0 = MENU_W, y0 = MENU_H, x1 = -1, y1 = -1;
    int ex0 = MENU_W, ey0 = MENU_H, ex1 = -1, ey1 = -1;
    for (int y = TEXT_TOP; y < MENU_H; y++) {
        const Uint16 *row = px + y * stride;
        for (int x = 0; x < MENU_W; x++) {
            if (row[x] == bg) continue;
            if (x < PREV_X - 4) {
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
            } else if (y >= PREV_Y + PREV_H + 4) {
                if (x < ex0) ex0 = x;
                if (x > ex1) ex1 = x;
                if (y < ey0) ey0 = y;
                if (y > ey1) ey1 = y;
            }
        }
    }
    cx0 = x0; cy0 = y0; cx1 = x1; cy1 = y1;
    dx0 = ex0; dy0 = ey0; dx1 = ex1; dy1 = ey1;
    bx0 = BOX_X0; by0 = BOX_Y0; bx1 = BOX_X1; by1 = BOX_Y1;
    if (x1 < 0) return;
    if (x0 < bx0) bx0 = x0;
    if (y0 < by0) by0 = y0;
    if (x1 > bx1) bx1 = x1;
    if (y1 > by1) by1 = y1;
}

int SDL_UpdateTexture(SDL_Texture *t, const SDL_Rect *rect, const void *pixels, int pitch) {
    REAL(int, "SDL_UpdateTexture", (SDL_Texture *, const SDL_Rect *, const void *, int));
    if (t == menu_tex && !rect && pixels) scan_menu(pixels, pitch);
    return real(t, rect, pixels, pitch);
}

static SDL_Rect menu_crop(void) {
    SDL_Rect c;
    int x0 = bx0 - PAD, y0 = by0 - PAD, x1 = bx1 + PAD, y1 = by1 + PAD;
    int w = x1 - x0 + 1, h = y1 - y0 + 1;
    /* match win_w:win_h */
    if (w * win_h > h * win_w) { int nh = (w * win_h + win_w - 1) / win_w; y0 -= (nh - h) / 2; h = nh; }
    else { int nw = (h * win_w + win_h - 1) / win_h; x0 -= (nw - w) / 2; w = nw; }
    if (w > MENU_W) w = MENU_W;
    if (h > MENU_H) h = MENU_H;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x0 + w > MENU_W) x0 = MENU_W - w;
    if (y0 + h > MENU_H) y0 = MENU_H - h;
    c.x = x0; c.y = y0; c.w = w; c.h = h;
    return c;
}

static int in_menu_logical;   /* DraStic asked for 800x480 (menu mode) */

int SDL_RenderSetLogicalSize(SDL_Renderer *r, int w, int h) {
    REAL(int, "SDL_RenderSetLogicalSize", (SDL_Renderer *, int, int));
    in_menu_logical = (w == MENU_W && h == MENU_H);
    if (in_menu_logical) return real(r, win_w, win_h);   /* no letterbox: full screen */
    if (w > 0 && h > 0 && w >= 320) { win_w = w; win_h = h; }
    return real(r, w, h);
}

int SDL_RenderCopy(SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *src, const SDL_Rect *dst) {
    REAL(int, "SDL_RenderCopy", (SDL_Renderer *, SDL_Texture *, const SDL_Rect *, const SDL_Rect *));
    if (t == menu_tex && !src && !dst) {
        SDL_Rect c = menu_crop();
        int ret = real(r, t, &c, NULL);
        /* the game preview, small in the top-right corner, unless it would cover text */
        SDL_Rect pd = { win_w - win_w / 4 - 4, 4, win_w / 4, win_h / 4 };
        int tx1 = cx1 < 0 ? -1 : (cx1 + 1 - c.x) * win_w / c.w, ty0 = (cy0 - c.y) * win_h / c.h;
        if (cx1 < 0 || tx1 < pd.x - 4 || ty0 > pd.y + pd.h + 4) {
            SDL_Rect ps = { PREV_X, PREV_Y, PREV_W, PREV_H };
            real(r, t, &ps, &pd);
            if (dx1 >= 0) {   /* the save-state date, under the preview, at 4/5 size */
                SDL_Rect ds = { dx0, dy0, dx1 - dx0 + 1, dy1 - dy0 + 1 };
                SDL_Rect dd = { 0, pd.y + pd.h + 4, ds.w * 4 / 5, ds.h * 4 / 5 };
                if (dd.w > pd.w) { dd.h = dd.h * pd.w / dd.w; dd.w = pd.w; }
                dd.x = pd.x + pd.w - dd.w;
                real(r, t, &ds, &dd);
            }
        }
        return ret;
    }
    if (in_menu_logical && dst) {
        /* something drawn over the menu in 800x480 coordinates: map it through the crop */
        SDL_Rect c = menu_crop(), d;
        d.x = (dst->x - c.x) * win_w / c.w; d.y = (dst->y - c.y) * win_h / c.h;
        d.w = dst->w * win_w / c.w;         d.h = dst->h * win_h / c.h;
        return real(r, t, src, &d);
    }
    return real(r, t, src, dst);
}
