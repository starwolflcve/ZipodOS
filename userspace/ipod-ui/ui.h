/*
 * ipod-ui — interface graphique d'ipodOS.
 *
 * Pensée pour l'iPod touch 5 (voir docs/INTERFACE.md) :
 *  - écran 640x1136 à 326 ppp : toutes les tailles sont en pixels de l'iPod,
 *    passées par S() pour s'adapter à un autre écran ;
 *  - tactile capacitif : cibles d'au moins 88 px (environ 7 mm) ;
 *  - quatre boutons physiques : principal (retour à l'accueil), veille,
 *    volume + et volume - ;
 *  - rendu logiciel (pas de pilote GPU libre).
 */
#ifndef IPOD_UI_H
#define IPOD_UI_H

#include "lvgl.h"

/* ---- Mise à l'échelle et dimensions (pixels de l'iPod, écran 640 de large) */
extern int ui_scale_pct;                 /* 100 sur l'iPod */
#define S(px) ((int32_t)((px) * ui_scale_pct / 100))

#define STATUS_H   S(40)                 /* barre d'état */
#define NAVBAR_H   S(88)                 /* barre de titre */
#define ROW_H      S(104)                /* ligne de liste */
#define MARGIN     S(32)

/* ---- Couleurs d'ipodOS : bleu marine, bleu glacier, jaune citron -------
 * Bleu marine : les fonds. Bleu glacier : ce qui se touche (retour, curseurs).
 * Jaune citron : l'action principale (lecture) et les états actifs. */
#define COL_NAVY      0x0A1F44           /* bleu marine (icônes sur fond clair) */
#define COL_BG        0x081833
#define COL_BG2       0x133366
#define COL_SURFACE   0x0E2147
#define COL_PRESSED   0x1B3768
#define COL_SEP       0x1F3866
#define COL_TEXT      0xFFFFFF
#define COL_TEXT2     0x9FBAD6           /* texte secondaire, gris glacier */
#define COL_ACCENT    0x8FD6F5           /* bleu glacier */
#define COL_ICE_LIGHT 0xD4F1FC
#define COL_BLUE      0x3F86CC           /* entre glacier et marine (dégradés) */
#define COL_ACCENT2   0xFFE94A           /* jaune citron */
#define COL_LEMON_DK  0xEFCF1F

/* ---- Polices -------------------------------------------------------------- */
enum { F_SMALL, F_SUB, F_BODY, F_BODY_B, F_TITLE, F_LARGE, F_CLOCK, F_ICON, F_ICON_L, F_COUNT };
extern const lv_font_t *font[F_COUNT];
void fonts_init(void);

/* ---- Navigation (pile d'écrans, comme sur l'iPod) ------------------------ */
struct scr_info {                                 /* données d'un écran de la pile */
    lv_obj_t *bar, *content;
    int *ids, n;                                  /* morceaux listés (numéros zmusic) */
};
lv_obj_t *screen_new(const char *title, const char *back);
lv_obj_t *screen_content(lv_obj_t *scr);          /* zone sous la barre de titre */
struct scr_info *screen_info(lv_obj_t *scr);
void nav_push(lv_obj_t *scr);
void nav_pop(void);
void nav_home(void);
void navbar_set_action(lv_obj_t *scr, const char *symbol, lv_event_cb_t cb);

/* ---- Éléments communs ---------------------------------------------------- */
void one_line(lv_obj_t *label, const lv_font_t *f, int32_t width);
lv_obj_t *list_section(lv_obj_t *parent, const char *title);
lv_obj_t *list_row(lv_obj_t *parent, const char *text, const char *sub,
                   const char *right, lv_event_cb_t cb, void *data);
lv_obj_t *list_note(lv_obj_t *parent, const char *text);
lv_obj_t *round_button(lv_obj_t *parent, const char *symbol, const lv_font_t *f,
                       int size, lv_event_cb_t cb, void *data);
void statusbar_init(void);
void statusbar_update(void);
void toast(const char *text);

/* ---- Écrans --------------------------------------------------------------- */
lv_obj_t *home_create(void);
void home_refresh(void);
void music_open(void);
void nowplaying_open(void);
void games_open(void);
void settings_open(void);
void diskmode_open(void);
extern int diskmode_active;                    /* stockage prêté à l'ordinateur */

/* ---- Musique (client du service zmusic) ---------------------------------- */
struct song {
    int idx;                    /* numéro dans la bibliothèque de zmusic */
    int trackno;
    char *artist, *album, *title;
};
struct player {
    int state;                  /* 0 arrêt, 1 lecture, 2 pause */
    int index;                  /* morceau en cours (bibliothèque), -1 sinon */
    char title[160], artist[128], album[128];
    double elapsed, duration;
    int volume, shuffle, repeat, tracks;
};
extern struct song *songs;
extern int nsongs;
extern struct player player;

int zm_request(const char *cmd, char **reply);   /* 0 si le service répond */
int zm_cmd(const char *fmt, ...);
void library_load(void);
void player_poll(void);
void play_list(const int *idx, int n, int pos);  /* lance une liste de morceaux */
int text_cmp(const char *a, const char *b);      /* tri sans accents ni casse */

/* ---- Système (main.c) ------------------------------------------------------ */
void hal_sleep(int on);
int hal_sleeping(void);
void power_menu_open(void);
void power_menu_close(void);
int power_menu_active(void);
extern int autosleep_min;                        /* 0 = jamais */

/* Boutons de l'iPod. La couche matérielle appelle hw_key() avec value :
 * 1 appui, 0 relâchement, 2 répétition (bouton maintenu). */
enum hw_key { HK_HOME, HK_POWER, HK_VOLUP, HK_VOLDOWN, HK_PLAYPAUSE, HK_NEXT, HK_PREV };
void hw_key(enum hw_key k, int value);

/* ---- Couche matérielle ------------------------------------------------------
 * hal-linux.c sur l'iPod et sous QEMU ; userspace/sim/hal-sim.c dans le
 * simulateur sur ordinateur. Le reste de l'interface est commun. */
lv_display_t *hal_init(int argc, char **argv);   /* écran et entrées ; NULL si pas d'écran */
void hal_touch_enable(int on);
int hal_brightness_get(void);                    /* -1 si pas de rétroéclairage */
void hal_brightness_set(int pct);
int hal_battery(int *charging);                  /* -1 si pas de batterie */
const char *hal_model(void);                     /* nom de l'appareil (Réglages) */
int hal_poweroff(void);                          /* ne revient qu'en cas d'échec */
int hal_diskmode(int on, char *msg, size_t n);   /* 0 si prêt ; sinon msg explique */

/* Racine du système de fichiers : "" sur l'iPod, "." dans le simulateur
 * (qui tourne dans out/sim/, une copie miniature de l'arborescence). */
#ifndef IPOD_ROOT
#define IPOD_ROOT ""
#endif
#define MEDIA IPOD_ROOT "/media/ipod"            /* stockage : Musique, Jeux */

#endif
