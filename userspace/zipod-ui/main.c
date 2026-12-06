/*
 * zipod-ui : point d'entrée et couche matérielle (écran, tactile, boutons,
 * veille, rétroéclairage, batterie).
 *
 * Correspondance des boutons de l'iPod touch 5 :
 *   bouton principal  KEY_HOMEPAGE   (QEMU : Échap)
 *   marche/veille     KEY_POWER      (QEMU : P)
 *   volume +/-        KEY_VOLUMEUP / KEY_VOLUMEDOWN (QEMU : flèches haut/bas)
 *   lecture/pause     KEY_PLAYPAUSE  (QEMU : espace) — télécommande du casque
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include "ui.h"

int ui_scale_pct = 100;
int autosleep_min = 5;

static lv_display_t *disp;
static lv_indev_t *touch;
static int keyfd[8], nkeyfd;
static int sleeping;
static int tty = -1;

/* ---- Horloge pour LVGL --------------------------------------------------- */
static uint32_t tick_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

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
        if (BIT(ev, EV_ABS) && BIT(abs, ABS_X) && !touch) {
            /* écran tactile (ou tablette virtio sous QEMU) */
            close(fd);
            touch = lv_evdev_create(LV_INDEV_TYPE_POINTER, path);
            continue;
        }
        if (BIT(ev, EV_KEY) && (BIT(key, KEY_ESC) || BIT(key, KEY_POWER) ||
                                BIT(key, KEY_HOMEPAGE) || BIT(key, KEY_VOLUMEUP)) && nkeyfd < 8) {
            keyfd[nkeyfd++] = fd;         /* boutons physiques / clavier */
            continue;
        }
        close(fd);
    }
    closedir(d);
}

static void volume_step(int delta)
{
    char buf[32];
    snprintf(buf, sizeof buf, "volume %+d", delta);
    zm_cmd("%s", buf);
    player_poll();
    char t[32];
    snprintf(t, sizeof t, LV_SYMBOL_VOLUME_MAX "  %d %%", player.volume);
    toast(t);
}

static void on_key(int code, int value)
{
    if (value == 0) return;                      /* relâchement */
    int repeat = value == 2;
    switch (code) {
    case KEY_POWER: case KEY_P: case KEY_SLEEP:
        if (!repeat) hal_sleep(!sleeping);
        break;
    case KEY_HOMEPAGE: case KEY_ESC: case KEY_HOME:
        if (repeat) break;
        if (sleeping) hal_sleep(0);
        else nav_home();
        break;
    case KEY_VOLUMEUP: case KEY_UP: case KEY_KPPLUS:
        volume_step(+5);
        break;
    case KEY_VOLUMEDOWN: case KEY_DOWN: case KEY_KPMINUS:
        volume_step(-5);
        break;
    case KEY_PLAYPAUSE: case KEY_SPACE:
        if (!repeat) { zm_cmd("toggle"); player_poll(); }
        break;
    case KEY_NEXTSONG: case KEY_RIGHT:
        if (!repeat && !sleeping) { zm_cmd("next"); player_poll(); }
        break;
    case KEY_PREVIOUSSONG: case KEY_LEFT:
        if (!repeat && !sleeping) { zm_cmd("prev"); player_poll(); }
        break;
    }
    if (!sleeping) lv_display_trigger_activity(NULL);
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

/* ---- Veille : écran éteint, la musique continue (comme un iPod) ---------
 * Écran noir + rétroéclairage coupé (c'est lui qui consomme sur l'iPod).
 * Le tactile est ignoré ; les boutons de volume et lecture restent actifs. */
void hal_sleep(int on)
{
    if (on == sleeping) return;
    sleeping = on;
    static int saved = -1;
    if (on) {
        saved = hal_brightness_get();
        if (saved >= 0) hal_brightness_set(0);
        lv_obj_remove_flag(lv_layer_sys(), LV_OBJ_FLAG_HIDDEN);   /* écran noir */
        if (touch) lv_indev_enable(touch, false);
    } else {
        lv_obj_add_flag(lv_layer_sys(), LV_OBJ_FLAG_HIDDEN);
        if (saved > 0) hal_brightness_set(saved);
        if (touch) lv_indev_enable(touch, true);
        lv_display_trigger_activity(NULL);
        lv_obj_invalidate(lv_screen_active());
    }
}

int hal_sleeping(void) { return sleeping; }

static void autosleep_timer(lv_timer_t *t)
{
    (void)t;
    if (!sleeping && autosleep_min > 0 &&
        lv_display_get_inactive_time(NULL) > (uint32_t)autosleep_min * 60000)
        hal_sleep(1);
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

/* ---- Programme principal -------------------------------------------------- */
int main(int argc, char **argv)
{
    const char *fbdev = argc > 1 ? argv[1] : "/dev/fb0";
    if (access(fbdev, R_OK | W_OK)) {
        fprintf(stderr, "zipod-ui : pas d'écran (%s)\n", fbdev);
        return 1;
    }
    tty_graphics();

    lv_init();
    lv_tick_set_cb(tick_ms);
    disp = lv_linux_fbdev_create();
    lv_linux_fbdev_set_file(disp, fbdev);
    int32_t w = lv_display_get_horizontal_resolution(disp);
    ui_scale_pct = w * 100 / 640;            /* 100 % sur l'iPod (640 px de large) */
    if (ui_scale_pct < 40) ui_scale_pct = 40;

    inputs_init();
    lv_timer_create(keys_timer, 20, NULL);
    lv_timer_create(autosleep_timer, 1000, NULL);

    /* couche système : voile noir affiché pendant la veille */
    lv_obj_t *sys = lv_layer_sys();
    lv_obj_set_style_bg_color(sys, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(sys, LV_OPA_COVER, 0);
    lv_obj_add_flag(sys, LV_OBJ_FLAG_HIDDEN);

    fonts_init();
    library_load();
    player_poll();
    lv_screen_load(home_create());
    statusbar_init();

    for (;;) {
        uint32_t next = lv_timer_handler();
        if (next > 30) next = 30;
        usleep(next * 1000);
    }
}
