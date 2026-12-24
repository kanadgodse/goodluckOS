/* glos-osd.so: on-screen volume and brightness bars over any OpenGL ES app.
 *
 * Loaded with LD_PRELOAD into the apps appctl starts (see /etc/profile.d/glos-osd.sh).
 * volstep.sh and brightstep.sh write "<what> <percent>" to /dev/shm/glos-osd; for
 * 1.5 s after that file changes, this draws a bar at the bottom of each frame the
 * app shows, just before it reaches the screen.
 *
 * It hooks the two ways apps show a frame: eglSwapBuffers (RetroArch) and
 * SDL_GL_SwapWindow (DraStic, mupen64plus, PPSSPP...). It links nothing but libc
 * and looks the GL functions up in the app at draw time, so in a program that
 * doesn't draw (a shell, a script) it does nothing. The bar is made of
 * glScissor + glClear rectangles: no shaders, textures or fonts, and the GL state
 * it touches is saved and restored. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define STATE "/dev/shm/glos-osd"
#define SHOW_FOR 1.5

/* the few GL ES 2 names used, so no headers or libraries are needed */
typedef unsigned int GLenum; typedef unsigned char GLboolean; typedef int GLint; typedef float GLfloat;
#define GL_SCISSOR_TEST 0x0C11
#define GL_SCISSOR_BOX 0x0C10
#define GL_COLOR_CLEAR_VALUE 0x0C22
#define GL_COLOR_WRITEMASK 0x0C23
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_FRAMEBUFFER 0x8D40
#define GL_FRAMEBUFFER_BINDING 0x8CA6
#define EGL_HEIGHT 0x3056
#define EGL_WIDTH 0x3057

static struct {
    void (*Scissor)(GLint, GLint, GLint, GLint);
    void (*ClearColor)(GLfloat, GLfloat, GLfloat, GLfloat);
    void (*Clear)(GLenum);
    void (*Enable)(GLenum);
    void (*Disable)(GLenum);
    GLboolean (*IsEnabled)(GLenum);
    void (*GetIntegerv)(GLenum, GLint*);
    void (*GetFloatv)(GLenum, GLfloat*);
    void (*GetBooleanv)(GLenum, GLboolean*);
    void (*ColorMask)(GLboolean, GLboolean, GLboolean, GLboolean);
    void (*BindFramebuffer)(GLenum, GLint);
} gl;

static int load_gl(void) {
    static int state;   /* 0 not tried, 1 ok, -1 missing */
    if (state) return state > 0;
#define L(n) if (!(*(void**)&gl.n = dlsym(RTLD_DEFAULT, "gl" #n))) { state = -1; return 0; }
    L(Scissor) L(ClearColor) L(Clear) L(Enable) L(Disable) L(IsEnabled)
    L(GetIntegerv) L(GetFloatv) L(GetBooleanv) L(ColorMask) L(BindFramebuffer)
#undef L
    state = 1; return 1;
}

static int H;   /* surface height: GL's y axis starts at the bottom */
static void rect(int x, int y, int w, int h, float r, float g, float b) {
    gl.Scissor(x, H - y - h, w, h);
    gl.ClearColor(r, g, b, 1.0f);
    gl.Clear(GL_COLOR_BUFFER_BIT);
}

static const unsigned char seg[10] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
static void digit(int d, int x, int y) {   /* 10 x 18 seven-segment digit */
    const int w = 10, h = 18, t = 2; unsigned s = seg[d];
    if (s & 0x01) rect(x, y, w, t, 1, 1, 1);
    if (s & 0x02) rect(x + w - t, y, t, h / 2, 1, 1, 1);
    if (s & 0x04) rect(x + w - t, y + h / 2, t, h / 2, 1, 1, 1);
    if (s & 0x08) rect(x, y + h - t, w, t, 1, 1, 1);
    if (s & 0x10) rect(x, y + h / 2, t, h / 2, 1, 1, 1);
    if (s & 0x20) rect(x, y, t, h / 2, 1, 1, 1);
    if (s & 0x40) rect(x, y + h / 2 - t / 2, w, t, 1, 1, 1);
}

/* What to show, or 0. Re-reads the state file only when it changes. */
static int current(char* what, int* pct) {
    static struct timespec seen; static char w[16]; static int p;
    struct stat st;
    if (stat(STATE, &st)) return 0;
    if (st.st_mtim.tv_sec != seen.tv_sec || st.st_mtim.tv_nsec != seen.tv_nsec) {
        seen = st.st_mtim;
        FILE* f = fopen(STATE, "r");
        if (!f || fscanf(f, "%15s %d", w, &p) != 2) { if (f) fclose(f); w[0] = 0; return 0; }
        fclose(f);
    }
    struct timespec now; clock_gettime(CLOCK_REALTIME, &now);
    double age = (now.tv_sec - st.st_mtim.tv_sec) + (now.tv_nsec - st.st_mtim.tv_nsec) / 1e9;
    if (!w[0] || age < -1 || age > SHOW_FOR) return 0;
    strcpy(what, w); *pct = p < 0 ? 0 : p > 100 ? 100 : p;
    return 1;
}

static void draw(int W, int h) {
    char what[16]; int pct;
    if (W <= 0 || h <= 0 || !current(what, &pct) || !load_gl()) return;
    H = h;

    GLboolean sc = gl.IsEnabled(GL_SCISSOR_TEST), mask[4];
    GLint box[4], fb = 0; GLfloat cc[4];
    gl.GetIntegerv(GL_SCISSOR_BOX, box);
    gl.GetFloatv(GL_COLOR_CLEAR_VALUE, cc);
    gl.GetBooleanv(GL_COLOR_WRITEMASK, mask);
    gl.GetIntegerv(GL_FRAMEBUFFER_BINDING, &fb);
    if (fb) gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    gl.Enable(GL_SCISSOR_TEST);
    gl.ColorMask(1, 1, 1, 1);

    /* panel: [icon] [20-step bar] [percent], centred near the bottom */
    const int pw = 300, ph = 34, px = (W - pw) / 2, py = h - ph - 24;
    rect(px, py, pw, ph, 0.08f, 0.08f, 0.08f);
    int ix = px + 10, iy = py + 8;
    if (!strcmp(what, "brightness")) {          /* a sun: square with four rays */
        rect(ix + 5, iy + 5, 8, 8, 1, 0.85f, 0.2f);
        rect(ix + 8, iy, 2, 3, 1, 0.85f, 0.2f); rect(ix + 8, iy + 15, 2, 3, 1, 0.85f, 0.2f);
        rect(ix, iy + 8, 3, 2, 1, 0.85f, 0.2f); rect(ix + 15, iy + 8, 3, 2, 1, 0.85f, 0.2f);
    } else {                                    /* a speaker, crossed out when muted */
        rect(ix, iy + 6, 5, 6, 1, 1, 1);
        rect(ix + 5, iy + 3, 3, 12, 1, 1, 1);
        rect(ix + 8, iy, 3, 18, 1, 1, 1);
        if (pct == 0) rect(ix + 13, iy + 8, 6, 2, 1, 0.3f, 0.3f);
        else { rect(ix + 13, iy + 6, 2, 6, 1, 1, 1); if (pct > 50) rect(ix + 17, iy + 3, 2, 12, 1, 1, 1); }
    }
    const int bx = px + 36, by = py + 10, steps = 20, sw = 9, gap = 2;
    int lit = (pct * steps + 50) / 100;
    for (int i = 0; i < steps; i++) {
        float on = i < lit;
        rect(bx + i * (sw + gap), by, sw, 14, on ? 0.3f : 0.25f, on ? 0.85f : 0.25f, on ? 0.4f : 0.25f);
    }
    int v = pct, n = v >= 100 ? 3 : v >= 10 ? 2 : 1;
    for (int i = n - 1, x = px + pw - 12 - 10; i >= 0; i--, x -= 13, v /= 10) digit(v % 10, x, py + 8);

    gl.ColorMask(mask[0], mask[1], mask[2], mask[3]);
    gl.ClearColor(cc[0], cc[1], cc[2], cc[3]);
    gl.Scissor(box[0], box[1], box[2], box[3]);
    if (!sc) gl.Disable(GL_SCISSOR_TEST);
    if (fb) gl.BindFramebuffer(GL_FRAMEBUFFER, fb);
}

static __thread int in_sdl_swap;   /* don't draw twice if SDL's swap calls eglSwapBuffers */

void SDL_GL_SwapWindow(void* win) {
    static void (*real)(void*); static void (*size)(void*, int*, int*);
    if (!real) real = (void (*)(void*))dlsym(RTLD_NEXT, "SDL_GL_SwapWindow");
    if (!size) size = (void (*)(void*, int*, int*))dlsym(RTLD_DEFAULT, "SDL_GL_GetDrawableSize");
    int w = 0, h = 0;
    if (size) size(win, &w, &h);
    draw(w, h);
    in_sdl_swap = 1;
    if (real) real(win);
    in_sdl_swap = 0;
}

unsigned eglSwapBuffers(void* dpy, void* surf) {
    static unsigned (*real)(void*, void*); static unsigned (*query)(void*, void*, int, int*);
    if (!real) real = (unsigned (*)(void*, void*))dlsym(RTLD_NEXT, "eglSwapBuffers");
    if (!query) query = (unsigned (*)(void*, void*, int, int*))dlsym(RTLD_DEFAULT, "eglQuerySurface");
    if (!in_sdl_swap && query) {
        int w = 0, h = 0;
        query(dpy, surf, EGL_WIDTH, &w); query(dpy, surf, EGL_HEIGHT, &h);
        draw(w, h);
    }
    return real ? real(dpy, surf) : 0;
}
