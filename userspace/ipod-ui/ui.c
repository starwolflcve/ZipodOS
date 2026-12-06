/*
 * ipod-ui : thème, polices, navigation et éléments communs.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ui.h"

const lv_font_t *font[F_COUNT];

/* Texte sur une seule ligne, terminé par « … » s'il est trop long */
void one_line(lv_obj_t *l, const lv_font_t *f, int32_t w)
{
    lv_obj_set_style_text_font(l, f, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_size(l, w, lv_font_get_line_height(f));
}

/* ---- Polices : Inter (TrueType) + icônes de Montserrat en secours ------- */
static void *load_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    *len = ftell(f);
    rewind(f);
    void *b = malloc(*len);
    if (b && fread(b, 1, *len, f) != *len) { free(b); b = NULL; }
    fclose(f);
    return b;
}

static const lv_font_t *ttf(void *data, size_t len, int px, const lv_font_t *icons)
{
    if (!data) return icons;
    lv_font_t *f = lv_tiny_ttf_create_data(data, len, S(px));
    if (!f) return icons;
    f->fallback = icons;          /* symboles LV_SYMBOL_* (lecture, réglages…) */
    return f;
}

/* Police d'icônes Montserrat la plus proche de S(px) : elle n'existe qu'en
 * quelques tailles fixes, il faut donc la choisir selon l'échelle de l'écran. */
static const lv_font_t *icon_font(int px)
{
    static const lv_font_t *const all[] = { &lv_font_montserrat_14, &lv_font_montserrat_16,
        &lv_font_montserrat_20, &lv_font_montserrat_24, &lv_font_montserrat_32,
        &lv_font_montserrat_48 };
    static const int size[] = { 14, 16, 20, 24, 32, 48 };
    int want = S(px), best = 0;
    for (int i = 0; i < 6; i++)
        if (abs(size[i] - want) < abs(size[best] - want)) best = i;
    return all[best];
}

void fonts_init(void)
{
    size_t lr = 0, lb = 0;
    void *reg = load_file(IPOD_ROOT "/usr/share/fonts/Inter-Regular.ttf", &lr);
    void *bold = load_file(IPOD_ROOT "/usr/share/fonts/Inter-SemiBold.ttf", &lb);
    const lv_font_t *i24 = icon_font(24), *i32 = icon_font(32), *i48 = icon_font(48);
    font[F_SMALL]  = ttf(bold, lb, 24, i24);   /* barre d'état, étiquettes d'icônes */
    font[F_SUB]    = ttf(reg, lr, 26, i24);    /* sous-titres de liste */
    font[F_BODY]   = ttf(reg, lr, 34, i32);    /* texte courant (17 pt) */
    font[F_BODY_B] = ttf(bold, lb, 34, i32);   /* titres de barre */
    font[F_TITLE]  = ttf(bold, lb, 44, i48);
    font[F_LARGE]  = ttf(bold, lb, 60, i48);   /* grands titres */
    font[F_CLOCK]  = ttf(reg, lr, 150, i48);   /* horloge de l'accueil */
    font[F_ICON]   = i32;
    font[F_ICON_L] = i48;
}

/* ---- Navigation ----------------------------------------------------------- */
#define NAV_MAX 16
static lv_obj_t *stack[NAV_MAX];
static int depth;                 /* stack[0] = accueil */

static void on_back(lv_event_t *e) { (void)e; nav_pop(); }

static void on_gesture(lv_event_t *e)
{
    (void)e;
    /* glisser vers la droite = retour, comme le geste du bord de l'écran */
    if (lv_indev_get_gesture_dir(lv_indev_active()) == LV_DIR_RIGHT && depth > 1)
        nav_pop();
}

static void on_screen_delete(lv_event_t *e)
{
    struct scr_info *in = lv_event_get_user_data(e);
    free(in->ids);
    free(in);
}

lv_obj_t *screen_new(const char *title, const char *back)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    struct scr_info *in = calloc(1, sizeof *in);
    lv_obj_set_user_data(scr, in);
    lv_obj_add_event_cb(scr, on_screen_delete, LV_EVENT_DELETE, in);
    lv_obj_set_style_bg_color(scr, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_text_color(scr, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_text_font(scr, font[F_BODY], 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(scr, on_gesture, LV_EVENT_GESTURE, NULL);

    /* barre de titre */
    lv_obj_t *bar = lv_obj_create(scr);
    lv_obj_set_size(bar, LV_PCT(100), NAVBAR_H);
    lv_obj_set_pos(bar, 0, STATUS_H);
    lv_obj_set_style_bg_color(bar, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_border_width(bar, 1, 0);
    lv_obj_set_style_border_side(bar, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(bar, lv_color_hex(COL_SEP), 0);
    lv_obj_set_style_radius(bar, 0, 0);
    lv_obj_set_style_pad_all(bar, 0, 0);
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *t = lv_label_create(bar);
    lv_label_set_text(t, title);
    one_line(t, font[F_BODY_B], S(340));
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(t);

    if (back) {
        lv_obj_t *b = lv_button_create(bar);
        lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
        lv_obj_set_style_shadow_width(b, 0, 0);
        lv_obj_set_style_pad_all(b, 0, 0);
        lv_obj_set_size(b, S(150), NAVBAR_H);
        lv_obj_align(b, LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text_fmt(l, LV_SYMBOL_LEFT " %s", back);
        lv_obj_set_style_text_color(l, lv_color_hex(COL_ACCENT), 0);
        one_line(l, font[F_SUB], S(134));
        lv_obj_align(l, LV_ALIGN_LEFT_MID, S(16), 0);
        lv_obj_add_event_cb(b, on_back, LV_EVENT_CLICKED, NULL);
    }

    /* contenu défilant sous la barre */
    lv_obj_t *c = lv_obj_create(scr);
    lv_obj_set_pos(c, 0, STATUS_H + NAVBAR_H);
    lv_obj_set_size(c, LV_PCT(100), lv_display_get_vertical_resolution(NULL) - STATUS_H - NAVBAR_H);
    lv_obj_set_style_bg_opa(c, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(c, 0, 0);
    lv_obj_set_style_radius(c, 0, 0);
    lv_obj_set_style_pad_all(c, 0, 0);
    lv_obj_set_style_pad_bottom(c, S(40), 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(c, 0, 0);
    lv_obj_set_scroll_dir(c, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(c, LV_SCROLLBAR_MODE_ACTIVE);
    in->bar = bar;
    in->content = c;
    return scr;
}

struct scr_info *screen_info(lv_obj_t *scr) { return lv_obj_get_user_data(scr); }
lv_obj_t *screen_content(lv_obj_t *scr) { return screen_info(scr)->content; }

void navbar_set_action(lv_obj_t *scr, const char *symbol, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_button_create(screen_info(scr)->bar);
    lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_size(b, NAVBAR_H, NAVBAR_H);
    lv_obj_align(b, LV_ALIGN_RIGHT_MID, -S(8), 0);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, symbol);
    lv_obj_set_style_text_color(l, lv_color_hex(COL_ACCENT), 0);
    lv_obj_set_style_text_font(l, font[F_ICON], 0);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
}

void nav_push(lv_obj_t *scr)
{
    if (depth >= NAV_MAX) return;
    if (depth == 0) stack[depth++] = lv_screen_active();
    stack[depth++] = scr;
    lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_MOVE_LEFT, 220, 0, false);
}

void nav_pop(void)
{
    if (depth <= 1 || diskmode_active) return;
    depth--;
    /* l'écran quitté est supprimé à la fin de l'animation */
    lv_screen_load_anim(stack[depth - 1], LV_SCR_LOAD_ANIM_MOVE_RIGHT, 220, 0, true);
    if (depth == 1) { depth = 0; home_refresh(); }
}

void nav_home(void)
{
    if (depth <= 1 || diskmode_active) return;
    lv_obj_t *home = stack[0];
    lv_obj_t *cur = lv_screen_active();
    /* supprimer les écrans intermédiaires, puis revenir à l'accueil */
    for (int i = 1; i < depth; i++)
        if (stack[i] != cur) lv_obj_delete(stack[i]);
    depth = 0;
    lv_screen_load_anim(home, LV_SCR_LOAD_ANIM_FADE_IN, 200, 0, true);
    home_refresh();
}

/* ---- Listes ----------------------------------------------------------------- */
lv_obj_t *list_section(lv_obj_t *parent, const char *title)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, title);
    lv_obj_set_style_text_font(l, font[F_SUB], 0);
    lv_obj_set_style_text_color(l, lv_color_hex(COL_TEXT2), 0);
    lv_obj_set_style_pad_left(l, MARGIN, 0);
    lv_obj_set_style_pad_top(l, S(36), 0);
    lv_obj_set_style_pad_bottom(l, S(12), 0);
    return l;
}

lv_obj_t *list_note(lv_obj_t *parent, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_width(l, LV_PCT(100));
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(l, font[F_SUB], 0);
    lv_obj_set_style_text_color(l, lv_color_hex(COL_TEXT2), 0);
    lv_obj_set_style_pad_hor(l, MARGIN, 0);
    lv_obj_set_style_pad_ver(l, S(16), 0);
    return l;
}

lv_obj_t *list_row(lv_obj_t *parent, const char *text, const char *sub,
                   const char *right, lv_event_cb_t cb, void *data)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_size(row, LV_PCT(100), sub ? S(124) : ROW_H);
    lv_obj_set_style_bg_color(row, lv_color_hex(COL_SURFACE), 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(COL_PRESSED), LV_STATE_PRESSED);
    lv_obj_set_style_radius(row, 0, 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(row, lv_color_hex(COL_SEP), 0);
    lv_obj_set_style_pad_hor(row, MARGIN, 0);
    lv_obj_set_style_pad_ver(row, 0, 0);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    if (cb) lv_obj_add_event_cb(row, cb, LV_EVENT_CLICKED, data);
    else lv_obj_remove_flag(row, LV_OBJ_FLAG_CLICKABLE);

    int text_w = 640 - 2 * 32 - (right ? 190 : 0);
    lv_obj_t *t = lv_label_create(row);
    lv_label_set_text(t, text);
    one_line(t, font[F_BODY], S(text_w));
    if (sub) {
        lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, S(16));
        lv_obj_t *s = lv_label_create(row);
        lv_label_set_text(s, sub);
        one_line(s, font[F_SUB], S(text_w));
        lv_obj_set_style_text_color(s, lv_color_hex(COL_TEXT2), 0);
        lv_obj_align(s, LV_ALIGN_BOTTOM_LEFT, 0, -S(16));
    } else {
        lv_obj_align(t, LV_ALIGN_LEFT_MID, 0, 0);
    }
    if (right) {
        lv_obj_t *r = lv_label_create(row);
        lv_label_set_text(r, right);
        lv_obj_set_style_text_color(r, lv_color_hex(COL_TEXT2), 0);
        lv_obj_set_style_text_font(r, font[F_SUB], 0);
        lv_obj_align(r, LV_ALIGN_RIGHT_MID, 0, 0);
    }
    return row;
}

lv_obj_t *round_button(lv_obj_t *parent, const char *symbol, const lv_font_t *f,
                       int size, lv_event_cb_t cb, void *data)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, size, size);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(COL_PRESSED), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, symbol);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(COL_TEXT), 0);
    lv_obj_center(l);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, data);
    return b;
}

/* ---- Barre d'état (heure, lecture, batterie), au-dessus de tous les écrans */
static lv_obj_t *sb_time, *sb_left, *sb_right;

void statusbar_init(void)
{
    lv_obj_t *top = lv_layer_top();
    lv_obj_t *bar = lv_obj_create(top);
    lv_obj_set_size(bar, LV_PCT(100), STATUS_H);
    lv_obj_set_style_bg_color(bar, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_40, 0);
    lv_obj_set_style_border_width(bar, 0, 0);
    lv_obj_set_style_radius(bar, 0, 0);
    lv_obj_set_style_pad_hor(bar, S(16), 0);
    lv_obj_set_style_pad_ver(bar, 0, 0);
    lv_obj_set_style_text_font(bar, font[F_SMALL], 0);
    lv_obj_set_style_text_color(bar, lv_color_hex(COL_TEXT), 0);
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    sb_left = lv_label_create(bar);
    lv_obj_align(sb_left, LV_ALIGN_LEFT_MID, 0, 0);
    sb_time = lv_label_create(bar);
    lv_obj_align(sb_time, LV_ALIGN_CENTER, 0, 0);
    sb_right = lv_label_create(bar);
    lv_obj_align(sb_right, LV_ALIGN_RIGHT_MID, 0, 0);
    statusbar_update();
}

void statusbar_update(void)
{
    if (!sb_time) return;
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    lv_label_set_text_fmt(sb_time, "%02d:%02d", tm.tm_hour, tm.tm_min);
    lv_label_set_text(sb_left, player.state == 1 ? LV_SYMBOL_PLAY "  ipodOS" :
                               player.state == 2 ? LV_SYMBOL_PAUSE "  ipodOS" : "ipodOS");
    int charging = 0, bat = hal_battery(&charging);
    if (bat < 0) {
        lv_label_set_text(sb_right, "");
    } else {
        const char *icon = charging ? LV_SYMBOL_CHARGE :
                           bat > 80 ? LV_SYMBOL_BATTERY_FULL : bat > 55 ? LV_SYMBOL_BATTERY_3 :
                           bat > 30 ? LV_SYMBOL_BATTERY_2 : bat > 10 ? LV_SYMBOL_BATTERY_1 :
                                      LV_SYMBOL_BATTERY_EMPTY;
        lv_label_set_text_fmt(sb_right, "%d %%  %s", bat, icon);
    }
}

/* ---- Message bref en surimpression (volume, erreurs) -------------------- */
static lv_obj_t *toast_box;
static lv_timer_t *toast_timer;

static void toast_hide(lv_timer_t *t)
{
    (void)t;
    if (toast_box) lv_obj_add_flag(toast_box, LV_OBJ_FLAG_HIDDEN);
    toast_timer = NULL;
}

void toast(const char *text)
{
    if (!toast_box) {
        toast_box = lv_label_create(lv_layer_top());
        lv_obj_set_style_bg_color(toast_box, lv_color_hex(COL_PRESSED), 0);
        lv_obj_set_style_bg_opa(toast_box, LV_OPA_90, 0);
        lv_obj_set_style_radius(toast_box, S(24), 0);
        lv_obj_set_style_pad_hor(toast_box, S(36), 0);
        lv_obj_set_style_pad_ver(toast_box, S(22), 0);
        lv_obj_set_style_text_font(toast_box, font[F_BODY], 0);
        lv_obj_set_style_text_color(toast_box, lv_color_hex(COL_TEXT), 0);
        lv_obj_set_style_max_width(toast_box, S(560), 0);
        lv_label_set_long_mode(toast_box, LV_LABEL_LONG_WRAP);
        lv_obj_align(toast_box, LV_ALIGN_BOTTOM_MID, 0, -S(140));
    }
    lv_label_set_text(toast_box, text);
    lv_obj_remove_flag(toast_box, LV_OBJ_FLAG_HIDDEN);
    if (toast_timer) lv_timer_delete(toast_timer);
    toast_timer = lv_timer_create(toast_hide, 1500, NULL);
    lv_timer_set_repeat_count(toast_timer, 1);
}
