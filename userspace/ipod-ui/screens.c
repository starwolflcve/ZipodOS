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

/* ---- Accueil -------------------------------------------------------------- */
static lv_obj_t *home_scr, *h_time, *h_date, *h_title, *h_sub, *h_play;

static void open_music(lv_event_t *e) { (void)e; music_open(); }
static void open_now(lv_event_t *e) { (void)e; nowplaying_open(); }
static void open_games(lv_event_t *e) { (void)e; games_open(); }
static void open_settings(lv_event_t *e) { (void)e; settings_open(); }

static void on_home_play(lv_event_t *e)
{
    (void)e;
    if (player.state == 0 && player.index < 0) {
        if (!nsongs) { toast("Aucun morceau : copiez de la musique depuis l'ordinateur"); return; }
        zm_cmd("queue all");
        zm_cmd("play 0");
    } else {
        zm_cmd("toggle");
    }
    player_poll();
    home_refresh();
    statusbar_update();
}

static void app(lv_obj_t *grid, const char *name, uint32_t c1, uint32_t c2,
                const char *symbol, uint32_t icon, lv_event_cb_t cb)
{
    lv_obj_t *cell = lv_obj_create(grid);
    lv_obj_set_size(cell, S(136), S(180));
    lv_obj_set_style_bg_opa(cell, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(cell, 0, 0);
    lv_obj_set_style_pad_all(cell, 0, 0);
    lv_obj_remove_flag(cell, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(cell, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_set_style_opa(cell, LV_OPA_70, LV_STATE_PRESSED);

    lv_obj_t *t = app_tile(cell, c1, c2, S(120));
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_remove_flag(t, LV_OBJ_FLAG_CLICKABLE);
    if (symbol) glyph(t, symbol, icon);
    else gamepad(t, S(120), c2);

    lv_obj_t *l = lv_label_create(cell);
    lv_label_set_text(l, name);
    lv_obj_set_style_text_font(l, font[F_SMALL], 0);
    lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, -S(8));
}

static void home_tick(lv_timer_t *t)
{
    (void)t;
    if (hal_sleeping()) return;
    player_poll();
    statusbar_update();
    home_refresh();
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

    /* horloge */
    h_time = lv_label_create(s);
    lv_obj_set_style_text_font(h_time, font[F_CLOCK], 0);
    lv_obj_align(h_time, LV_ALIGN_TOP_MID, 0, S(100));
    h_date = lv_label_create(s);
    lv_obj_set_style_text_color(h_date, lv_color_hex(COL_TEXT2), 0);
    lv_obj_align(h_date, LV_ALIGN_TOP_MID, 0, S(290));

    /* applications */
    lv_obj_t *grid = lv_obj_create(s);
    lv_obj_set_size(grid, LV_PCT(100), S(200));
    lv_obj_align(grid, LV_ALIGN_TOP_MID, 0, S(440));
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grid, 0, 0);
    lv_obj_set_style_pad_all(grid, 0, 0);
    lv_obj_set_style_pad_hor(grid, S(16), 0);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_remove_flag(grid, LV_OBJ_FLAG_SCROLLABLE);
    app(grid, "Musique", 0xFFF27A, 0xFFD21F, LV_SYMBOL_AUDIO, COL_NAVY, open_music);
    app(grid, "En écoute", COL_ICE_LIGHT, 0x6EC3EC, LV_SYMBOL_PLAY, COL_NAVY, open_now);
    app(grid, "Jeux", 0x4FA8E0, 0x1E5AA8, NULL, 0, open_games);
    app(grid, "Réglages", 0x5B7398, 0x2C4268, LV_SYMBOL_SETTINGS, 0xFFFFFF, open_settings);

    /* carte « lecture en cours » */
    lv_obj_t *card = lv_obj_create(s);
    lv_obj_set_size(card, S(576), S(200));
    lv_obj_align(card, LV_ALIGN_BOTTOM_MID, 0, -S(90));
    lv_obj_set_style_radius(card, S(36), 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_30, 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_50, LV_STATE_PRESSED);
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_pad_all(card, S(24), 0);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(card, open_now, LV_EVENT_CLICKED, NULL);

    lv_obj_t *art = app_tile(card, COL_ICE_LIGHT, COL_BLUE, S(152));
    lv_obj_set_style_shadow_width(art, 0, 0);
    lv_obj_align(art, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_remove_flag(art, LV_OBJ_FLAG_CLICKABLE);
    glyph(art, LV_SYMBOL_AUDIO, COL_NAVY);

    h_title = lv_label_create(card);
    one_line(h_title, font[F_BODY_B], S(236));
    lv_obj_align(h_title, LV_ALIGN_LEFT_MID, S(176), -S(22));
    h_sub = lv_label_create(card);
    one_line(h_sub, font[F_SUB], S(236));
    lv_obj_set_style_text_color(h_sub, lv_color_hex(COL_TEXT2), 0);
    lv_obj_align(h_sub, LV_ALIGN_LEFT_MID, S(176), S(26));

    h_play = round_button(card, LV_SYMBOL_PLAY, font[F_ICON], S(96), on_home_play, NULL);
    lv_obj_set_style_bg_color(h_play, lv_color_hex(COL_ACCENT2), 0);
    lv_obj_set_style_bg_color(h_play, lv_color_hex(COL_LEMON_DK), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(h_play, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(lv_obj_get_child(h_play, 0), lv_color_hex(COL_NAVY), 0);
    lv_obj_align(h_play, LV_ALIGN_RIGHT_MID, 0, 0);

    lv_timer_create(home_tick, 1000, NULL);
    home_refresh();
    return s;
}

void home_refresh(void)
{
    if (!home_scr) return;
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    lv_label_set_text_fmt(h_time, "%02d:%02d", tm.tm_hour, tm.tm_min);
    lv_label_set_text_fmt(h_date, "%s %d %s", jours[tm.tm_wday], tm.tm_mday, mois[tm.tm_mon]);
    if (player.index >= 0 && player.state) {
        lv_label_set_text(h_title, player.title);
        lv_label_set_text_fmt(h_sub, "%s", player.artist);
    } else {
        lv_label_set_text(h_title, "Aucune lecture");
        lv_label_set_text_fmt(h_sub, nsongs ? "%d morceaux" : "Bibliothèque vide", nsongs);
    }
    lv_label_set_text(lv_obj_get_child(h_play, 0), player.state == 1 ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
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
    if (!n) {
        lv_obj_t *t = app_tile(c, 0x22C55E, 0x0D9488, S(200));
        lv_obj_set_style_margin_top(t, S(120), 0);
        lv_obj_set_style_align(t, LV_ALIGN_TOP_MID, 0);
        gamepad(t, S(200), 0x0D9488);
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

void settings_open(void)
{
    lv_obj_t *scr = screen_new("Réglages", "Accueil");
    lv_obj_t *c = screen_content(scr);
    char b[128];
    player_poll();

    list_section(c, "Musique");
    lv_obj_t *row = list_row(c, "Lecture aléatoire", NULL, NULL, NULL, NULL);
    lv_obj_t *sw = lv_switch_create(row);
    lv_obj_set_size(sw, S(100), S(56));
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(sw, lv_color_hex(COL_SEP), LV_PART_MAIN);
    lv_obj_set_style_bg_color(sw, lv_color_hex(COL_ACCENT2), LV_PART_INDICATOR | LV_STATE_CHECKED);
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
        lv_obj_set_width(sl, S(300));
        lv_obj_align(sl, LV_ALIGN_RIGHT_MID, -S(16), 0);
        lv_slider_set_range(sl, 5, 100);
        lv_slider_set_value(sl, br, LV_ANIM_OFF);
        lv_obj_add_event_cb(sl, on_brightness, LV_EVENT_VALUE_CHANGED, NULL);
    } else {
        info_row(c, "Luminosité", "non réglable");
    }
    sleep_label(b, sizeof b);
    list_row(c, "Mise en veille", NULL, b, on_autosleep, NULL);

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
    nav_push(scr);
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
    lv_obj_t *t = app_tile(scr, COL_ICE_LIGHT, 0x6EC3EC, S(200));
    glyph(t, LV_SYMBOL_USB, COL_NAVY);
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
    lv_obj_set_style_bg_color(b, lv_color_hex(COL_ACCENT2), 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(COL_LEMON_DK), LV_STATE_PRESSED);
    lv_obj_set_style_margin_top(b, S(60), 0);
    lv_obj_t *bl = lv_label_create(b);
    lv_obj_set_style_text_color(bl, lv_color_hex(COL_NAVY), 0);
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
    lv_obj_set_style_bg_opa(p, LV_OPA_90, 0);
    lv_obj_set_style_text_color(p, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(p, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(p, S(36), 0);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(p, LV_OBJ_FLAG_CLICKABLE);              /* bloque l'écran dessous */

    lv_obj_t *l = lv_label_create(p);
    lv_label_set_text(l, LV_SYMBOL_POWER);
    lv_obj_set_style_text_font(l, font[F_ICON_L], 0);
    lv_obj_set_style_text_color(l, lv_color_hex(COL_ACCENT2), 0);
    l = lv_label_create(p);
    lv_label_set_text(l, "Éteindre l'iPod ?");
    lv_obj_set_style_text_font(l, font[F_TITLE], 0);
    l = list_note(p, "La musique s'arrête et l'écran s'éteint.");
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    power_button(p, LV_SYMBOL_POWER "  Éteindre", COL_ACCENT2, COL_NAVY, on_power_off);
    power_button(p, "Annuler", COL_PRESSED, COL_TEXT, on_power_cancel);
}
