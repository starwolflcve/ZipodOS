/*
 * zipod-ui — interface graphique de ZipodOS.
 *
 * Pensée pour l'iPod touch 5 (voir docs/INTERFACE.md) :
 *  - écran 640x1136 à 326 ppp : toutes les tailles sont en pixels de l'iPod,
 *    passées par S() pour s'adapter à un autre écran ;
 *  - tactile capacitif : cibles d'au moins 88 px (environ 7 mm) ;
 *  - quatre boutons physiques : principal (retour à l'accueil), veille,
 *    volume + et volume - ;
 *  - rendu logiciel (pas de pilote GPU libre).
 */
#ifndef ZIPOD_UI_H
#define ZIPOD_UI_H

#include "lvgl.h"

/* ---- Mise à l'échelle et dimensions (pixels de l'iPod, écran 640 de large) */
extern int ui_scale_pct;                 /* 100 sur l'iPod */
#define S(px) ((int32_t)((px) * ui_scale_pct / 100))

#define STATUS_H   S(40)                 /* barre d'état */
#define NAVBAR_H   S(88)                 /* barre de titre */
#define ROW_H      S(104)                /* ligne de liste */
#define MARGIN     S(32)

/* ---- Couleurs (thème « nuit violette » de ZipodOS) ----------------------- */
#define COL_BG        0x0E0B1F
#define COL_BG2       0x22144A
#define COL_SURFACE   0x17122E
#define COL_PRESSED   0x2C2357
#define COL_SEP       0x2A2448
#define COL_TEXT      0xFFFFFF
#define COL_TEXT2     0xA9A3C9
#define COL_ACCENT    0x8B5CF6
#define COL_ACCENT2   0xF472B6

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

/* ---- Système -------------------------------------------------------------- */
void hal_sleep(int on);
int hal_sleeping(void);
int hal_brightness_get(void);                    /* -1 si pas de rétroéclairage */
void hal_brightness_set(int pct);
int hal_battery(int *charging);                  /* -1 si pas de batterie */
extern int autosleep_min;                        /* 0 = jamais */

#endif
