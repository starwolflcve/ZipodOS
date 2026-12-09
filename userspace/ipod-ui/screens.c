/*
 * ipod-ui : écrans d'accueil, de musique, de jeux, de réglages et mode disque.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "ui.h"

/* Architecture du processeur, pour les Réglages */
#if defined(__arm__)
#define CPU_ARCH "ARMv7"
#elif defined(__aarch64__)
#define CPU_ARCH "ARM 64 bits"
#else
#define CPU_ARCH "x86-64"
#endif

static const char *jours[] = { "dimanche", "lundi", "mardi", "mercredi", "jeudi", "vendredi", "samedi" };
static const char *mois[] = { "janvier", "février", "mars", "avril", "mai", "juin", "juillet",
                              "août", "septembre", "octobre", "novembre", "décembre" };

/* « Lundi » en gras, « 7 décembre » en gris : les deux morceaux d'une date
 * créée par clock_block() */
void date_set(lv_obj_t *date, const struct tm *tm)
{
    char j[16], d[32];
    snprintf(j, sizeof j, "%s", jours[tm->tm_wday]);
    j[0] -= 'a' - 'A';
    snprintf(d, sizeof d, " %d %s", tm->tm_mday, mois[tm->tm_mon]);
    lv_span_set_text(lv_spangroup_get_child(date, 0), j);
    lv_span_set_text(lv_spangroup_get_child(date, 1), d);
    lv_spangroup_refr_mode(date);
}

/* ---- Icônes d'applications ------------------------------------------------ */
static lv_obj_t *app_tile(lv_obj_t *parent, uint32_t c1, uint32_t c2, int size)
{
    lv_obj_t *t = lv_obj_create(parent);
    lv_obj_set_size(t, size, size);
    lv_obj_set_style_radius(t, size / 4, 0);
    lv_obj_set_style_bg_color(t, lv_color_hex(c1), 0);
    lv_obj_set_style_bg_grad_color(t, lv_color_hex(c2), 0);
    lv_obj_set_style_bg_grad_dir(t, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_border_width(t, 0, 0);
    lv_obj_set_style_pad_all(t, 0, 0);
    lv_obj_set_style_shadow_width(t, S(24), 0);
    lv_obj_set_style_shadow_opa(t, LV_OPA_30, 0);
    lv_obj_set_style_shadow_offset_y(t, S(6), 0);
    lv_obj_remove_flag(t, LV_OBJ_FLAG_SCROLLABLE);
    return t;
}

static void glyph(lv_obj_t *tile, const char *symbol, uint32_t col)
{
    lv_obj_t *l = lv_label_create(tile);
    lv_label_set_text(l, symbol);
    lv_obj_set_style_text_font(l, font[F_ICON_L], 0);
    lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
    lv_obj_center(l);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
}

static lv_obj_t *box(lv_obj_t *parent, int w, int h, int x, int y, uint32_t col, int radius)
{
    lv_obj_t *b = lv_obj_create(parent);
    lv_obj_set_size(b, w, h);
    lv_obj_align(b, LV_ALIGN_CENTER, x, y);
    lv_obj_set_style_bg_color(b, lv_color_hex(col), 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_radius(b, radius, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return b;
}

/* Manette dessinée (pas de symbole « jeu » dans les polices d'icônes) */
static void gamepad(lv_obj_t *tile, int size, uint32_t bg)
{
    int u = size / 24;
    box(tile, 18 * u, 10 * u, 0, u, 0xFFFFFF, 5 * u);
    box(tile, 6 * u, 2 * u, -5 * u, u, bg, u / 2);      /* croix directionnelle */
    box(tile, 2 * u, 6 * u, -5 * u, u, bg, u / 2);
    box(tile, 2 * u + 1, 2 * u + 1, 4 * u, -u / 2, bg, LV_RADIUS_CIRCLE);
    box(tile, 2 * u + 1, 2 * u + 1, 6 * u, 2 * u, bg, LV_RADIUS_CIRCLE);
}

/* ---- Accueil -------------------------------------------------------------
 * De haut en bas : l'heure, le widget « En écoute » (morceau, progression,
 * commandes ; le toucher ouvre l'écran En écoute) et le dock des
 * applications, en bas de l'écran. */
static lv_obj_t *home_scr, *h_time, *h_date;
static struct np_widget h_np;

static void open_music(lv_event_t *e) { (void)e; music_open(); }
static void open_now(lv_event_t *e) { (void)e; nowplaying_open(); }
static void open_games(lv_event_t *e) { (void)e; games_open(); }
static void open_settings(lv_event_t *e) { (void)e; settings_open(); }

/* commandes du widget : l'accueil et l'écran de verrouillage suivent */
static void np_cmd(const char *cmd)
{
    zm_cmd("%s", cmd);
    player_poll();
    home_refresh();
    lock_update();
    statusbar_update();
}

static void on_np_play(lv_event_t *e)
{
    (void)e;
    if (player.state == 0 && player.index < 0) {
        if (!nsongs) { toast("Aucun morceau : copiez de la musique depuis l'ordinateur"); return; }
        zm_cmd("queue all");
        np_cmd("play 0");
    } else {
        np_cmd("toggle");
    }
}

static void on_np_prev(lv_event_t *e) { (void)e; if (player.index >= 0) np_cmd("prev"); }
static void on_np_next(lv_event_t *e) { (void)e; if (player.index >= 0) np_cmd("next"); }

/* Icône d'application : l'image de /usr/share/ipod-ui/icons, ou à défaut
 * une icône dessinée (dégradé et symbole). */
static lv_obj_t *app_image(lv_obj_t *parent, const char *file, int size)
{
    const lv_image_dsc_t *d = app_icon(file, size);
    if (!d) return NULL;
    lv_obj_t *img = lv_image_create(parent);
    lv_image_set_src(img, d);
    lv_obj_set_style_radius(img, size * 22 / 100, 0);    /* pour l'ombre */
    lv_obj_set_style_shadow_width(img, S(24), 0);
    lv_obj_set_style_shadow_opa(img, LV_OPA_30, 0);
    lv_obj_set_style_shadow_offset_y(img, S(6), 0);
    return img;
}

/* Icône du dock, sans nom dessous : la cellule, un peu plus grande que
 * l'icône, est la zone à toucher */
static void app(lv_obj_t *dock, const char *file, uint32_t c1, uint32_t c2,
                const char *symbol, uint32_t icon, lv_event_cb_t cb)
{
    lv_obj_t *cell = lv_obj_create(dock);
    lv_obj_set_size(cell, S(136), S(136));
    lv_obj_set_style_bg_opa(cell, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(cell, 0, 0);
    lv_obj_set_style_pad_all(cell, 0, 0);
    lv_obj_remove_flag(cell, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(cell, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_set_style_opa(cell, LV_OPA_70, LV_STATE_PRESSED);

    lv_obj_t *t = app_image(cell, file, S(120));
    if (!t) {
        t = app_tile(cell, c1, c2, S(120));
        if (symbol) glyph(t, symbol, icon);
        else gamepad(t, S(120), c2);
    }
    lv_obj_center(t);
    lv_obj_remove_flag(t, LV_OBJ_FLAG_CLICKABLE);
}

static lv_obj_t *small_text(lv_obj_t *parent, lv_align_t align, int x, int y)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font[F_SMALL], 0);
    lv_obj_set_style_text_color(l, lv_color_hex(COL_TEXT2), 0);
    lv_obj_align(l, align, x, y);
    return l;
}

static void home_tick(lv_timer_t *t)
{
    (void)t;
    if (hal_sleeping()) return;
    player_poll();
    statusbar_update();
    home_refresh();
}

/* L'accueil est recréé au changement d'apparence : l'ancien emporte son
 * minuteur ; home_scr ne désigne plus que le dernier créé. */
static void home_deleted(lv_event_t *e)
{
    lv_timer_delete(lv_event_get_user_data(e));
    if (lv_event_get_target_obj(e) == home_scr) home_scr = NULL;
}

/* ---- L'heure et le widget « En écoute » -----------------------------------
 * L'écran de verrouillage les reprend à la même place que l'accueil : au
 * déverrouillage, l'heure ne bouge pas. */

/* L'heure, le widget et le dock se partagent la hauteur : trois espaces
 * égaux (sous la barre d'état, entre l'heure et le widget, au-dessus du
 * dock), quelle que soit la hauteur de l'écran. */
int32_t home_gap(void)
{
    int32_t dock_top = lv_display_get_vertical_resolution(NULL) - DOCK_GAP - DOCK_H;
    int32_t gap = (dock_top - STATUS_H - CLOCK_H - WIDGET_H) / 3;
    return gap < S(16) ? S(16) : gap;
}

/* date (jour en gras), puis l'horloge, soulignée d'un filet */
void clock_block(lv_obj_t *parent, int32_t y, lv_obj_t **date, lv_obj_t **clock)
{
    lv_obj_t *d = *date = lv_spangroup_create(parent);
    lv_spangroup_set_mode(d, LV_SPAN_MODE_EXPAND);
    lv_obj_align(d, LV_ALIGN_TOP_MID, 0, y);
    lv_span_t *sp = lv_spangroup_new_span(d);              /* jour */
    lv_style_set_text_font(lv_span_get_style(sp), font[F_BODY_B]);
    lv_style_set_text_color(lv_span_get_style(sp), lv_color_hex(COL_TEXT));
    sp = lv_spangroup_new_span(d);                         /* date */
    lv_style_set_text_font(lv_span_get_style(sp), font[F_BODY]);
    lv_style_set_text_color(lv_span_get_style(sp), lv_color_hex(COL_TEXT2));
    *clock = clock_create(parent, font[F_CLOCK], COL_TEXT);
    lv_obj_align(*clock, LV_ALIGN_TOP_MID, 0, y + S(24));
    lv_obj_t *rule = lv_obj_create(parent);
    lv_obj_set_size(rule, S(56), S(4));
    lv_obj_align(rule, LV_ALIGN_TOP_MID, 0, y + CLOCK_H - S(4));
    lv_obj_set_style_radius(rule, S(2), 0);
    lv_obj_set_style_bg_color(rule, lv_color_hex(COL_ACCENT), 0);
    lv_obj_set_style_border_width(rule, 0, 0);
    lv_obj_remove_flag(rule, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
}

/* Widget « En écoute » : pochette, morceau, progression et commandes. Le
 * toucher appelle on_open (l'accueil ouvre l'écran En écoute ; NULL : rien). */
void np_widget_create(struct np_widget *n, lv_obj_t *parent, int32_t y, lv_event_cb_t on_open)
{
    lv_obj_t *w = n->card = lv_obj_create(parent);
    lv_obj_set_size(w, S(576), WIDGET_H);
    lv_obj_align(w, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_set_style_radius(w, S(36), 0);
    lv_obj_set_style_bg_color(w, lv_color_hex(theme->card), 0);
    lv_obj_set_style_bg_opa(w, theme->card_opa, 0);
    if (theme->card_shadow) {              /* apparence claire : widget posé sur le fond */
        lv_obj_set_style_shadow_width(w, S(40), 0);
        lv_obj_set_style_shadow_offset_y(w, S(8), 0);
        lv_obj_set_style_shadow_color(w, lv_color_black(), 0);
        lv_obj_set_style_shadow_opa(w, theme->card_shadow, 0);
    }
    lv_obj_set_style_border_width(w, 0, 0);
    lv_obj_set_style_pad_all(w, S(28), 0);
    lv_obj_remove_flag(w, LV_OBJ_FLAG_SCROLLABLE);
    if (on_open) {
        lv_obj_set_style_bg_color(w, lv_color_hex(theme->card_pr), LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(w, theme->card_pr_opa, LV_STATE_PRESSED);
        lv_obj_add_event_cb(w, on_open, LV_EVENT_CLICKED, NULL);
    } else {
        lv_obj_remove_flag(w, LV_OBJ_FLAG_CLICKABLE);
    }

    /* pochette par défaut : un carré gris et une note, comme les premiers iOS */
    lv_obj_t *art = app_tile(w, COL_SEP, COL_PRESSED, S(150));
    lv_obj_set_style_radius(art, S(16), 0);
    lv_obj_set_style_shadow_width(art, 0, 0);
    lv_obj_align(art, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_remove_flag(art, LV_OBJ_FLAG_CLICKABLE);
    glyph(art, LV_SYMBOL_AUDIO, COL_TEXT2);

    n->title = lv_label_create(w);
    one_line(n->title, font[F_BODY_B], S(346));
    lv_obj_align(n->title, LV_ALIGN_TOP_LEFT, S(174), S(14));
    n->artist = lv_label_create(w);
    one_line(n->artist, font[F_SUB], S(346));
    lv_obj_align(n->artist, LV_ALIGN_TOP_LEFT, S(174), S(64));
    n->album = lv_label_create(w);
    one_line(n->album, font[F_SUB], S(346));
    lv_obj_set_style_text_color(n->album, lv_color_hex(COL_TEXT2), 0);
    lv_obj_align(n->album, LV_ALIGN_TOP_LEFT, S(174), S(102));

    /* progression (pour avancer dans le morceau : l'écran En écoute) */
    n->bar = lv_bar_create(w);
    lv_obj_set_size(n->bar, S(520), S(8));
    lv_obj_align(n->bar, LV_ALIGN_TOP_MID, 0, S(176));
    lv_obj_set_style_bg_color(n->bar, lv_color_hex(COL_SEP), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(n->bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(n->bar, lv_color_hex(COL_TEXT), LV_PART_INDICATOR);
    lv_obj_remove_flag(n->bar, LV_OBJ_FLAG_CLICKABLE);
    n->elapsed = small_text(w, LV_ALIGN_TOP_LEFT, 0, S(194));
    n->left = small_text(w, LV_ALIGN_TOP_RIGHT, 0, S(194));

    /* commandes */
    lv_obj_t *b = round_button(w, LV_SYMBOL_PREV, font[F_ICON_L], S(100), on_np_prev, NULL);
    lv_obj_align(b, LV_ALIGN_BOTTOM_MID, -S(160), -S(6));
    b = round_button(w, LV_SYMBOL_NEXT, font[F_ICON_L], S(100), on_np_next, NULL);
    lv_obj_align(b, LV_ALIGN_BOTTOM_MID, S(160), -S(6));
    n->play = round_button(w, LV_SYMBOL_PLAY, font[F_ICON_L], S(112), on_np_play, NULL);
    button_primary(n->play);
    lv_obj_align(n->play, LV_ALIGN_BOTTOM_MID, 0, 0);
}

static void mmss(char *b, size_t n, double sec)
{
    int t = sec > 0 ? (int)sec : 0;
    snprintf(b, n, "%d:%02d", t / 60, t % 60);
}

void np_widget_refresh(struct np_widget *n)
{
    char a[16] = "", r[16] = "";
    int dur = (int)player.duration, playing = player.index >= 0 && player.state;
    /* artiste en texte ; sans lecture, le nombre de morceaux en texte secondaire */
    lv_obj_set_style_text_color(n->artist, lv_color_hex(playing ? COL_TEXT : COL_TEXT2), 0);
    if (playing) {
        lv_label_set_text(n->title, player.title);
        lv_label_set_text(n->artist, player.artist);
        lv_label_set_text(n->album, player.album);
        mmss(a, sizeof a, player.elapsed);
        if (dur > 0) { r[0] = '-'; mmss(r + 1, sizeof r - 1, player.duration - player.elapsed); }
    } else {
        lv_label_set_text(n->title, "Aucune lecture");
        lv_label_set_text_fmt(n->artist, nsongs > 1 ? "%d morceaux" : nsongs ? "%d morceau" : "Bibliothèque vide", nsongs);
        lv_label_set_text(n->album, nsongs ? "Touchez " LV_SYMBOL_PLAY " pour écouter" : "");
        dur = 0;
    }
    lv_bar_set_range(n->bar, 0, dur > 0 ? dur : 1);
    lv_bar_set_value(n->bar, dur > 0 ? (int)player.elapsed : 0, LV_ANIM_OFF);
    lv_label_set_text(n->elapsed, a);
    lv_label_set_text(n->left, r);
    lv_label_set_text(lv_obj_get_child(n->play, 0), player.state == 1 ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
}

lv_obj_t *home_create(void)
{
    home_scr = lv_obj_create(NULL);
    lv_obj_t *s = home_scr;
    lv_obj_set_style_bg_color(s, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_grad_color(s, lv_color_hex(COL_BG2), 0);
    lv_obj_set_style_bg_grad_dir(s, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_text_color(s, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_text_font(s, font[F_BODY], 0);
    lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);

    int32_t gap = home_gap(), y = STATUS_H + gap;
    clock_block(s, y, &h_date, &h_time);

    /* dock : les applications, en bas de l'écran */
    lv_obj_t *dock = lv_obj_create(s);
    lv_obj_set_size(dock, DOCK_W, DOCK_H);
    lv_obj_align(dock, LV_ALIGN_BOTTOM_MID, 0, -DOCK_GAP);
    lv_obj_set_style_radius(dock, S(44), 0);
    dock_material(dock);
    lv_obj_set_style_pad_all(dock, 0, 0);
    lv_obj_set_flex_flow(dock, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(dock, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(dock, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    /* icônes de secours (fichier absent) : noires, comme les vraies */
    app(dock, "musique", 0x3A3A3C, 0x1C1C1E, LV_SYMBOL_AUDIO, 0xFFFFFF, open_music);
    app(dock, "jeux", 0x3A3A3C, 0x1C1C1E, NULL, 0, open_games);
    app(dock, "reglages", 0x3A3A3C, 0x1C1C1E, LV_SYMBOL_SETTINGS, 0xFFFFFF, open_settings);

    /* widget « En écoute », entre l'heure et le dock */
    np_widget_create(&h_np, s, y + CLOCK_H + gap, open_now);

    lv_timer_t *tick = lv_timer_create(home_tick, 1000, NULL);
    lv_obj_add_event_cb(s, home_deleted, LV_EVENT_DELETE, tick);
    home_refresh();
    return s;
}

void home_refresh(void)
{
    if (!home_scr) return;
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    clock_set(h_time, tm.tm_hour, tm.tm_min);
    static lv_obj_t *date_obj;                 /* date écrite une fois par jour */
    static int date_day = -1;
    if (date_obj != h_date || date_day != tm.tm_yday) {
        date_set(h_date, &tm);
        date_obj = h_date;
        date_day = tm.tm_yday;
    }
    np_widget_refresh(&h_np);
}

/* ---- Musique : listes ------------------------------------------------------- */
static void on_song(lv_event_t *e)
{
    int pos = (int)(intptr_t)lv_event_get_user_data(e);
    struct scr_info *in = screen_info(lv_obj_get_screen(lv_event_get_target_obj(e)));
    play_list(in->ids, in->n, pos);
    nowplaying_open();
}

/* Morceaux filtrés par artiste et/ou album (NULL = tous) */
static void songs_open(const char *title, const char *back, const char *artist, const char *album)
{
    lv_obj_t *scr = screen_new(title, back);
    lv_obj_t *c = screen_content(scr);
    struct scr_info *in = screen_info(scr);
    in->ids = malloc((nsongs ? nsongs : 1) * sizeof(int));
    for (int i = 0; i < nsongs; i++) {
        struct song *s = &songs[i];
        if (artist && strcmp(s->artist, artist)) continue;
        if (album && strcmp(s->album, album)) continue;
        char sub[300], num[16] = "";
        if (album) {
            if (s->trackno) snprintf(num, sizeof num, "%d", s->trackno);
        } else {
            snprintf(sub, sizeof sub, "%s · %s", s->artist, s->album);
        }
        lv_obj_t *row = list_row(c, s->title, album ? NULL : sub,
                                 s->idx == player.index && player.state ? LV_SYMBOL_VOLUME_MAX : (num[0] ? num : NULL),
                                 on_song, (void *)(intptr_t)in->n);
        (void)row;
        in->ids[in->n++] = s->idx;
    }
    if (!in->n) list_note(c, "Aucun morceau.");
    nav_push(scr);
}

static void free_data(lv_event_t *e) { free(lv_event_get_user_data(e)); }

/* user_data des lignes : chaîne "artiste\0album" allouée, libérée avec la ligne */
static char *pair(const char *a, const char *b)
{
    size_t la = strlen(a), lb = b ? strlen(b) : 0;
    char *p = malloc(la + lb + 2);
    memcpy(p, a, la + 1);
    if (b) memcpy(p + la + 1, b, lb + 1);
    else p[la + 1] = 0;
    return p;
}

static void on_album(lv_event_t *e)
{
    char *p = lv_event_get_user_data(e);
    char *album = p + strlen(p) + 1;
    songs_open(album, "Albums", p[0] ? p : NULL, album);
}

static void on_artist_all(lv_event_t *e)
{
    char *p = lv_event_get_user_data(e);
    songs_open(p, "Artiste", p, NULL);
}

static void on_artist(lv_event_t *e)
{
    const char *artist = lv_event_get_user_data(e);
    lv_obj_t *scr = screen_new(artist, "Artistes");
    lv_obj_t *c = screen_content(scr);
    int nalb = 0, ntr = 0;
    for (int i = 0; i < nsongs; i++) if (!strcmp(songs[i].artist, artist)) ntr++;
    for (int i = 0; i < nsongs; i++) {
        if (strcmp(songs[i].artist, artist)) continue;
        if (i > 0 && !strcmp(songs[i - 1].artist, artist) && !strcmp(songs[i - 1].album, songs[i].album))
            continue;
        int n = 0;
        for (int j = i; j < nsongs && !strcmp(songs[j].artist, artist) &&
                        !strcmp(songs[j].album, songs[i].album); j++) n++;
        char sub[32];
        snprintf(sub, sizeof sub, n > 1 ? "%d morceaux" : "%d morceau", n);
        char *p = pair(artist, songs[i].album);
        lv_obj_t *row = list_row(c, songs[i].album, sub, LV_SYMBOL_RIGHT, on_album, p);
        lv_obj_add_event_cb(row, free_data, LV_EVENT_DELETE, p);
        nalb++;
    }
    if (nalb > 1) {
        char *p = pair(artist, NULL), sub[32];
        snprintf(sub, sizeof sub, "%d morceaux", ntr);
        lv_obj_t *row = list_row(c, "Tous les morceaux", sub, LV_SYMBOL_RIGHT, on_artist_all, p);
        lv_obj_add_event_cb(row, free_data, LV_EVENT_DELETE, p);
        lv_obj_move_to_index(row, 0);
    }
    nav_push(scr);
}

static void artists_open(lv_event_t *e)
{
    (void)e;
    lv_obj_t *scr = screen_new("Artistes", "Musique");
    lv_obj_t *c = screen_content(scr);
    for (int i = 0; i < nsongs; i++) {
        if (i > 0 && !strcmp(songs[i - 1].artist, songs[i].artist)) continue;
        int n = 0, a = 0;
        for (int j = i; j < nsongs && !strcmp(songs[j].artist, songs[i].artist); j++) {
            n++;
            if (j == i || strcmp(songs[j - 1].album, songs[j].album)) a++;
        }
        char sub[64];
        snprintf(sub, sizeof sub, "%d album%s · %d morceau%s", a, a > 1 ? "s" : "", n, n > 1 ? "x" : "");
        char *p = strdup(songs[i].artist);
        lv_obj_t *row = list_row(c, songs[i].artist, sub, LV_SYMBOL_RIGHT, on_artist, p);
        lv_obj_add_event_cb(row, free_data, LV_EVENT_DELETE, p);
    }
    if (!nsongs) list_note(c, "Aucun artiste.");
    nav_push(scr);
}

struct alb { const char *album, *artist; };
static int alb_cmp(const void *a, const void *b)
{
    const struct alb *x = a, *y = b;
    int c = text_cmp(x->album, y->album);
    return c ? c : text_cmp(x->artist, y->artist);
}

static void albums_open(lv_event_t *e)
{
    (void)e;
    lv_obj_t *scr = screen_new("Albums", "Musique");
    lv_obj_t *c = screen_content(scr);
    struct alb *a = malloc((nsongs ? nsongs : 1) * sizeof *a);
    int n = 0;
    for (int i = 0; i < nsongs; i++) {
        if (i > 0 && !strcmp(songs[i - 1].artist, songs[i].artist) &&
            !strcmp(songs[i - 1].album, songs[i].album)) continue;
        a[n].album = songs[i].album;
        a[n].artist = songs[i].artist;
        n++;
    }
    qsort(a, n, sizeof *a, alb_cmp);
    for (int i = 0; i < n; i++) {
        char *p = pair(a[i].artist, a[i].album);
        lv_obj_t *row = list_row(c, a[i].album, a[i].artist, LV_SYMBOL_RIGHT, on_album, p);
        lv_obj_add_event_cb(row, free_data, LV_EVENT_DELETE, p);
    }
    free(a);
    if (!n) list_note(c, "Aucun album.");
    nav_push(scr);
}

static void all_songs(lv_event_t *e) { (void)e; songs_open("Morceaux", "Musique", NULL, NULL); }

static void shuffle_all(lv_event_t *e)
{
    (void)e;
    if (!nsongs) return;
    zm_cmd("shuffle on");
    zm_cmd("queue all");
    zm_cmd("play %d", rand() % nsongs);
    player_poll();
    nowplaying_open();
}

void music_open(void)
{
    lv_obj_t *scr = screen_new("Musique", "Accueil");
    lv_obj_t *c = screen_content(scr);
    navbar_set_action(scr, LV_SYMBOL_PLAY, open_now);
    if (!nsongs) {
        list_section(c, "Bibliothèque vide");
        list_note(c, "Branchez l'iPod à l'ordinateur et activez le mode disque "
                     "(Réglages), puis copiez votre musique dans le dossier Musique. "
                     "Formats lus : MP3, FLAC, OGG et WAV.");
        nav_push(scr);
        return;
    }
    char n[32];
    int nart = 0, nalb = 0;
    for (int i = 0; i < nsongs; i++) {
        if (i == 0 || strcmp(songs[i - 1].artist, songs[i].artist)) nart++;
        if (i == 0 || strcmp(songs[i - 1].artist, songs[i].artist) ||
            strcmp(songs[i - 1].album, songs[i].album)) nalb++;
    }
    list_section(c, "Bibliothèque");
    snprintf(n, sizeof n, "%d", nart);
    list_row(c, LV_SYMBOL_AUDIO "   Artistes", NULL, n, artists_open, NULL);
    snprintf(n, sizeof n, "%d", nalb);
    list_row(c, LV_SYMBOL_IMAGE "   Albums", NULL, n, albums_open, NULL);
    snprintf(n, sizeof n, "%d", nsongs);
    list_row(c, LV_SYMBOL_LIST "   Morceaux", NULL, n, all_songs, NULL);
    list_section(c, "Lecture");
    list_row(c, LV_SYMBOL_SHUFFLE "   Lecture aléatoire", NULL, NULL, shuffle_all, NULL);
    nav_push(scr);
}

/* ---- Jeux ----------------------------------------------------------------- */
static void on_game(lv_event_t *e)
{
    (void)e;
    toast("Le lancement des jeux arrive bientôt");
}

void games_open(void)
{
    lv_obj_t *scr = screen_new("Jeux", "Accueil");
    lv_obj_t *c = screen_content(scr);
    int n = 0;
    DIR *d = opendir(MEDIA "/Jeux");
    struct dirent *e;
    while (d && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        if (!n) list_section(c, "Jeux installés");
        list_row(c, e->d_name, NULL, LV_SYMBOL_RIGHT, on_game, NULL);
        n++;
    }
    if (d) closedir(d);
    if (!n) {                                  /* l'icône du dock, en grand */
        lv_obj_t *t = app_image(c, "jeux", S(200));
        if (!t) {
            t = app_tile(c, 0x3A3A3C, 0x1C1C1E, S(200));
            gamepad(t, S(200), 0x1C1C1E);
        }
        lv_obj_set_style_margin_top(t, S(120), 0);
        lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_t *l = lv_label_create(c);
        lv_label_set_text(l, "Aucun jeu installé");
        lv_obj_set_style_text_font(l, font[F_TITLE], 0);
        lv_obj_set_style_margin_top(l, S(48), 0);
        lv_obj_t *note = list_note(c, "Les jeux se copieront dans le dossier Jeux du disque "
                                      "IPOD, comme la musique.");
        lv_obj_set_style_text_align(note, LV_TEXT_ALIGN_CENTER, 0);
    }
    nav_push(scr);
}

/* ---- Réglages -------------------------------------------------------------- */
static const char *repeat_txt[] = { "Non", "Tout", "Un" };
static const int sleep_opts[] = { 1, 2, 5, 10, 0 };

static void set_right(lv_obj_t *row, const char *txt)
{
    lv_obj_t *r = lv_obj_get_child(row, lv_obj_get_child_count(row) - 1);
    lv_label_set_text(r, txt);
}

static void on_shuffle(lv_event_t *e)
{
    lv_obj_t *sw = lv_event_get_target_obj(e);
    zm_cmd(lv_obj_has_state(sw, LV_STATE_CHECKED) ? "shuffle on" : "shuffle off");
}

static void on_repeat(lv_event_t *e)
{
    player_poll();
    int r = (player.repeat + 1) % 3;
    zm_cmd("repeat %s", r == 1 ? "all" : r == 2 ? "one" : "off");
    set_right(lv_event_get_target_obj(e), repeat_txt[r]);
}

static void on_rescan(lv_event_t *e)
{
    (void)e;
    zm_cmd("scan");
    library_load();
    char t[64];
    snprintf(t, sizeof t, "%d morceau%s", nsongs, nsongs > 1 ? "x" : "");
    toast(t);
}

static void sleep_label(char *b, size_t n)
{
    if (autosleep_min) snprintf(b, n, "%d min", autosleep_min);
    else snprintf(b, n, "Jamais");
}

static void on_autosleep(lv_event_t *e)
{
    int i = 0;
    while (i < 5 && sleep_opts[i] != autosleep_min) i++;
    autosleep_min = sleep_opts[(i + 1) % 5];
    char b[16];
    sleep_label(b, sizeof b);
    set_right(lv_event_get_target_obj(e), b);
}

static void on_brightness(lv_event_t *e)
{
    hal_brightness_set(lv_slider_get_value(lv_event_get_target_obj(e)));
}

static void open_disk(lv_event_t *e) { (void)e; diskmode_open(); }

static void info_row(lv_obj_t *c, const char *k, const char *v)
{
    list_row(c, k, NULL, v, NULL, NULL);
}

/* ---- Apparence : deux iPod miniatures, face avant noire ou blanche ------- */
static void appearance_rebuild(void *p)
{
    (void)p;
    struct scr_info *in = screen_info(lv_screen_active());
    int32_t y = in ? lv_obj_get_scroll_y(in->content) : 0;
    statusbar_init();
    lv_obj_t *s = settings_create();
    nav_replace(home_create(), s);
    lv_obj_update_layout(s);
    lv_obj_scroll_to_y(screen_content(s), y, LV_ANIM_OFF);   /* même position */
}

static void on_appearance(lv_event_t *e)
{
    const struct theme *t = lv_event_get_user_data(e);
    /* rien si c'est déjà l'apparence, ou si l'écran est en train de partir */
    if (t == theme || lv_obj_get_screen(lv_event_get_target_obj(e)) != lv_screen_active())
        return;
    theme_set(t);
    lv_async_call(appearance_rebuild, NULL);   /* pas dans l'écran qu'on supprime */
}

static lv_obj_t *mini(lv_obj_t *parent, int w, int h, int x, int y, uint32_t col,
                      lv_opa_t opa, int radius)
{
    lv_obj_t *b = box(parent, w, h, x, y, col, radius);
    lv_obj_set_style_bg_opa(b, opa, 0);
    return b;
}

static void appearance_choice(lv_obj_t *parent, const struct theme *t, const char *name)
{
    int sel = t == theme;
    lv_obj_t *cell = lv_obj_create(parent);
    lv_obj_set_size(cell, S(220), S(380));
    lv_obj_set_style_bg_opa(cell, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(cell, 0, 0);
    lv_obj_set_style_pad_all(cell, 0, 0);
    lv_obj_set_style_opa(cell, LV_OPA_70, LV_STATE_PRESSED);
    lv_obj_remove_flag(cell, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(cell, on_appearance, LV_EVENT_CLICKED, (void *)t);

    /* l'iPod : face avant noire (sombre) ou blanche (claire), écran, bouton principal */
    lv_obj_t *body = lv_obj_create(cell);
    lv_obj_set_size(body, S(132), S(250));
    lv_obj_align(body, LV_ALIGN_TOP_MID, 0, S(8));
    lv_obj_set_style_radius(body, S(22), 0);
    lv_obj_set_style_bg_color(body, lv_color_hex(t->dark ? 0x1C1C1E : 0xFFFFFF), 0);
    lv_obj_set_style_border_color(body, lv_color_hex(sel ? COL_ACCENT : COL_SEP), 0);
    lv_obj_set_style_border_width(body, sel ? S(5) : 2, 0);
    lv_obj_set_style_pad_all(body, 0, 0);
    lv_obj_remove_flag(body, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *ecran = mini(body, S(108), S(184), 0, -S(4), t->bg, LV_OPA_COVER, S(4));
    lv_obj_set_style_bg_grad_color(ecran, lv_color_hex(t->bg2), 0);
    lv_obj_set_style_bg_grad_dir(ecran, LV_GRAD_DIR_VER, 0);
    lv_obj_t *bouton = mini(body, S(16), S(16), 0, S(107), 0, LV_OPA_TRANSP, LV_RADIUS_CIRCLE);
    lv_obj_set_style_border_width(bouton, 2, 0);
    lv_obj_set_style_border_color(bouton, lv_color_hex(t->dark ? 0x3A3A3C : 0xD1D1D6), 0);

    /* l'accueil en miniature : date, heure, widget En écoute, dock */
    mini(ecran, S(30), S(5), 0, -S(76), t->text2, LV_OPA_COVER, S(3));
    mini(ecran, S(48), S(12), 0, -S(62), t->text, LV_OPA_COVER, S(6));
    lv_obj_t *w = mini(ecran, S(92), S(62), 0, -S(6), t->card, t->card_opa, S(8));
    mini(w, S(18), S(18), -S(28), -S(14), t->sep, LV_OPA_COVER, S(3));
    mini(w, S(40), S(6), S(12), -S(18), t->text, LV_OPA_COVER, S(3));
    mini(w, S(28), S(5), S(6), -S(8), t->text2, LV_OPA_COVER, S(3));
    mini(w, S(76), S(3), 0, S(5), t->sep, LV_OPA_COVER, 0);
    mini(w, S(14), S(14), 0, S(19), t->text, LV_OPA_COVER, LV_RADIUS_CIRCLE);
    lv_obj_t *dock = mini(ecran, S(100), S(28), 0, S(74), t->dock, t->dock_opa, S(8));
    static const char *const files[] = { "musique", "jeux", "reglages" };
    static const uint32_t colors[] = { 0x2C2C2E, 0x2C2C2E, 0x2C2C2E };
    for (int i = 0; i < 3; i++) {
        const lv_image_dsc_t *d = app_icon(files[i], S(18));
        if (d) {
            lv_obj_t *img = lv_image_create(dock);
            lv_image_set_src(img, d);
            lv_obj_align(img, LV_ALIGN_CENTER, S(-28 + 28 * i), 0);
        } else {
            mini(dock, S(18), S(18), S(-28 + 28 * i), 0, colors[i], LV_OPA_COVER, S(5));
        }
    }

    lv_obj_t *l = lv_label_create(cell);
    lv_label_set_text(l, name);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, S(276));

    /* case à cocher ronde, comme les choix de l'iPod */
    lv_obj_t *c = mini(cell, S(44), S(44), 0, S(158), sel ? COL_ACCENT : 0,
                       sel ? LV_OPA_COVER : LV_OPA_TRANSP, LV_RADIUS_CIRCLE);
    if (sel) {
        lv_obj_t *ok = lv_label_create(c);
        lv_label_set_text(ok, LV_SYMBOL_OK);
        lv_obj_set_style_text_font(ok, font[F_SMALL], 0);
        lv_obj_set_style_text_color(ok, lv_color_hex(COL_BG), 0);
        lv_obj_center(ok);
    } else {
        lv_obj_set_style_border_width(c, 2, 0);
        lv_obj_set_style_border_color(c, lv_color_hex(COL_TEXT2), 0);
    }
}

static void appearance_section(lv_obj_t *c)
{
    list_section(c, "Apparence");
    lv_obj_t *row = lv_obj_create(list_group(c));
    lv_obj_set_size(row, LV_PCT(100), S(400));
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(row, 0, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_top(row, S(20), 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    appearance_choice(row, &theme_dark, "Sombre");
    appearance_choice(row, &theme_light, "Clair");
}

void settings_open(void)
{
    nav_push(settings_create());
}

lv_obj_t *settings_create(void)
{
    lv_obj_t *scr = screen_new("Réglages", "Accueil");
    lv_obj_t *c = screen_content(scr);
    char b[128];
    player_poll();

    list_section(c, "Sans fil");
    bt_settings_row(c);

    list_section(c, "Musique");
    lv_obj_t *row = list_row(c, "Lecture aléatoire", NULL, NULL, NULL, NULL);
    lv_obj_t *sw = lv_switch_create(row);
    lv_obj_set_size(sw, S(100), S(56));
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(sw, lv_color_hex(COL_SEP), LV_PART_MAIN);
    lv_obj_set_style_bg_color(sw, lv_color_hex(COL_ACCENT), LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(sw, lv_color_white(), LV_PART_KNOB);
    if (player.shuffle) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw, on_shuffle, LV_EVENT_VALUE_CHANGED, NULL);
    list_row(c, "Répétition", NULL, repeat_txt[player.repeat % 3], on_repeat, NULL);
    list_row(c, "Actualiser la bibliothèque", NULL, LV_SYMBOL_REFRESH, on_rescan, NULL);

    list_section(c, "Ordinateur");
    list_row(c, LV_SYMBOL_USB "   Mode disque", "Copier la musique depuis l'ordinateur",
             LV_SYMBOL_RIGHT, open_disk, NULL);

    list_section(c, "Écran");
    int br = hal_brightness_get();
    if (br >= 0) {
        row = list_row(c, "Luminosité", NULL, NULL, NULL, NULL);
        lv_obj_t *sl = lv_slider_create(row);
        lv_obj_set_width(sl, S(260));
        slider_style(sl);                            /* comme les curseurs d'En écoute */
        lv_obj_align(sl, LV_ALIGN_RIGHT_MID, -S(16), 0);
        lv_slider_set_range(sl, 5, 100);
        lv_slider_set_value(sl, br, LV_ANIM_OFF);
        lv_obj_add_event_cb(sl, on_brightness, LV_EVENT_VALUE_CHANGED, NULL);
    } else {
        info_row(c, "Luminosité", "non réglable");
    }
    sleep_label(b, sizeof b);
    list_row(c, "Mise en veille", NULL, b, on_autosleep, NULL);

    appearance_section(c);

    list_section(c, "Informations");
    char pretty[128] = "ipodOS";
    FILE *f = fopen(IPOD_ROOT "/etc/os-release", "r");
    while (f && fgets(b, sizeof b, f))
        if (!strncmp(b, "PRETTY_NAME=", 12)) {
            snprintf(pretty, sizeof pretty, "%s", b + 12 + (b[12] == '"'));
            pretty[strcspn(pretty, "\"\n")] = 0;
        }
    if (f) fclose(f);
    info_row(c, "Version", pretty);
    info_row(c, "Modèle", hal_model());
    snprintf(b, sizeof b, "%ld cœur%s " CPU_ARCH, sysconf(_SC_NPROCESSORS_ONLN),
             sysconf(_SC_NPROCESSORS_ONLN) > 1 ? "s" : "");
    info_row(c, "Processeur", b);
    snprintf(b, sizeof b, "%ld Mo", sysconf(_SC_PHYS_PAGES) * sysconf(_SC_PAGESIZE) / (1024 * 1024));
    info_row(c, "Mémoire vive", b);
    struct statvfs vs;
    if (!statvfs(MEDIA, &vs)) {
        double tot = (double)vs.f_blocks * vs.f_frsize / 1e9, fr = (double)vs.f_bavail * vs.f_frsize / 1e9;
        snprintf(b, sizeof b, "%.1f Go libres / %.1f Go", fr, tot);
        info_row(c, "Stockage", b);
    }
    snprintf(b, sizeof b, "%d", nsongs);
    info_row(c, "Morceaux", b);
    return scr;
}

/* ---- Mode disque : l'ordinateur voit le stockage comme une clé USB -------- */
int diskmode_active;

static void disk_done(lv_event_t *e)
{
    (void)e;
    diskmode_active = 0;
    char msg[256];
    hal_diskmode(0, msg, sizeof msg);
    zm_cmd("scan");
    library_load();
    nav_home();
}

void diskmode_open(void)
{
    char err[512] = "";
    if (hal_diskmode(1, err, sizeof err) != 0) {
        /* Sous QEMU il n'y a pas de port USB device : expliquer quoi faire */
        lv_obj_t *scr = screen_new("Mode disque", "Réglages");
        lv_obj_t *c = screen_content(scr);
        list_section(c, "Indisponible");
        list_note(c, strstr(err, "USB") ?
                  "Cet appareil n'a pas de port USB utilisable pour l'instant.\n\n"
                  "Sous QEMU, éteignez ipodOS puis lancez sur l'ordinateur :\n"
                  "./scripts/ipod-disk.sh open" : err);
        nav_push(scr);
        return;
    }
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(scr, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_text_color(scr, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(scr, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *t = app_tile(scr, COL_SURFACE, COL_SURFACE, S(200));
    lv_obj_set_style_shadow_opa(t, theme->dark ? LV_OPA_TRANSP : LV_OPA_10, 0);
    glyph(t, LV_SYMBOL_USB, COL_ACCENT);
    lv_obj_t *l = lv_label_create(scr);
    lv_label_set_text(l, "Mode disque");
    lv_obj_set_style_text_font(l, font[F_LARGE], 0);
    lv_obj_set_style_margin_top(l, S(40), 0);
    lv_obj_t *note = list_note(scr, "Copiez votre musique dans le dossier Musique depuis "
                                    "l'ordinateur.\n\nÉjectez le disque sur l'ordinateur "
                                    "avant de toucher Terminer.");
    lv_obj_set_style_text_align(note, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *b = lv_button_create(scr);
    lv_obj_set_size(b, S(400), S(100));
    lv_obj_set_style_radius(b, S(50), 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(COL_ACCENT), 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_margin_top(b, S(60), 0);
    lv_obj_t *bl = lv_label_create(b);
    lv_obj_set_style_text_color(bl, lv_color_white(), 0);
    lv_label_set_text(bl, "Terminer");
    lv_obj_set_style_text_font(bl, font[F_BODY_B], 0);
    lv_obj_center(bl);
    lv_obj_add_event_cb(b, disk_done, LV_EVENT_CLICKED, NULL);
    nav_push(scr);
    diskmode_active = 1;          /* on ne quitte ce mode que par « Terminer » */
}

/* ---- Éteindre (bouton marche/veille maintenu 2 s) --------------------------
 * Couche par-dessus tout l'écran, comme sur l'iPod : « Éteindre » ou
 * « Annuler ». Un appui court sur marche/veille ou sur le bouton principal
 * annule aussi. */
static lv_obj_t *power_layer;

int power_menu_active(void) { return power_layer != NULL; }

void power_menu_close(void)
{
    if (!power_layer) return;
    lv_obj_delete(power_layer);
    power_layer = NULL;
}

static void on_power_cancel(lv_event_t *e) { (void)e; power_menu_close(); }

static void power_off_now(lv_timer_t *t)
{
    (void)t;
    zm_cmd("stop");
    if (hal_poweroff() != 0)
        toast("Impossible d'éteindre");
}

static void on_power_off(lv_event_t *e)
{
    (void)e;
    lv_obj_clean(power_layer);
    lv_obj_t *l = lv_label_create(power_layer);
    lv_label_set_text(l, "Arrêt d'ipodOS…");
    lv_obj_set_style_text_font(l, font[F_TITLE], 0);
    lv_obj_center(l);
    lv_timer_t *t = lv_timer_create(power_off_now, 300, NULL);   /* laisser l'écran se dessiner */
    lv_timer_set_repeat_count(t, 1);
}

static lv_obj_t *power_button(lv_obj_t *parent, const char *text, uint32_t bg, uint32_t fg,
                              lv_event_cb_t cb)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, S(440), S(110));
    lv_obj_set_style_radius(b, S(55), 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font[F_BODY_B], 0);
    lv_obj_set_style_text_color(l, lv_color_hex(fg), 0);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    return b;
}

void power_menu_open(void)
{
    if (power_layer) return;
    power_layer = lv_obj_create(lv_layer_top());
    lv_obj_t *p = power_layer;
    lv_obj_set_size(p, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_radius(p, 0, 0);
    lv_obj_set_style_border_width(p, 0, 0);
    lv_obj_set_style_bg_color(p, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(p, theme->veil_opa, 0);
    lv_obj_set_style_text_color(p, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(p, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(p, S(36), 0);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(p, LV_OBJ_FLAG_CLICKABLE);              /* bloque l'écran dessous */

    lv_obj_t *l = lv_label_create(p);
    lv_label_set_text(l, LV_SYMBOL_POWER);
    lv_obj_set_style_text_font(l, font[F_ICON_L], 0);
    lv_obj_set_style_text_color(l, lv_color_hex(COL_TEXT2), 0);
    l = lv_label_create(p);
    lv_label_set_text(l, "Éteindre l'iPod ?");
    lv_obj_set_style_text_font(l, font[F_TITLE], 0);
    l = list_note(p, "La musique s'arrête et l'écran s'éteint.");
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    power_button(p, LV_SYMBOL_POWER "  Éteindre", COL_RED, 0xFFFFFF, on_power_off);
    power_button(p, "Annuler", COL_PRESSED, COL_TEXT, on_power_cancel);
}
