/*
 * ipod-ui : point d'entrée et comportement des boutons, de la veille et de
 * l'extinction. Le matériel (écran, tactile, boutons, rétroéclairage,
 * batterie) est dans la couche matérielle : hal-linux.c sur l'iPod,
 * userspace/sim/hal-sim.c dans le simulateur.
 *
 * Boutons de l'iPod touch 5 :
 *   bouton principal  1 appui : accueil (ou réveil) ; 2 appuis rapides : En écoute
 *                     (sans effet sur l'écran verrouillé)
 *   marche/veille     appui court : veille/réveil ; maintenu 2 s : éteindre
 *   volume +/-        volume de la musique
 *   lecture/pause     télécommande du casque (et morceau précédent/suivant)
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "ui.h"

int ui_scale_pct = 100;
int autosleep_min = 5;

static int sleeping;

/* ---- Horloge pour LVGL --------------------------------------------------- */
static uint32_t tick_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* ---- Boutons -------------------------------------------------------------- */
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

/* Bouton marche/veille : l'action dépend de la durée d'appui, comme sur
 * l'iPod. Appui court : veille/réveil. Maintenu 2 s : proposer d'éteindre. */
#define POWER_HOLD_MS 2000
static uint32_t power_down_at;            /* 0 = bouton relâché */
static int power_fired;
static uint32_t home_last;                /* dernier appui sur le bouton principal */

static void power_timer(lv_timer_t *t)
{
    (void)t;
    if (power_down_at && !power_fired && tick_ms() - power_down_at >= POWER_HOLD_MS) {
        power_fired = 1;
        if (sleeping) hal_sleep(0);
        power_menu_open();
    }
}

void hw_key(enum hw_key k, int value)
{
    if (k == HK_POWER) {
        if (value == 1) { power_down_at = tick_ms(); power_fired = 0; }
        else if (value == 0 && power_down_at) {
            power_down_at = 0;
            if (!power_fired) {
                if (power_menu_active()) power_menu_close();
                else hal_sleep(!sleeping);
            }
        }
        return;
    }
    if (value == 0) return;                      /* relâchement */
    int repeat = value == 2;
    switch (k) {
    case HK_HOME:
        if (repeat) break;
        if (sleeping) { hal_sleep(0); home_last = 0; break; }
        if (power_menu_active()) { power_menu_close(); break; }
        if (lock_active()) break;               /* déverrouiller avec la glissière */
        if (home_last && tick_ms() - home_last < 450) {
            nowplaying_open();                   /* double appui : En écoute */
            home_last = 0;
        } else {
            nav_home();
            home_last = tick_ms();
        }
        break;
    case HK_VOLUP:
        volume_step(+5);
        break;
    case HK_VOLDOWN:
        volume_step(-5);
        break;
    case HK_PLAYPAUSE:
        if (!repeat) { zm_cmd("toggle"); player_poll(); }
        break;
    case HK_NEXT:
        if (!repeat && !sleeping) { zm_cmd("next"); player_poll(); }
        break;
    case HK_PREV:
        if (!repeat && !sleeping) { zm_cmd("prev"); player_poll(); }
        break;
    default:
        break;
    }
    if (!sleeping) lv_display_trigger_activity(NULL);
}

/* ---- Veille : écran éteint, la musique continue (comme un iPod) ---------
 * Écran noir + rétroéclairage coupé (c'est lui qui consomme sur l'iPod).
 * Le tactile est ignoré ; les boutons de volume et lecture restent actifs.
 * L'écran de verrouillage est posé avant d'éteindre : il est là au réveil. */
void hal_sleep(int on)
{
    if (on == sleeping) return;
    sleeping = on;
    static int saved = -1;
    if (on) {
        lock_show();
        saved = hal_brightness_get();
        if (saved >= 0) hal_brightness_set(0);
        lv_obj_remove_flag(lv_layer_sys(), LV_OBJ_FLAG_HIDDEN);   /* écran noir */
        hal_touch_enable(0);
    } else {
        lv_obj_add_flag(lv_layer_sys(), LV_OBJ_FLAG_HIDDEN);
        if (saved > 0) hal_brightness_set(saved);
        hal_touch_enable(1);
        lv_display_trigger_activity(NULL);
        lv_obj_invalidate(lv_screen_active());
    }
}

int hal_sleeping(void) { return sleeping; }

/* Mise en veille automatique : après le délai des Réglages, ou 10 s sur
 * l'écran verrouillé, comme l'iPhone (« Jamais » : jamais, même verrouillé) */
static void autosleep_timer(lv_timer_t *t)
{
    (void)t;
    if (sleeping || autosleep_min <= 0) return;
    uint32_t limit = lock_active() ? 10000 : (uint32_t)autosleep_min * 60000;
    if (lv_display_get_inactive_time(NULL) > limit) hal_sleep(1);
}

/* Journal de LVGL vers stderr, sans un faux message de Tiny TTF (LVGL 9.2) :
 * « cache not allocated » signale seulement un symbole absent de la police
 * Inter, que la police d'icônes dessine juste après. */
static void log_cb(lv_log_level_t level, const char *buf)
{
    (void)level;
    if (!strstr(buf, "cache not allocated")) fputs(buf, stderr);
}

/* ---- Programme principal -------------------------------------------------- */
int main(int argc, char **argv)
{
    lv_init();
    lv_log_register_print_cb(log_cb);
    lv_tick_set_cb(tick_ms);
    lv_display_t *disp = hal_init(argc, argv);
    if (!disp) return 1;
    /* Échelle de l'interface, dessinée pour l'écran de l'iPod (640x1136) :
     * 100 % sur l'iPod. Sur un autre écran, la plus petite des deux échelles
     * (largeur, hauteur), pour que chaque écran tienne en entier. */
    int32_t sw = lv_display_get_horizontal_resolution(disp) * 100 / 640;
    int32_t sh = lv_display_get_vertical_resolution(disp) * 100 / 1136;
    ui_scale_pct = sw < sh ? sw : sh;
    if (ui_scale_pct < 40) ui_scale_pct = 40;
    theme_load();                                /* apparence sombre ou claire */

    lv_timer_create(power_timer, 20, NULL);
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
    bt_init();                                   /* état du Bluetooth, chaque seconde */
    lock_show();                                 /* comme l'iPhone : verrouillé au démarrage */

    for (;;) {
        uint32_t next = lv_timer_handler();
        if (next > 30) next = 30;
        usleep(next * 1000);
    }
}
