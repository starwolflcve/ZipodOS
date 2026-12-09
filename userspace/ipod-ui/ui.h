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

#include <time.h>

#include "lvgl.h"

/* ---- Mise à l'échelle et dimensions (pixels de l'iPod, écran 640x1136) */
extern int ui_scale_pct;                 /* 100 sur l'iPod ; calculé dans main.c */
#define S(px) ((int32_t)((px) * ui_scale_pct / 100))

#define STATUS_H   S(40)                 /* barre d'état */
#define NAVBAR_H   S(88)                 /* barre de titre (44 points, comme iOS) */
#define ROW_H      S(88)                 /* ligne de liste (44 points, comme iOS) */
#define MARGIN     S(32)

/* Accueil (l'écran de verrouillage reprend la même disposition) */
#define CLOCK_H    S(232)                /* de la date au filet sous l'heure */
#define WIDGET_H   S(420)                /* widget « En écoute » */
#define DOCK_W     S(592)
#define DOCK_H     S(164)
#define DOCK_GAP   S(20)                 /* entre le dock et le bas de l'écran */

/* ---- Couleurs : des gris et une seule couleur -------------------------
 * Inspirées des premiers iOS (le noir du premier iPhone, le bleu des
 * curseurs et des interrupteurs, le rouge de « éteindre »), dessinées à
 * plat, comme aujourd'hui. Tout est neutre sauf ce qui se touche et les
 * états actifs, en bleu (COL_ACCENT). Seule couleur fixe : le rouge des
 * actions sans retour. */
#define COL_RED       0xFF3B30           /* « Éteindre » */

/* Apparence (Réglages > Apparence), comme les deux faces de l'iPod touch 5 :
 *   sombre : noir, texte blanc, bleu vif ;
 *   claire : gris très clair et blanc, texte noir, bleu un peu plus foncé.
 * Les styles sont posés à la création des écrans : changer d'apparence
 * reconstruit l'interface (screens.c). */
struct theme {
    const char *name;                    /* « sombre », « clair » (fichier de réglages) */
    int dark;
    uint32_t bg, bg2;                    /* fond ; bas du dégradé de l'accueil */
    uint32_t nav, nav2;                  /* barre de titre : dégradé léger, haut et bas */
    uint32_t surface, pressed, sep;      /* lignes de liste, appui, séparateurs */
    uint32_t text, text2;                /* texte ; texte secondaire */
    uint32_t accent;                     /* la couleur : ce qui se touche, états actifs */
    uint32_t card, card_pr;              /* widget « En écoute » de l'accueil, appuyé */
    lv_opa_t card_opa, card_pr_opa, card_shadow;
    uint32_t dock;                       /* dock des applications (verre) */
    lv_opa_t dock_opa, dock_edge;        /* opacité du verre ; de son liseré clair */
    uint32_t toast;                      /* fond des messages brefs (texte blanc) */
    lv_opa_t veil_opa;                   /* voile du menu Éteindre (fond de l'écran) */
};
extern const struct theme theme_dark, theme_light;
extern const struct theme *theme;        /* apparence en cours */
void theme_load(void);                   /* au démarrage : apparence enregistrée */
void theme_set(const struct theme *t);   /* applique et enregistre */

#define COL_BG        (theme->bg)
#define COL_BG2       (theme->bg2)
#define COL_SURFACE   (theme->surface)
#define COL_PRESSED   (theme->pressed)
#define COL_SEP       (theme->sep)
#define COL_TEXT      (theme->text)
#define COL_TEXT2     (theme->text2)
#define COL_ACCENT    (theme->accent)

/* ---- Polices -------------------------------------------------------------- */
enum { F_SMALL, F_SUB, F_SLIDE, F_BODY, F_BODY_B, F_TITLE, F_LARGE, F_CLOCK,
       F_ICON, F_ICON_L, F_COUNT };
extern const lv_font_t *font[F_COUNT];
void fonts_init(void);

/* Grande horloge « 22:38 » : heures et minutes, et deux-points remontés au
 * milieu des chiffres (Inter les place pour les minuscules, trop bas). */
lv_obj_t *clock_create(lv_obj_t *parent, const lv_font_t *f, uint32_t color);
void clock_set(lv_obj_t *clock, int hours, int minutes);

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
void nav_replace(lv_obj_t *home, lv_obj_t *top);  /* nouvelle pile, en fondu */
void navbar_set_action(lv_obj_t *scr, const char *symbol, lv_event_cb_t cb);

/* ---- Éléments communs ---------------------------------------------------- */
void one_line(lv_obj_t *label, const lv_font_t *f, int32_t width);
/* Listes : les lignes qui se suivent forment un groupe. Sous un titre de
 * section, le groupe est en retrait et arrondi (les Réglages de l'iPhone) ;
 * sans titre (longues listes de morceaux), il prend toute la largeur. */
lv_obj_t *list_section(lv_obj_t *parent, const char *title);
lv_obj_t *list_group(lv_obj_t *parent);           /* groupe en cours, ou nouveau */
lv_obj_t *list_row(lv_obj_t *parent, const char *text, const char *sub,
                   const char *right, lv_event_cb_t cb, void *data);
lv_obj_t *list_note(lv_obj_t *parent, const char *text);
lv_obj_t *round_button(lv_obj_t *parent, const char *symbol, const lv_font_t *f,
                       int size, lv_event_cb_t cb, void *data);
void button_primary(lv_obj_t *b);                /* lecture : disque plein, couleur du texte */
void slider_style(lv_obj_t *s);                  /* piste, remplissage bleu, bouton blanc */
void dock_material(lv_obj_t *o);                 /* verre du dock (et de la glissière) */
/* Icône d'application (musique, jeux, reglages), px x px pixels ; NULL si
 * le fichier manque (l'appelant dessine alors une icône de secours). */
const lv_image_dsc_t *app_icon(const char *name, int px);
void statusbar_init(void);
void statusbar_update(void);
void statusbar_set_locked(int on);               /* cadenas au milieu */
void toast(const char *text);

/* ---- Écrans --------------------------------------------------------------- */
lv_obj_t *home_create(void);
void home_refresh(void);
/* Morceaux de l'accueil, repris par l'écran de verrouillage */
int32_t home_gap(void);                        /* espace entre l'heure, le widget et le dock */
void clock_block(lv_obj_t *parent, int32_t y, lv_obj_t **date, lv_obj_t **clock);
void date_set(lv_obj_t *date, const struct tm *tm);       /* « Lundi 7 décembre » */
struct np_widget {                             /* widget « En écoute » */
    lv_obj_t *card, *title, *artist, *album, *bar, *elapsed, *left, *play;
};
void np_widget_create(struct np_widget *n, lv_obj_t *parent, int32_t y, lv_event_cb_t on_open);
void np_widget_refresh(struct np_widget *n);
void music_open(void);
void nowplaying_open(void);
void games_open(void);
void settings_open(void);
lv_obj_t *settings_create(void);
void diskmode_open(void);
extern int diskmode_active;                    /* stockage prêté à l'ordinateur */

/* ---- Écran de verrouillage (lock.c) : l'accueil, la glissière en plus -------- */
void lock_show(void);                          /* au démarrage et à la mise en veille */
int lock_active(void);
void lock_update(void);                        /* après une commande du widget */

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
void reply_field(const char *reply, const char *key, char *out, size_t n);
void library_load(void);
void player_poll(void);
void play_list(const int *idx, int n, int pos);  /* lance une liste de morceaux */
int text_cmp(const char *a, const char *b);      /* tri sans accents ni casse */

/* ---- Bluetooth (bluetooth.c, client du service zbt) ------------------------
 * Réglages > Bluetooth : allumer, chercher, jumeler et connecter casques,
 * enceintes, manettes, claviers et souris. L'état est relu chaque seconde
 * pour la barre d'état et les demandes de code de jumelage. */
int zbt_request(const char *cmd, char **reply);  /* 0 si le service répond */
int zbt_cmd(const char *fmt, ...);
void bt_init(void);                              /* au démarrage (main.c) */
void bt_open(void);                              /* Réglages > Bluetooth */
void bt_settings_row(lv_obj_t *content);         /* ligne « Bluetooth » des Réglages */
int bt_icon(void);                               /* barre d'état : 0 rien, 1 allumé, 2 connecté */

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
