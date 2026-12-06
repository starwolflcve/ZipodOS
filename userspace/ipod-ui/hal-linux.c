/*
 * ipod-ui : couche matérielle Linux (iPod touch 5 et QEMU).
 *
 * Écran : framebuffer /dev/fb0. Tactile et boutons : /dev/input/event*.
 * Rétroéclairage et batterie : /sys/class. Extinction : poweroff. Mode
 * disque : ipod-storage.
 *
 * Touches reconnues (bouton de l'iPod, puis clavier sous QEMU) :
 *   bouton principal  KEY_HOMEPAGE   (Échap)
 *   marche/veille     KEY_POWER      (P)
 *   volume +/-        KEY_VOLUMEUP / KEY_VOLUMEDOWN (flèches haut/bas)
 *   lecture/pause     KEY_PLAYPAUSE  (espace) ; morceau suivant/précédent
 *                     KEY_NEXTSONG / KEY_PREVIOUSSONG (flèches droite/gauche)
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "ui.h"

static lv_indev_t *touch;
static int keyfd[8], nkeyfd;
static int tty = -1;

/* ---- Console texte : la mettre en mode graphique pendant l'interface ---- */
static void tty_restore(void)
{
    if (tty >= 0) {
        ioctl(tty, KDSETMODE, KD_TEXT);
        ioctl(tty, KDSKBMODE, K_UNICODE);
    }
}

static void on_signal(int sig)
{
    tty_restore();
    signal(sig, SIG_DFL);
    raise(sig);
}

static void tty_graphics(void)
{
    tty = isatty(0) ? 0 : open("/dev/tty1", O_RDWR | O_CLOEXEC);
    if (tty < 0) return;
    ioctl(tty, KDSETMODE, KD_GRAPHICS);   /* plus de texte ni de curseur à l'écran */
    ioctl(tty, KDSKBMODE, K_OFF);         /* les touches ne vont plus au shell */
    atexit(tty_restore);
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGSEGV, on_signal);
    signal(SIGABRT, on_signal);
}

/* ---- Périphériques d'entrée ---------------------------------------------- */
#define BIT(arr, b) ((arr)[(b) / (8 * sizeof(long))] >> ((b) % (8 * sizeof(long))) & 1)

/* Option du noyau présente ? (ex. ipod.touch_swap) */
static int cmdline_has(const char *opt)
{
    char buf[1024] = "";
    FILE *f = fopen("/proc/cmdline", "r");
    if (f) { if (!fgets(buf, sizeof buf, f)) buf[0] = 0; fclose(f); }
    for (char *t = strtok(buf, " \n"); t; t = strtok(NULL, " \n"))
        if (!strcmp(t, opt)) return 1;
    return 0;
}

/*
 * Écran tactile. Un vrai contrôleur (celui de l'iPod) ne signale souvent que
 * les axes multipoints ABS_MT_* ; la tablette de QEMU signale ABS_X/ABS_Y.
 * LVGL ne se calibre que sur ABS_X : pour un tactile purement multipoint, on
 * lit nous-mêmes les bornes de ABS_MT_POSITION_X/Y.
 * Mise au point sur l'appareil (options du noyau) : ipod.touch_swap échange
 * les axes, ipod.touch_invx / ipod.touch_invy les inversent.
 */
static void touch_setup(int fd, const char *path, int has_abs_x)
{
    struct input_absinfo ax = { 0 }, ay = { 0 };
    int ok = has_abs_x ? ioctl(fd, EVIOCGABS(ABS_X), &ax) == 0 && ioctl(fd, EVIOCGABS(ABS_Y), &ay) == 0
                       : ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ax) == 0 &&
                         ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ay) == 0;
    touch = lv_evdev_create(LV_INDEV_TYPE_POINTER, path);
    if (!touch) return;
    int swap = cmdline_has("ipod.touch_swap");
    if (swap) {                               /* LVGL échange avant de calibrer */
        struct input_absinfo t = ax; ax = ay; ay = t;
        lv_evdev_set_swap_axes(touch, true);
    }
    if (ok && ax.maximum > ax.minimum && ay.maximum > ay.minimum) {
        int x0 = ax.minimum, x1 = ax.maximum, y0 = ay.minimum, y1 = ay.maximum;
        if (cmdline_has("ipod.touch_invx")) { int t = x0; x0 = x1; x1 = t; }
        if (cmdline_has("ipod.touch_invy")) { int t = y0; y0 = y1; y1 = t; }
        lv_evdev_set_calibration(touch, x0, y0, x1, y1);
    }
    fprintf(stderr, "ipod-ui : tactile %s (%s)\n", path, has_abs_x ? "absolu" : "multipoint");
}

static void inputs_init(void)
{
    DIR *d = opendir("/dev/input");
    struct dirent *e;
    if (!d) return;
    while ((e = readdir(d))) {
        if (strncmp(e->d_name, "event", 5)) continue;
        char path[300];
        snprintf(path, sizeof path, "/dev/input/%s", e->d_name);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        unsigned long ev[1] = { 0 }, abs[(ABS_MAX + 1) / (8 * sizeof(long)) + 1] = { 0 },
                      key[(KEY_MAX + 1) / (8 * sizeof(long)) + 1] = { 0 };
        ioctl(fd, EVIOCGBIT(0, sizeof ev), ev);
        ioctl(fd, EVIOCGBIT(EV_ABS, sizeof abs), abs);
        ioctl(fd, EVIOCGBIT(EV_KEY, sizeof key), key);
        int has_x = BIT(abs, ABS_X), has_mt = BIT(abs, ABS_MT_POSITION_X);
        if (BIT(ev, EV_ABS) && (has_x || has_mt) && !touch) {
            /* écran tactile (ou tablette / multipoint virtio sous QEMU) */
            touch_setup(fd, path, has_x);
            close(fd);
            continue;
        }
        if (BIT(ev, EV_KEY) && (BIT(key, KEY_ESC) || BIT(key, KEY_POWER) ||
                                BIT(key, KEY_HOMEPAGE) || BIT(key, KEY_VOLUMEUP) ||
                                BIT(key, KEY_VOLUMEDOWN)) && nkeyfd < 8) {
            keyfd[nkeyfd++] = fd;         /* boutons physiques / clavier */
            continue;
        }
        close(fd);
    }
    closedir(d);
}

/* Code de touche Linux -> bouton de l'iPod */
static void on_key(int code, int value)
{
    switch (code) {
    case KEY_POWER: case KEY_P: case KEY_SLEEP:
        hw_key(HK_POWER, value); break;
    case KEY_HOMEPAGE: case KEY_ESC: case KEY_HOME:
        hw_key(HK_HOME, value); break;
    case KEY_VOLUMEUP: case KEY_UP: case KEY_KPPLUS:
        hw_key(HK_VOLUP, value); break;
    case KEY_VOLUMEDOWN: case KEY_DOWN: case KEY_KPMINUS:
        hw_key(HK_VOLDOWN, value); break;
    case KEY_PLAYPAUSE: case KEY_SPACE:
        hw_key(HK_PLAYPAUSE, value); break;
    case KEY_NEXTSONG: case KEY_RIGHT:
        hw_key(HK_NEXT, value); break;
    case KEY_PREVIOUSSONG: case KEY_LEFT:
        hw_key(HK_PREV, value); break;
    }
}

static void keys_timer(lv_timer_t *t)
{
    (void)t;
    for (int i = 0; i < nkeyfd; i++) {
        struct input_event ev;
        while (read(keyfd[i], &ev, sizeof ev) == sizeof ev)
            if (ev.type == EV_KEY) on_key(ev.code, ev.value);
    }
}

void hal_touch_enable(int on)
{
    if (touch) lv_indev_enable(touch, on);
}

/* ---- Écran ---------------------------------------------------------------- */
lv_display_t *hal_init(int argc, char **argv)
{
    const char *fbdev = argc > 1 ? argv[1] : "/dev/fb0";
    if (access(fbdev, R_OK | W_OK)) {
        fprintf(stderr, "ipod-ui : pas d'écran (%s)\n", fbdev);
        return NULL;
    }
    tty_graphics();
    lv_display_t *disp = lv_linux_fbdev_create();
    lv_linux_fbdev_set_file(disp, fbdev);
    inputs_init();
    lv_timer_create(keys_timer, 20, NULL);
    return disp;
}

/* ---- Rétroéclairage et batterie (sysfs ; absents sous QEMU) ------------- */
static int read_int(const char *path)
{
    FILE *f = fopen(path, "r");
    int v = -1;
    if (f) { if (fscanf(f, "%d", &v) != 1) v = -1; fclose(f); }
    return v;
}

static int first_entry(const char *dir, char *out, size_t n)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    int ok = 0;
    if (!d) return 0;
    while ((e = readdir(d)))
        if (e->d_name[0] != '.') { snprintf(out, n, "%s/%s", dir, e->d_name); ok = 1; break; }
    closedir(d);
    return ok;
}

int hal_brightness_get(void)
{
    char bl[300], p[340];
    if (!first_entry("/sys/class/backlight", bl, sizeof bl)) return -1;
    snprintf(p, sizeof p, "%s/max_brightness", bl);
    int max = read_int(p);
    snprintf(p, sizeof p, "%s/brightness", bl);
    int cur = read_int(p);
    return max > 0 && cur >= 0 ? cur * 100 / max : -1;
}

void hal_brightness_set(int pct)
{
    char bl[300], p[340];
    if (!first_entry("/sys/class/backlight", bl, sizeof bl)) return;
    snprintf(p, sizeof p, "%s/max_brightness", bl);
    int max = read_int(p);
    snprintf(p, sizeof p, "%s/brightness", bl);
    FILE *f = fopen(p, "w");
    if (f) { fprintf(f, "%d\n", max * pct / 100); fclose(f); }
}

int hal_battery(int *charging)
{
    DIR *d = opendir("/sys/class/power_supply");
    struct dirent *e;
    int cap = -1;
    if (!d) return -1;
    while ((e = readdir(d))) {
        char p[300], type[32] = "";
        snprintf(p, sizeof p, "/sys/class/power_supply/%s/type", e->d_name);
        FILE *f = fopen(p, "r");
        if (!f) continue;
        if (!fgets(type, sizeof type, f)) type[0] = 0;
        fclose(f);
        if (strncmp(type, "Battery", 7)) continue;
        snprintf(p, sizeof p, "/sys/class/power_supply/%s/capacity", e->d_name);
        cap = read_int(p);
        snprintf(p, sizeof p, "/sys/class/power_supply/%s/status", e->d_name);
        if ((f = fopen(p, "r"))) {
            char st[32] = "";
            if (fgets(st, sizeof st, f) && charging) *charging = !strncmp(st, "Charging", 8);
            fclose(f);
        }
        break;
    }
    closedir(d);
    return cap;
}

/* ---- Système ---------------------------------------------------------------- */
const char *hal_model(void)
{
    char b[128] = "";
    FILE *f = fopen("/proc/device-tree/model", "r");
    if (f) { if (!fgets(b, sizeof b, f)) b[0] = 0; fclose(f); }
    if (strstr(b, "N78") || strstr(b, "iPod")) return "iPod touch 5";
    return b[0] ? "QEMU (simulateur)" : "?";
}

int hal_poweroff(void)
{
    return system("poweroff") == 0 ? 0 : -1;
}

/* Mode disque : le stockage est prêté à l'ordinateur par USB (ipod-storage). */
int hal_diskmode(int on, char *msg, size_t n)
{
    if (n) msg[0] = 0;
    if (!on) return system("ipod-storage disk off >/dev/null 2>&1") == 0 ? 0 : -1;
    FILE *p = popen("ipod-storage disk on 2>&1", "r");
    size_t len = p && n ? fread(msg, 1, n - 1, p) : 0;
    if (n) msg[len] = 0;
    return p && pclose(p) == 0 ? 0 : -1;
}
