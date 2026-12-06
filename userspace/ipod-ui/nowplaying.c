/*
 * ipod-ui : écran « En écoute » (pochette, titre, progression, commandes,
 * volume, aléatoire et répétition).
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>

#include "ui.h"

static struct {
    lv_obj_t *scr, *title, *artist, *album, *pos, *time_l, *time_r;
    lv_obj_t *play, *vol, *shuffle, *repeat;
    lv_timer_t *timer;
} np;

static void fmt_time(char *b, size_t n, double s)
{
    int t = (int)s;
    snprintf(b, n, "%d:%02d", t / 60, t % 60);
}

static void np_update(void)
{
    char a[16], r[16];
    if (player.index >= 0 && player.state) {
        lv_label_set_text(np.title, player.title);
        lv_label_set_text(np.artist, player.artist);
        lv_label_set_text(np.album, player.album);
    } else {
        lv_label_set_text(np.title, "Aucune lecture");
        lv_label_set_text(np.artist, nsongs ? "Choisissez un morceau dans Musique" : "Bibliothèque vide");
        lv_label_set_text(np.album, "");
    }
    int dur = (int)player.duration;
    if (!lv_slider_is_dragged(np.pos)) {
        lv_slider_set_range(np.pos, 0, dur > 0 ? dur : 1);
        lv_slider_set_value(np.pos, (int)player.elapsed, LV_ANIM_OFF);
    }
    fmt_time(a, sizeof a, player.elapsed);
    if (dur > 0) {
        fmt_time(r + 1, sizeof r - 1, player.duration > player.elapsed ? player.duration - player.elapsed : 0);
        r[0] = '-';
    } else {
        snprintf(r, sizeof r, "--:--");      /* durée connue au début de la lecture */
    }
    lv_label_set_text(np.time_l, a);
    lv_label_set_text(np.time_r, r);
    lv_label_set_text(lv_obj_get_child(np.play, 0), player.state == 1 ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
    if (!lv_slider_is_dragged(np.vol)) lv_slider_set_value(np.vol, player.volume, LV_ANIM_OFF);
    lv_obj_set_style_text_color(lv_obj_get_child(np.shuffle, 0),
                                lv_color_hex(player.shuffle ? COL_ACCENT2 : COL_TEXT2), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(np.repeat, 0),
                                lv_color_hex(player.repeat ? COL_ACCENT2 : COL_TEXT2), 0);
    lv_label_set_text(lv_obj_get_child(np.repeat, 0), player.repeat == 2 ? LV_SYMBOL_LOOP " 1" : LV_SYMBOL_LOOP);
}

static void np_tick(lv_timer_t *t)
{
    (void)t;
    if (hal_sleeping()) return;
    player_poll();
    np_update();
}

static void on_delete(lv_event_t *e)
{
    (void)e;
    if (np.timer) lv_timer_delete(np.timer);
    memset(&np, 0, sizeof np);
}

static void on_play(lv_event_t *e)
{
    (void)e;
    if (player.index < 0 && nsongs) { zm_cmd("queue all"); zm_cmd("play 0"); }
    else zm_cmd("toggle");
    player_poll();
    np_update();
    statusbar_update();
}

static void on_prev(lv_event_t *e) { (void)e; zm_cmd("prev"); player_poll(); np_update(); }
static void on_next(lv_event_t *e) { (void)e; zm_cmd("next"); player_poll(); np_update(); }

static void on_seek(lv_event_t *e)
{
    zm_cmd("seek %d", (int)lv_slider_get_value(lv_event_get_target_obj(e)));
    player_poll();
    np_update();
}

static void on_volume(lv_event_t *e)
{
    zm_cmd("volume %d", (int)lv_slider_get_value(lv_event_get_target_obj(e)));
}

static void on_shuffle(lv_event_t *e)
{
    (void)e;
    zm_cmd(player.shuffle ? "shuffle off" : "shuffle on");
    player_poll();
    np_update();
}

static void on_repeat(lv_event_t *e)
{
    (void)e;
    int r = (player.repeat + 1) % 3;
    zm_cmd("repeat %s", r == 1 ? "all" : r == 2 ? "one" : "off");
    player_poll();
    np_update();
}

static lv_obj_t *slider(lv_obj_t *parent, int w)
{
    lv_obj_t *s = lv_slider_create(parent);
    lv_obj_set_width(s, w);
    lv_obj_set_height(s, S(8));
    lv_obj_set_style_bg_color(s, lv_color_hex(COL_SEP), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s, lv_color_hex(COL_ACCENT), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, lv_color_hex(COL_TEXT), LV_PART_KNOB);
    lv_obj_set_style_pad_all(s, S(10), LV_PART_KNOB);
    /* zone tactile plus haute que la barre (doigt ~ 7 mm) */
    lv_obj_set_ext_click_area(s, S(36));
    return s;
}

static lv_obj_t *row(lv_obj_t *parent, int h)
{
    lv_obj_t *r = lv_obj_create(parent);
    lv_obj_set_size(r, S(576), h);
    lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(r, 0, 0);
    lv_obj_set_style_pad_all(r, 0, 0);
    lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
    return r;
}

static lv_obj_t *text(lv_obj_t *parent, const lv_font_t *f, uint32_t col, int scroll)
{
    lv_obj_t *l = lv_label_create(parent);
    one_line(l, f, S(576));
    lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    if (scroll) lv_label_set_long_mode(l, LV_LABEL_LONG_SCROLL_CIRCULAR);
    return l;
}

void nowplaying_open(void)
{
    if (np.scr) return;                       /* déjà ouvert */
    player_poll();
    lv_obj_t *scr = screen_new("En écoute", "Retour");
    lv_obj_t *c = screen_content(scr);
    np.scr = scr;
    lv_obj_add_event_cb(scr, on_delete, LV_EVENT_DELETE, NULL);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_top(c, S(36), 0);
    lv_obj_set_style_pad_bottom(c, S(16), 0);

    /* pochette (en attendant la lecture des images intégrées aux fichiers) */
    lv_obj_t *art = lv_obj_create(c);
    lv_obj_set_size(art, S(380), S(380));
    lv_obj_set_style_radius(art, S(40), 0);
    lv_obj_set_style_bg_color(art, lv_color_hex(COL_ICE_LIGHT), 0);
    lv_obj_set_style_bg_grad_color(art, lv_color_hex(COL_BLUE), 0);
    lv_obj_set_style_bg_grad_dir(art, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_border_width(art, 0, 0);
    lv_obj_set_style_shadow_width(art, S(60), 0);
    lv_obj_set_style_shadow_opa(art, LV_OPA_40, 0);
    lv_obj_set_style_shadow_color(art, lv_color_hex(COL_ACCENT), 0);
    lv_obj_remove_flag(art, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *note = lv_label_create(art);
    lv_label_set_text(note, LV_SYMBOL_AUDIO);
    lv_obj_set_style_text_font(note, font[F_ICON_L], 0);
    lv_obj_set_style_transform_scale(note, 640, 0);       /* x2,5 */
    lv_obj_set_style_transform_pivot_x(note, LV_PCT(50), 0);
    lv_obj_set_style_transform_pivot_y(note, LV_PCT(50), 0);
    lv_obj_set_style_text_color(note, lv_color_hex(COL_NAVY), 0);
    lv_obj_center(note);

    np.title = text(c, font[F_TITLE], COL_TEXT, 1);
    lv_obj_set_style_margin_top(np.title, S(30), 0);
    np.artist = text(c, font[F_BODY], COL_ACCENT2, 0);
    lv_obj_set_style_margin_top(np.artist, S(6), 0);
    np.album = text(c, font[F_SUB], COL_TEXT2, 0);
    lv_obj_set_style_margin_top(np.album, S(4), 0);

    /* progression */
    lv_obj_t *r = row(c, S(80));
    lv_obj_set_style_margin_top(r, S(18), 0);
    np.pos = slider(r, S(560));
    lv_obj_align(np.pos, LV_ALIGN_TOP_MID, 0, S(14));
    lv_obj_add_event_cb(np.pos, on_seek, LV_EVENT_RELEASED, NULL);
    np.time_l = lv_label_create(r);
    lv_obj_set_style_text_font(np.time_l, font[F_SUB], 0);
    lv_obj_set_style_text_color(np.time_l, lv_color_hex(COL_TEXT2), 0);
    lv_obj_align(np.time_l, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    np.time_r = lv_label_create(r);
    lv_obj_set_style_text_font(np.time_r, font[F_SUB], 0);
    lv_obj_set_style_text_color(np.time_r, lv_color_hex(COL_TEXT2), 0);
    lv_obj_align(np.time_r, LV_ALIGN_BOTTOM_RIGHT, 0, 0);

    /* commandes */
    r = row(c, S(150));
    lv_obj_set_style_margin_top(r, S(8), 0);
    lv_obj_t *b = round_button(r, LV_SYMBOL_PREV, font[F_ICON_L], S(120), on_prev, NULL);
    lv_obj_align(b, LV_ALIGN_CENTER, -S(180), 0);
    np.play = round_button(r, LV_SYMBOL_PLAY, font[F_ICON_L], S(150), on_play, NULL);
    lv_obj_set_style_bg_color(np.play, lv_color_hex(COL_ACCENT2), 0);
    lv_obj_set_style_bg_opa(np.play, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(np.play, lv_color_hex(COL_LEMON_DK), LV_STATE_PRESSED);
    lv_obj_set_style_text_color(lv_obj_get_child(np.play, 0), lv_color_hex(COL_NAVY), 0);
    lv_obj_center(np.play);
    b = round_button(r, LV_SYMBOL_NEXT, font[F_ICON_L], S(120), on_next, NULL);
    lv_obj_align(b, LV_ALIGN_CENTER, S(180), 0);

    /* volume (aussi aux boutons latéraux) */
    r = row(c, S(80));
    lv_obj_set_style_margin_top(r, S(8), 0);
    lv_obj_t *l = lv_label_create(r);
    lv_label_set_text(l, LV_SYMBOL_VOLUME_MID);
    lv_obj_set_style_text_color(l, lv_color_hex(COL_TEXT2), 0);
    lv_obj_set_style_text_font(l, font[F_ICON], 0);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
    np.vol = slider(r, S(430));
    lv_slider_set_range(np.vol, 0, 100);
    lv_obj_center(np.vol);
    lv_obj_add_event_cb(np.vol, on_volume, LV_EVENT_VALUE_CHANGED, NULL);
    l = lv_label_create(r);
    lv_label_set_text(l, LV_SYMBOL_VOLUME_MAX);
    lv_obj_set_style_text_color(l, lv_color_hex(COL_TEXT2), 0);
    lv_obj_set_style_text_font(l, font[F_ICON], 0);
    lv_obj_align(l, LV_ALIGN_RIGHT_MID, 0, 0);

    /* aléatoire / répétition */
    r = row(c, S(96));
    np.shuffle = round_button(r, LV_SYMBOL_SHUFFLE, font[F_ICON], S(96), on_shuffle, NULL);
    lv_obj_align(np.shuffle, LV_ALIGN_LEFT_MID, S(60), 0);
    np.repeat = round_button(r, LV_SYMBOL_LOOP, font[F_ICON], S(96), on_repeat, NULL);
    lv_obj_align(np.repeat, LV_ALIGN_RIGHT_MID, -S(60), 0);

    np_update();
    np.timer = lv_timer_create(np_tick, 500, NULL);
    nav_push(scr);
}
