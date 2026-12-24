/* glos-osd.so: on-screen volume/brightness bars and a stats line over any OpenGL ES app.
 *
 * Loaded with LD_PRELOAD into the apps appctl starts (see /etc/profile.d/glos_osd.sh).
 * - volstep.sh and brightstep.sh write "<what> <percent>" to /dev/shm/glos-osd; for
 *   1.5 s after that file changes, a bar is drawn at the bottom of each frame.
 * - While /dev/shm/glos-stats exists (FN+Up toggles it, see toggle-hud.sh), a line in
 *   the top-left corner shows the app's frame rate, CPU load, GPU clock, RAM use (%) and
 *   the SoC temperature, updated once a second.
 *
 * It hooks the two ways apps show a frame: eglSwapBuffers (RetroArch) and
 * SDL_GL_SwapWindow (mupen64plus, PPSSPP...), and draws just before the frame reaches
 * the screen. It links nothing but libc and looks the GL functions up in the app, so in
 * a program that doesn't draw it does nothing. The bar is glScissor + glClear
 * rectangles. The stats line is text rendered into a texture once a second and drawn
 * with one textured quad. All GL state either touches is saved and restored. */
#define _GNU_SOURCE
#include <GLES2/gl2.h>
#include <dirent.h>
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "font.h"

#define STATE "/dev/shm/glos-osd"
#define STATS "/dev/shm/glos-stats"
#define SHOW_FOR 1.5
#define EGL_HEIGHT 0x3056
#define EGL_WIDTH 0x3057
#define GL_VERTEX_ARRAY_BINDING_OES 0x85B5

/* GL entry points, found in the app at first use */
#define GLFUNCS(X) X(Scissor) X(ClearColor) X(Clear) X(Enable) X(Disable) X(IsEnabled) \
    X(GetIntegerv) X(GetFloatv) X(GetBooleanv) X(ColorMask) X(BindFramebuffer) X(Viewport) \
    X(CreateShader) X(ShaderSource) X(CompileShader) X(GetShaderiv) X(CreateProgram) \
    X(AttachShader) X(BindAttribLocation) X(LinkProgram) X(GetProgramiv) X(GetUniformLocation) \
    X(UseProgram) X(Uniform1i) X(GenTextures) X(BindTexture) X(TexParameteri) X(TexImage2D) \
    X(ActiveTexture) X(PixelStorei) X(GenBuffers) X(BindBuffer) X(BufferData) \
    X(VertexAttribPointer) X(EnableVertexAttribArray) X(DisableVertexAttribArray) \
    X(GetVertexAttribiv) X(GetVertexAttribPointerv) X(DrawArrays) X(BlendFuncSeparate) \
    X(BlendEquationSeparate) X(ReadPixels)
static struct {
#define DECL(n) __typeof__(&gl##n) n;
    GLFUNCS(DECL)
#undef DECL
    void (*BindVertexArrayOES)(GLuint);
} gl;

/* A GL/EGL function, also when the app loaded the library privately (SDL dlopens it
 * with RTLD_LOCAL, which hides it from RTLD_DEFAULT) */
static void* sym(const char* name) {
    void* p = dlsym(RTLD_DEFAULT, name);
    if (p) return p;
    static const char* libs[] = { "libGLESv2.so.2", "libGLESv2.so", "libEGL.so.1", "libEGL.so" };
    for (unsigned i = 0; i < sizeof libs / sizeof *libs && !p; i++) {
        void* h = dlopen(libs[i], RTLD_NOW | RTLD_NOLOAD);
        if (h) { p = dlsym(h, name); dlclose(h); }
    }
    return p;
}

static int load_gl(void) {
    static int state;   /* 0 not tried, 1 ok, -1 missing */
    if (state) return state > 0;
#define LOAD(n) if (!(*(void**)&gl.n = sym("gl" #n))) { state = -1; return 0; }
    GLFUNCS(LOAD)
#undef LOAD
    void* (*gpa)(const char*) = (void* (*)(const char*))sym("eglGetProcAddress");
    if (gpa) *(void**)&gl.BindVertexArrayOES = gpa("glBindVertexArrayOES");
    state = 1; return 1;
}

static double now_mono(void) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

/* ------------------------------------------------------------------ volume bar --- */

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

static void draw_bar(int W, const char* what, int pct) {
    GLboolean sc = gl.IsEnabled(GL_SCISSOR_TEST), mask[4];
    GLint box[4]; GLfloat cc[4];
    gl.GetIntegerv(GL_SCISSOR_BOX, box);
    gl.GetFloatv(GL_COLOR_CLEAR_VALUE, cc);
    gl.GetBooleanv(GL_COLOR_WRITEMASK, mask);
    gl.Enable(GL_SCISSOR_TEST);
    gl.ColorMask(1, 1, 1, 1);

    /* panel: [icon] [20-step bar] [percent], centred near the bottom */
    const int pw = 300, ph = 34, px = (W - pw) / 2, py = H - ph - 24;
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
}

/* ------------------------------------------------------------------ stats line --- */

#define TEX_W 512
#define TEX_H 16   /* FONT_H plus a pixel of padding above and below */
static unsigned char pixels[TEX_W * TEX_H * 4];
static int text_w;   /* width of the current text in pixels */
static int frames;   /* frames shown since the last update */

static long read_long(const char* path) {
    FILE* f = fopen(path, "r"); long v = -1;
    if (f) { if (fscanf(f, "%ld", &v) != 1) v = -1; fclose(f); }
    return v;
}

static int cpu_load(void) {   /* % busy over all cores since the last call */
    static unsigned long long last_idle, last_total;
    unsigned long long v[8] = {0};
    FILE* f = fopen("/proc/stat", "r");
    if (!f) return -1;
    int n = fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu",
                   &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]);
    fclose(f);
    if (n < 4) return -1;
    unsigned long long idle = v[3] + v[4], total = 0;
    for (int i = 0; i < 8; i++) total += v[i];
    unsigned long long di = idle - last_idle, dt = total - last_total;
    last_idle = idle; last_total = total;
    return dt ? (int)(100 * (dt - di) / dt) : 0;
}

static int ram_used_pct(void) {
    FILE* f = fopen("/proc/meminfo", "r"); char k[32]; long v, total = -1, avail = -1;
    if (!f) return -1;
    while (fscanf(f, "%31s %ld kB", k, &v) == 2) {
        if (!strcmp(k, "MemTotal:")) total = v;
        else if (!strcmp(k, "MemAvailable:")) { avail = v; break; }
    }
    fclose(f);
    return total <= 0 || avail < 0 ? -1 : (int)(100 * (total - avail) / total);
}

static long gpu_mhz(void) {
    static char path[300];
    if (!path[0]) {   /* the first devfreq device whose name says gpu, e.g. 1c40000.gpu */
        strcpy(path, "/nonexistent");
        DIR* d = opendir("/sys/class/devfreq");
        for (struct dirent* e; d && (e = readdir(d));)
            if (strstr(e->d_name, "gpu")) { snprintf(path, sizeof path, "/sys/class/devfreq/%s/cur_freq", e->d_name); break; }
        if (d) closedir(d);
    }
    long hz = read_long(path);
    return hz < 0 ? -1 : hz / 1000000;
}

static void render_text(const char* s) {
    memset(pixels, 0, sizeof pixels);
    int n = (int)strlen(s);
    text_w = n * FONT_W + 8;
    if (text_w > TEX_W) text_w = TEX_W;
    /* Opaque black backing: the whole box is repainted each frame. With a translucent
     * one, games that don't clear the screen (Doom 64 on Rice) kept faded copies of the
     * old text in each buffer, and the buffers taking turns made the text flash. */
    for (int y = 0; y < TEX_H; y++)
        for (int x = 0; x < text_w; x++) pixels[(y * TEX_W + x) * 4 + 3] = 255;
    for (int i = 0; i < n; i++) {
        unsigned c = (unsigned char)s[i];
        if (c < 32 || c > 126) c = '?';
        int x0 = 4 + i * FONT_W;
        if (x0 + FONT_W > TEX_W) break;
        for (int y = 0; y < FONT_H; y++)
            for (int x = 0; x < FONT_W; x++)
                if (font[c - 32][y] & (0x80 >> x)) {
                    unsigned char* p = &pixels[((y + 1) * TEX_W + x0 + x) * 4];
                    p[0] = 120; p[1] = 255; p[2] = 140; p[3] = 255;   /* light green */
                }
    }
}

/* Once a second: measure, and render the new text. Returns 1 when the text changed. */
static int update_stats(void) {
    static double last;
    double t = now_mono();
    frames++;
    if (last && t - last < 1.0) return 0;
    char s[96];
    int fps = last ? (int)(frames / (t - last) + 0.5) : 0;
    long temp = read_long("/sys/class/thermal/thermal_zone0/temp");
    /* GPU: its clock, which the driver raises with load (it doesn't publish the load) */
    snprintf(s, sizeof s, "%d FPS  CPU %d%%  GPU %ldMHz  RAM %d%%  %ldC",
             fps, cpu_load(), gpu_mhz(), ram_used_pct(), temp < 0 ? -1 : (temp + 500) / 1000);
    render_text(s);
    frames = 0; last = t;
    return 1;
}

static const char* vs =
    "attribute vec2 pos; attribute vec2 uv; varying vec2 v;"
    "void main() { v = uv; gl_Position = vec4(pos, 0.0, 1.0); }";
static const char* fs =
    "precision mediump float; varying vec2 v; uniform sampler2D t;"
    "void main() { gl_FragColor = texture2D(t, v); }";

static void* ctx_of_objects;   /* the GL context the objects below belong to */
static GLuint prog, tex, vbo;

static int make_objects(void) {
    GLint ok = 0;
    GLuint sh[2] = { gl.CreateShader(GL_VERTEX_SHADER), gl.CreateShader(GL_FRAGMENT_SHADER) };
    const char* src[2] = { vs, fs };
    for (int i = 0; i < 2; i++) {
        gl.ShaderSource(sh[i], 1, &src[i], NULL);
        gl.CompileShader(sh[i]);
        gl.GetShaderiv(sh[i], GL_COMPILE_STATUS, &ok);
        if (!ok) return 0;
    }
    prog = gl.CreateProgram();
    gl.AttachShader(prog, sh[0]); gl.AttachShader(prog, sh[1]);
    gl.BindAttribLocation(prog, 0, "pos"); gl.BindAttribLocation(prog, 1, "uv");
    gl.LinkProgram(prog);
    gl.GetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) return 0;
    gl.GenTextures(1, &tex);
    gl.GenBuffers(1, &vbo);
    return 1;
}

static void draw_stats(int W, int changed) {
    static void* (*cur_ctx)(void);
    if (!cur_ctx) cur_ctx = (void* (*)(void))sym("eglGetCurrentContext");
    void* ctx = cur_ctx ? cur_ctx() : NULL;
    if (!ctx) return;

    /* save the state this changes */
    GLint program, active, tex0, abuf, vao = 0, vp[4], unpack, bsrc, bdst, bsrca, bdsta, beq, beqa;
    GLboolean blend, depth, cull, stencil, scissor, mask[4];
    struct { GLint en, size, type, norm, stride, buf; void* ptr; } attr[2];
    gl.GetIntegerv(GL_CURRENT_PROGRAM, &program);
    gl.GetIntegerv(GL_ACTIVE_TEXTURE, &active);
    gl.ActiveTexture(GL_TEXTURE0);
    gl.GetIntegerv(GL_TEXTURE_BINDING_2D, &tex0);
    gl.GetIntegerv(GL_ARRAY_BUFFER_BINDING, &abuf);
    if (gl.BindVertexArrayOES) gl.GetIntegerv(GL_VERTEX_ARRAY_BINDING_OES, &vao);
    gl.GetIntegerv(GL_VIEWPORT, vp);
    gl.GetIntegerv(GL_UNPACK_ALIGNMENT, &unpack);
    gl.GetIntegerv(GL_BLEND_SRC_RGB, &bsrc); gl.GetIntegerv(GL_BLEND_DST_RGB, &bdst);
    gl.GetIntegerv(GL_BLEND_SRC_ALPHA, &bsrca); gl.GetIntegerv(GL_BLEND_DST_ALPHA, &bdsta);
    gl.GetIntegerv(GL_BLEND_EQUATION_RGB, &beq); gl.GetIntegerv(GL_BLEND_EQUATION_ALPHA, &beqa);
    blend = gl.IsEnabled(GL_BLEND); depth = gl.IsEnabled(GL_DEPTH_TEST); cull = gl.IsEnabled(GL_CULL_FACE);
    stencil = gl.IsEnabled(GL_STENCIL_TEST); scissor = gl.IsEnabled(GL_SCISSOR_TEST);
    gl.GetBooleanv(GL_COLOR_WRITEMASK, mask);
    if (vao) gl.BindVertexArrayOES(0);
    for (int i = 0; i < 2; i++) {
        gl.GetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &attr[i].en);
        gl.GetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_SIZE, &attr[i].size);
        gl.GetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_TYPE, &attr[i].type);
        gl.GetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED, &attr[i].norm);
        gl.GetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &attr[i].stride);
        gl.GetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &attr[i].buf);
        gl.GetVertexAttribPointerv(i, GL_VERTEX_ATTRIB_ARRAY_POINTER, &attr[i].ptr);
    }

    int ready = 1;
    if (ctx != ctx_of_objects) {   /* first frame, or the app made a new context */
        ready = make_objects();
        ctx_of_objects = ready ? ctx : NULL;
        changed = 1;
    }
    if (ready) {
        gl.BindTexture(GL_TEXTURE_2D, tex);
        if (changed) {
            gl.PixelStorei(GL_UNPACK_ALIGNMENT, 4);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, TEX_W, TEX_H, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        }
        /* the text at 1:1 pixels, 4 px from the top-left corner */
        float x0 = -1 + 2.0f * 4 / W, x1 = -1 + 2.0f * (4 + text_w) / W;
        float y0 = 1 - 2.0f * 4 / H, y1 = 1 - 2.0f * (4 + TEX_H) / H, u1 = (float)text_w / TEX_W;
        float quad[] = { x0, y0, 0, 0,   x1, y0, u1, 0,   x0, y1, 0, 1,   x1, y1, u1, 1 };
        gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
        gl.Viewport(0, 0, W, H);
        gl.Disable(GL_DEPTH_TEST); gl.Disable(GL_CULL_FACE); gl.Disable(GL_STENCIL_TEST); gl.Disable(GL_SCISSOR_TEST);
        gl.ColorMask(1, 1, 1, 1);
        gl.Enable(GL_BLEND);
        gl.BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        gl.BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        gl.UseProgram(prog);
        gl.Uniform1i(gl.GetUniformLocation(prog, "t"), 0);
        gl.BindBuffer(GL_ARRAY_BUFFER, vbo);
        gl.BufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STREAM_DRAW);
        gl.EnableVertexAttribArray(0); gl.EnableVertexAttribArray(1);
        gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, (void*)0);
        gl.VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, (void*)8);
        gl.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }

    /* restore */
    for (int i = 0; i < 2; i++) {
        gl.BindBuffer(GL_ARRAY_BUFFER, attr[i].buf);
        gl.VertexAttribPointer(i, attr[i].size, attr[i].type, attr[i].norm, attr[i].stride, attr[i].ptr);
        if (attr[i].en) gl.EnableVertexAttribArray(i); else gl.DisableVertexAttribArray(i);
    }
    if (vao) gl.BindVertexArrayOES(vao);
    gl.BindBuffer(GL_ARRAY_BUFFER, abuf);
    gl.UseProgram(program);
    gl.BindTexture(GL_TEXTURE_2D, tex0);
    gl.ActiveTexture(active);
    gl.Viewport(vp[0], vp[1], vp[2], vp[3]);
    gl.PixelStorei(GL_UNPACK_ALIGNMENT, unpack);
    gl.BlendEquationSeparate(beq, beqa);
    gl.BlendFuncSeparate(bsrc, bdst, bsrca, bdsta);
    if (!blend) gl.Disable(GL_BLEND);
    if (depth) gl.Enable(GL_DEPTH_TEST);
    if (cull) gl.Enable(GL_CULL_FACE);
    if (stencil) gl.Enable(GL_STENCIL_TEST);
    if (scissor) gl.Enable(GL_SCISSOR_TEST);
    gl.ColorMask(mask[0], mask[1], mask[2], mask[3]);
}

/* ------------------------------------------------------------------- per frame --- */

static int stats_on(void) {   /* checks the toggle file twice a second */
    static double last; static int on;
    double t = now_mono();
    if (t - last >= 0.5) { struct stat st; on = stat(STATS, &st) == 0; last = t; }
    return on;
}

static void draw(int W, int h) {
    char what[16]; int pct;
    int bar = current(what, &pct), stats = stats_on();
    if (W <= 0 || h <= 0 || (!bar && !stats) || !load_gl()) return;
    H = h;
    GLint fb = 0;
    gl.GetIntegerv(GL_FRAMEBUFFER_BINDING, &fb);
    if (fb) gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    if (stats) draw_stats(W, update_stats());
    if (bar) draw_bar(W, what, pct);
    /* debugging: each `touch /dev/shm/glos-dump` saves the top-left 512x40 and the
     * bottom 640x90 of the next frame as raw RGBA to /tmp/glos-dump.raw */
    static time_t dumped;
    struct stat st;
    if (!stat("/dev/shm/glos-dump", &st) && st.st_mtime != dumped && W >= 512 && h >= 130) {
        dumped = st.st_mtime;
        static unsigned char buf[640 * 90 * 4];
        FILE* f = fopen("/tmp/glos-dump.raw", "wb");
        if (f) {
            gl.ReadPixels(0, h - 40, 512, 40, GL_RGBA, GL_UNSIGNED_BYTE, buf);
            fwrite(buf, 1, 512 * 40 * 4, f);
            gl.ReadPixels(0, 0, W < 640 ? W : 640, 90, GL_RGBA, GL_UNSIGNED_BYTE, buf);
            fwrite(buf, 1, 640 * 90 * 4, f);
            fclose(f);
        }
    }
    if (fb) gl.BindFramebuffer(GL_FRAMEBUFFER, fb);
}

static __thread int in_sdl_swap;   /* don't draw twice if SDL's swap calls eglSwapBuffers */

void SDL_GL_SwapWindow(void* win) {
    static void (*real)(void*); static void (*size)(void*, int*, int*);
    if (!real) real = (void (*)(void*))dlsym(RTLD_NEXT, "SDL_GL_SwapWindow");
    if (!size) size = (void (*)(void*, int*, int*))sym("SDL_GL_GetDrawableSize");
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
    if (!query) query = (unsigned (*)(void*, void*, int, int*))sym("eglQuerySurface");
    if (!in_sdl_swap && query) {
        int w = 0, h = 0;
        query(dpy, surf, EGL_WIDTH, &w); query(dpy, surf, EGL_HEIGHT, &h);
        draw(w, h);
    }
    return real ? real(dpy, surf) : 0;
}
