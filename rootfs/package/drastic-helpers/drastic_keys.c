/* drastic-keys: gamepad combos and left stick -> keyboard keys for DraStic.
 *
 * DraStic binds one control per action and no combos, so this does what the
 * stock system's key translator did: it reads the gamepad (without grabbing
 * it) and presses the keys DraStic's config binds (controls_a):
 *   Select+R1 -> F5 (save state)    Select+L1 -> F7 (load state)
 *   Select+X  -> F1 (menu)          Select+R2 -> Tab (fast forward, held)
 *   left stick -> arrow keys (the D-pad)
 * X is the button labelled X on the Gaminja K36 (the top one), which the
 * device tree reports as BTN_WEST.
 * Needs write access to /dev/uinput (60-uinput.rules gives it to the input group).
 * Exits when the gamepad goes away or on SIGTERM. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int ui = -1;

static void emit(int type, int code, int value) {
    struct input_event ev; memset(&ev, 0, sizeof ev);
    ev.type = type; ev.code = code; ev.value = value;
    if (write(ui, &ev, sizeof ev) < 0) { /* nothing useful to do */ }
}
static void key(int code, int down) { emit(EV_KEY, code, down); emit(EV_SYN, SYN_REPORT, 0); }
static void tap(int code) { key(code, 1); usleep(60000); key(code, 0); }

static int open_pad(const char *want) {
    DIR *d = opendir("/dev/input"); struct dirent *e; char path[300], name[256];
    if (!d) return -1;
    while ((e = readdir(d))) {
        if (strncmp(e->d_name, "event", 5)) continue;
        snprintf(path, sizeof path, "/dev/input/%s", e->d_name);
        int fd = open(path, O_RDONLY);
        if (fd < 0) continue;
        if (ioctl(fd, EVIOCGNAME(sizeof name), name) > 0 && !strcmp(name, want)) { closedir(d); return fd; }
        close(fd);
    }
    closedir(d); return -1;
}

static volatile sig_atomic_t stop;
static void on_sig(int s) { (void)s; stop = 1; }

int main(void) {
    signal(SIGTERM, on_sig); signal(SIGINT, on_sig);
    int pad = open_pad("GA36-MB Gamepad");
    if (pad < 0) { fprintf(stderr, "drastic-keys: gamepad not found\n"); return 1; }

    ui = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (ui < 0) { fprintf(stderr, "drastic-keys: /dev/uinput: %s\n", strerror(errno)); return 1; }
    int keys[] = { KEY_F1, KEY_F5, KEY_F7, KEY_TAB, KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT };
    ioctl(ui, UI_SET_EVBIT, EV_KEY);
    for (unsigned i = 0; i < sizeof keys / sizeof *keys; i++) ioctl(ui, UI_SET_KEYBIT, keys[i]);
    struct uinput_setup us; memset(&us, 0, sizeof us);
    us.id.bustype = BUS_VIRTUAL; us.id.vendor = 0x1209; us.id.product = 0x0d5;
    strcpy(us.name, "DraStic hotkeys");
    if (ioctl(ui, UI_DEV_SETUP, &us) < 0 || ioctl(ui, UI_DEV_CREATE) < 0) { perror("drastic-keys: uinput"); return 1; }

    /* stick thresholds: 40% of the way from centre to either end */
    struct input_absinfo ax, ay; int cx = 0, cy = 0, tx = 1, ty = 1;
    if (!ioctl(pad, EVIOCGABS(ABS_X), &ax)) { cx = (ax.minimum + ax.maximum) / 2; tx = (ax.maximum - ax.minimum) / 5; }
    if (!ioctl(pad, EVIOCGABS(ABS_Y), &ay)) { cy = (ay.minimum + ay.maximum) / 2; ty = (ay.maximum - ay.minimum) / 5; }

    int sel = 0, ff = 0, dir[4] = {0};   /* up, down, left, right */
    const int dkey[4] = { KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT };
    struct input_event ev;
    while (!stop) {
        ssize_t n = read(pad, &ev, sizeof ev);
        if (n < 0 && errno == EINTR) continue;
        if (n != sizeof ev) break;                 /* gamepad gone */
        if (ev.type == EV_KEY) {
            int down = ev.value != 0;
            if (ev.code == BTN_SELECT) { sel = down; if (!down && ff) { key(KEY_TAB, 0); ff = 0; } }
            else if (sel && down && ev.value == 1) {
                if (ev.code == BTN_TR) tap(KEY_F5);
                else if (ev.code == BTN_TL) tap(KEY_F7);
                else if (ev.code == BTN_WEST) { key(KEY_F1, 1); usleep(250000); key(KEY_F1, 0); }   /* DraStic misses a short press here */
                else if (ev.code == BTN_TR2) { key(KEY_TAB, 1); ff = 1; }
            }
            if (ev.code == BTN_TR2 && !down && ff) { key(KEY_TAB, 0); ff = 0; }
        } else if (ev.type == EV_ABS && (ev.code == ABS_X || ev.code == ABS_Y)) {
            int want[2];
            if (ev.code == ABS_Y) { want[0] = ev.value < cy - ty; want[1] = ev.value > cy + ty; }
            else                  { want[0] = ev.value < cx - tx; want[1] = ev.value > cx + tx; }
            int base = ev.code == ABS_Y ? 0 : 2;
            for (int k = 0; k < 2; k++)
                if (want[k] != dir[base + k]) { dir[base + k] = want[k]; key(dkey[base + k], want[k]); }
        }
    }
    for (int k = 0; k < 4; k++) if (dir[k]) key(dkey[k], 0);
    if (ff) key(KEY_TAB, 0);
    ioctl(ui, UI_DEV_DESTROY);
    return 0;
}
