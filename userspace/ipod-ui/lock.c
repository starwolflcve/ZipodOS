/*
 * ipod-ui : écran de verrouillage, façon iPhone 4.
 *
 * En haut, une barre de verre fumé avec l'heure en grand et la date ; en
 * bas, une autre avec la glissière « faire glisser pour déverrouiller », dont
 * le texte est parcouru d'un reflet. Entre les deux, le fond d'écran : le
 * dégradé de l'apparence et la molette d'un iPod en filigrane, ou les
 * commandes du morceau en cours.
 *
 * Il s'affiche au démarrage et à chaque mise en veille, pour être là au
 * réveil. C'est une couche au-dessus de l'écran en cours (lv_layer_top), sous
 * la barre d'état : déverrouiller retrouve l'écran quitté, comme sur l'iPhone.
 */
#define _GNU_SOURCE
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ui.h"

#define BAR_H    S(196)                  /* barres de verre (haut et bas) */
#define TRACK_W  S(584)                  /* glissière */
#define TRACK_H  S(104)
#define TRACK_BW 2                       /* bord sombre de la glissière */
#define KNOB_W   S(128)
#define KNOB_H   S(84)
#define KNOB_PAD ((TRACK_H - 2 * TRACK_BW - KNOB_H) / 2)
#define SHINE_W  S(170)                  /* largeur du reflet */

static struct {
    lv_obj_t *root, *wall, *top, *bottom, *clock, *date, *wheel;
    lv_obj_t *music, *m_title, *m_artist, *m_play;
    lv_obj_t *track, *knob, *text, *shine, *shine_lbl;
    lv_timer_t *timer;
    int32_t grab;                        /* doigt - bord gauche du bouton */
    int unlocking;
} lk;

int lock_active(void) { return lk.root != NULL; }

/* ---- Verre fumé des barres : dégradé sombre translucide, reflet sur la
 * moitié haute, liseré clair du côté du fond d'écran ----------------------- */
static lv_obj_t *glass(lv_obj_t *parent, int32_t y, lv_border_side_t edge)
{
    lv_obj_t *g = lv_obj_create(parent);
    lv_obj_set_size(g, LV_PCT(100), BAR_H);
    lv_obj_set_pos(g, 0, y);
    lv_obj_set_style_radius(g, 0, 0);
    lv_obj_set_style_bg_opa(g, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(g, lv_color_hex(0x2E2F33), 0);
    lv_obj_set_style_bg_grad_color(g, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_grad_dir(g, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_main_opa(g, 170, 0);
    lv_obj_set_style_bg_grad_opa(g, 215, 0);
    lv_obj_set_style_border_side(g, edge, 0);
    lv_obj_set_style_border_width(g, 2, 0);
    lv_obj_set_style_border_color(g, lv_color_white(), 0);
    lv_obj_set_style_border_opa(g, LV_OPA_20, 0);
    lv_obj_set_style_pad_all(g, 0, 0);
    lv_obj_remove_flag(g, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *gloss = lv_obj_create(g);
    lv_obj_set_size(gloss, LV_PCT(100), BAR_H / 2);
    lv_obj_set_style_radius(gloss, 0, 0);
    lv_obj_set_style_border_width(gloss, 0, 0);
    lv_obj_set_style_bg_opa(gloss, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(gloss, lv_color_white(), 0);
    lv_obj_set_style_bg_grad_color(gloss, lv_color_white(), 0);
    lv_obj_set_style_bg_grad_dir(gloss, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_main_opa(gloss, 34, 0);
    lv_obj_set_style_bg_grad_opa(gloss, 10, 0);
    lv_obj_remove_flag(gloss, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return g;
}

/* ---- Fond d'écran : la molette d'un iPod en filigrane --------------------- */
static void ring(lv_obj_t *parent, int32_t d, uint32_t col)
{
    lv_obj_t *r = lv_obj_create(parent);
    lv_obj_set_size(r, d, d);
    lv_obj_center(r);
    lv_obj_set_style_radius(r, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(r, S(3), 0);
    lv_obj_set_style_border_color(r, lv_color_hex(col), 0);
    lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
}

static void wheel_label(lv_obj_t *parent, const char *txt, const lv_font_t *f, int32_t x, int32_t y)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_align(l, LV_ALIGN_CENTER, x, y);
}

static lv_obj_t *wheel_create(lv_obj_t *wall, int32_t cy)
{
    uint32_t col = theme->dark ? 0xFFFFFF : 0x000000;
    lv_obj_t *w = lv_obj_create(wall);
    lv_obj_set_size(w, S(420), S(420));
    lv_obj_align(w, LV_ALIGN_TOP_MID, 0, cy - S(210));
    lv_obj_set_style_bg_opa(w, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(w, 0, 0);
    lv_obj_set_style_pad_all(w, 0, 0);
    lv_obj_set_style_opa(w, theme->dark ? 38 : 30, 0);
    lv_obj_set_style_text_color(w, lv_color_hex(col), 0);
    lv_obj_remove_flag(w, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    ring(w, S(414), col);
    ring(w, S(150), col);
    wheel_label(w, "MENU", font[F_SMALL], 0, -S(140));
    wheel_label(w, LV_SYMBOL_NEXT, font[F_ICON], S(140), 0);
    wheel_label(w, LV_SYMBOL_PREV, font[F_ICON], -S(140), 0);
    wheel_label(w, LV_SYMBOL_PLAY " " LV_SYMBOL_PAUSE, font[F_SMALL], 0, S(140));
    return w;
}

/* ---- Morceau en cours : titre, artiste, commandes sur verre fumé ------- */
static void m_cmd(lv_event_t *e)
{
    const char *cmd = lv_event_get_user_data(e);
    if (!strcmp(cmd, "toggle") && player.index < 0) {
        if (!nsongs) return;
        zm_cmd("queue all");
        cmd = "play 0";
    }
    zm_cmd("%s", cmd);
    player_poll();
    statusbar_update();
    home_refresh();
}

static lv_obj_t *m_button(lv_obj_t *parent, const char *sym, int32_t x, const char *cmd)
{
    lv_obj_t *b = round_button(parent, sym, font[F_ICON_L], S(104), m_cmd, (void *)cmd);
    lv_obj_set_style_text_color(lv_obj_get_child(b, 0), lv_color_white(), 0);
    lv_obj_set_style_bg_color(b, lv_color_white(), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(b, LV_OPA_20, LV_STATE_PRESSED);
    lv_obj_align(b, LV_ALIGN_BOTTOM_MID, x, -S(14));
    return b;
}

static lv_obj_t *music_create(lv_obj_t *wall, int32_t y)
{
    lv_obj_t *m = lv_obj_create(wall);
    lv_obj_set_size(m, S(576), S(250));
    lv_obj_align(m, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_set_style_radius(m, S(28), 0);
    lv_obj_set_style_bg_color(m, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(m, LV_OPA_70, 0);
    lv_obj_set_style_border_width(m, 2, 0);
    lv_obj_set_style_border_color(m, lv_color_white(), 0);
    lv_obj_set_style_border_opa(m, LV_OPA_10, 0);
    lv_obj_set_style_pad_all(m, 0, 0);
    lv_obj_remove_flag(m, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lk.m_title = lv_label_create(m);
    one_line(lk.m_title, font[F_BODY_B], S(520));
    lv_obj_set_style_text_align(lk.m_title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(lk.m_title, lv_color_white(), 0);
    lv_obj_align(lk.m_title, LV_ALIGN_TOP_MID, 0, S(22));
    lk.m_artist = lv_label_create(m);
    one_line(lk.m_artist, font[F_SUB], S(520));
    lv_obj_set_style_text_align(lk.m_artist, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(lk.m_artist, lv_color_hex(0xC4CAD4), 0);
    lv_obj_align(lk.m_artist, LV_ALIGN_TOP_MID, 0, S(68));
    m_button(m, LV_SYMBOL_PREV, -S(170), "prev");
    lk.m_play = m_button(m, LV_SYMBOL_PLAY, 0, "toggle");
    m_button(m, LV_SYMBOL_NEXT, S(170), "next");
    return m;
}

/* ---- Heure, date et morceau, chaque seconde -------------------------------- */
static void lock_refresh(void)
{
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    clock_set(lk.clock, tm.tm_hour, tm.tm_min);
    char b[64];
    date_text(b, sizeof b, &tm);
    lv_label_set_text(lk.date, b);
    int music = player.index >= 0 && player.state;
    if (music) {
        lv_label_set_text(lk.m_title, player.title);
        lv_label_set_text(lk.m_artist, player.artist);
        lv_label_set_text(lv_obj_get_child(lk.m_play, 0), player.state == 1 ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
    }
    if (music) { lv_obj_remove_flag(lk.music, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(lk.wheel, LV_OBJ_FLAG_HIDDEN); }
    else { lv_obj_add_flag(lk.music, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(lk.wheel, LV_OBJ_FLAG_HIDDEN); }
}

static void lock_tick(lv_timer_t *t)
{
    (void)t;
    if (!hal_sleeping() && !lk.unlocking) lock_refresh();
}

/* ---- Reflet du texte : une bande douce (masque A8) glisse sur une copie
 * blanche du texte, posée exactement sur le texte gris ------------------- */
static lv_image_dsc_t shine_mask;

static const lv_image_dsc_t *shine_mask_get(int32_t w, int32_t h)
{
    if (shine_mask.data && shine_mask.header.w == w && shine_mask.header.h == h) return &shine_mask;
    uint8_t *a = malloc((size_t)w * h);
    if (!a) return NULL;
    for (int32_t x = 0; x < w; x++) {
        double s = sin(M_PI * (x + 0.5) / w);
        a[x] = (uint8_t)(255 * s * s + 0.5);
    }
    for (int32_t y = 1; y < h; y++) memcpy(a + (size_t)y * w, a, w);
    free((void *)shine_mask.data);
    shine_mask.header.magic = LV_IMAGE_HEADER_MAGIC;
    shine_mask.header.cf = LV_COLOR_FORMAT_A8;
    shine_mask.header.w = w;
    shine_mask.header.h = h;
    shine_mask.header.stride = w;
    shine_mask.data_size = w * h;
    shine_mask.data = a;
    return &shine_mask;
}

static void shine_move(void *obj, int32_t x)
{
    (void)obj;
    if (hal_sleeping()) return;          /* écran éteint : ne rien redessiner */
    lv_obj_set_x(lk.shine, x);
    lv_obj_set_x(lk.shine_lbl, -x);
}

/* ---- Glissière ------------------------------------------------------------------ */
static int32_t knob_max(void) { return lv_obj_get_content_width(lk.track) - KNOB_PAD - KNOB_W; }

/* Le texte s'efface à mesure que le bouton avance (à mi-course : invisible) */
static void knob_move(void *obj, int32_t x)
{
    (void)obj;
    lv_obj_set_x(lk.knob, x);
    int32_t span = knob_max() - KNOB_PAD, p = span > 0 ? (x - KNOB_PAD) * 510 / span : 0;
    lv_obj_set_style_opa(lk.text, p >= 255 ? LV_OPA_TRANSP : (lv_opa_t)(255 - p), 0);
}

static void unlock_done(lv_anim_t *a)
{
    (void)a;
    lv_obj_delete_async(lk.root);
    if (lk.timer) lv_timer_delete(lk.timer);
    memset(&lk, 0, sizeof lk);
}

static void slide_y(lv_obj_t *obj, int32_t to, lv_anim_completed_cb_t done)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_values(&a, lv_obj_get_y(obj), to);
    lv_anim_set_exec_cb(&a, (lv_anim_exec_xcb_t)lv_obj_set_y);
    lv_anim_set_duration(&a, 320);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in);
    if (done) lv_anim_set_completed_cb(&a, done);
    lv_anim_start(&a);
}

static void wall_fade(void *obj, int32_t v) { lv_obj_set_style_opa(obj, (lv_opa_t)v, 0); }

/* Déverrouiller : les barres s'écartent, le fond s'efface sur l'écran quitté */
static void unlock(void)
{
    lk.unlocking = 1;
    lv_anim_delete(lk.shine, NULL);
    lv_obj_remove_flag(lk.root, LV_OBJ_FLAG_CLICKABLE);
    statusbar_set_locked(0);
    statusbar_update();
    home_refresh();
    slide_y(lk.top, -BAR_H, NULL);
    slide_y(lk.bottom, lv_display_get_vertical_resolution(NULL), NULL);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, lk.wall);
    lv_anim_set_values(&a, LV_OPA_COVER, LV_OPA_TRANSP);
    lv_anim_set_exec_cb(&a, wall_fade);
    lv_anim_set_duration(&a, 320);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in);
    lv_anim_set_completed_cb(&a, unlock_done);
    lv_anim_start(&a);
}

static void on_knob(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_point_t p;
    if (lk.unlocking) return;
    lv_indev_get_point(lv_indev_active(), &p);
    if (code == LV_EVENT_PRESSED) {
        lv_anim_delete(lk.knob, NULL);
        lk.grab = p.x - lv_obj_get_x(lk.knob);
    } else if (code == LV_EVENT_PRESSING) {
        int32_t x = p.x - lk.grab, max = knob_max();
        knob_move(NULL, x < KNOB_PAD ? KNOB_PAD : x > max ? max : x);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        int32_t x = lv_obj_get_x(lk.knob);
        if (x >= knob_max() - S(6)) {
            unlock();
        } else {                                  /* pas jusqu'au bout : retour */
            lv_anim_t a;
            lv_anim_init(&a);
            lv_anim_set_var(&a, lk.knob);
            lv_anim_set_values(&a, x, KNOB_PAD);
            lv_anim_set_exec_cb(&a, knob_move);
            lv_anim_set_duration(&a, 260);
            lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
            lv_anim_start(&a);
        }
    }
}

static void slider_create(lv_obj_t *bar)
{
    lv_obj_t *t = lk.track = lv_obj_create(bar);
    lv_obj_set_size(t, TRACK_W, TRACK_H);
    lv_obj_center(t);
    lv_obj_set_style_radius(t, S(22), 0);
    lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(t, lv_color_hex(0x000000), 0);       /* creusée : */
    lv_obj_set_style_bg_grad_color(t, lv_color_hex(0x2A2B30), 0);  /* sombre en haut */
    lv_obj_set_style_bg_grad_dir(t, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_main_opa(t, 235, 0);
    lv_obj_set_style_bg_grad_opa(t, 200, 0);
    lv_obj_set_style_border_width(t, TRACK_BW, 0);
    lv_obj_set_style_border_color(t, lv_color_black(), 0);
    lv_obj_set_style_border_opa(t, LV_OPA_70, 0);
    lv_obj_set_style_outline_width(t, 2, 0);                         /* reflet du bord */
    lv_obj_set_style_outline_color(t, lv_color_white(), 0);
    lv_obj_set_style_outline_opa(t, 40, 0);
    lv_obj_set_style_pad_all(t, 0, 0);
    lv_obj_remove_flag(t, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    /* texte gris et sa copie blanche dans la bande du reflet */
    static const char txt[] = "faire glisser pour déverrouiller";
    int32_t tx = KNOB_PAD + KNOB_W + S(8), tw = TRACK_W - 2 * TRACK_BW - tx - KNOB_PAD;
    /* une seule ligne : sur un petit écran, l'arrondi des chasses peut
     * allonger le texte au-delà de la place ; prendre alors la police plus
     * petite */
    const lv_font_t *f = font[F_SLIDE];
    lv_point_t sz;
    lv_text_get_size(&sz, txt, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (sz.x > tw) f = font[F_SUB];
    int32_t lh = lv_font_get_line_height(f);
    lv_obj_t *g = lk.text = lv_obj_create(t);
    lv_obj_set_size(g, tw, lh);
    lv_obj_align(g, LV_ALIGN_LEFT_MID, tx, 0);
    lv_obj_set_style_bg_opa(g, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(g, 0, 0);
    lv_obj_set_style_pad_all(g, 0, 0);
    lv_obj_set_style_text_font(g, f, 0);
    lv_obj_set_style_text_align(g, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_remove_flag(g, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *l = lv_label_create(g);
    lv_label_set_text_static(l, txt);
    lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(l, tw);
    lv_obj_set_style_text_color(l, lv_color_hex(0x8C8D92), 0);
    lk.shine = lv_obj_create(g);
    lv_obj_set_size(lk.shine, SHINE_W, lh);
    lv_obj_set_style_bg_opa(lk.shine, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(lk.shine, 0, 0);
    lv_obj_set_style_pad_all(lk.shine, 0, 0);
    lv_obj_set_style_bitmap_mask_src(lk.shine, shine_mask_get(SHINE_W, lh), 0);
    lv_obj_remove_flag(lk.shine, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lk.shine_lbl = lv_label_create(lk.shine);
    lv_label_set_text_static(lk.shine_lbl, txt);
    lv_label_set_long_mode(lk.shine_lbl, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(lk.shine_lbl, tw);
    lv_obj_set_style_text_color(lk.shine_lbl, lv_color_white(), 0);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, lk.shine);
    lv_anim_set_values(&a, -SHINE_W, tw);
    lv_anim_set_exec_cb(&a, shine_move);
    lv_anim_set_duration(&a, 2300);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_repeat_delay(&a, 300);
    lv_anim_start(&a);

    /* bouton : aluminium clair, flèche grise */
    lv_obj_t *k = lk.knob = lv_obj_create(t);
    lv_obj_set_size(k, KNOB_W, KNOB_H);
    lv_obj_set_pos(k, KNOB_PAD, KNOB_PAD);
    lv_obj_set_style_radius(k, S(16), 0);
    lv_obj_set_style_bg_opa(k, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(k, lv_color_hex(0xFDFDFD), 0);
    lv_obj_set_style_bg_grad_color(k, lv_color_hex(0xB4B6BB), 0);
    lv_obj_set_style_bg_grad_dir(k, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_border_width(k, 1, 0);
    lv_obj_set_style_border_color(k, lv_color_hex(0x55575C), 0);
    lv_obj_set_style_pad_all(k, 0, 0);
    lv_obj_remove_flag(k, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(k, LV_OBJ_FLAG_PRESS_LOCK);   /* le doigt peut sortir du bouton */
    lv_obj_set_ext_click_area(k, S(20));
    lv_obj_t *arrow = lv_label_create(k);
    lv_label_set_text(arrow, LV_SYMBOL_RIGHT);
    lv_obj_set_style_text_font(arrow, font[F_ICON], 0);
    lv_obj_set_style_text_color(arrow, lv_color_hex(0x7E8086), 0);
    lv_obj_center(arrow);
    lv_obj_add_event_cb(k, on_knob, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(k, on_knob, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(k, on_knob, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(k, on_knob, LV_EVENT_PRESS_LOST, NULL);
}

/* ---- Affichage -------------------------------------------------------------------- */
void lock_show(void)
{
    if (lk.root && lk.unlocking) {           /* veille pendant le déverrouillage */
        if (lk.timer) lv_timer_delete(lk.timer);
        lv_obj_delete(lk.root);
        memset(&lk, 0, sizeof lk);
    }
    if (lk.root) {                           /* déjà là : glissière au départ */
        lv_anim_delete(lk.knob, NULL);
        knob_move(NULL, KNOB_PAD);
        lock_refresh();
        return;
    }
    int32_t h = lv_display_get_vertical_resolution(NULL);
    lv_obj_t *r = lk.root = lv_obj_create(lv_layer_top());
    lv_obj_set_size(r, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_radius(r, 0, 0);
    lv_obj_set_style_border_width(r, 0, 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(r, 0, 0);
    lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);           /* bloque l'écran dessous */
    lv_obj_move_to_index(r, 0);                          /* sous la barre d'état */

    /* fond d'écran (s'efface au déverrouillage, avec ce qu'il contient) */
    lv_obj_t *w = lk.wall = lv_obj_create(r);
    lv_obj_set_size(w, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_radius(w, 0, 0);
    lv_obj_set_style_border_width(w, 0, 0);
    lv_obj_set_style_pad_all(w, 0, 0);
    lv_obj_set_style_bg_color(w, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_grad_color(w, lv_color_hex(COL_BG2), 0);
    lv_obj_set_style_bg_grad_dir(w, LV_GRAD_DIR_VER, 0);
    lv_obj_remove_flag(w, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    int32_t mid = (STATUS_H + BAR_H + h - BAR_H) / 2;
    lk.wheel = wheel_create(w, mid);
    lk.music = music_create(w, STATUS_H + BAR_H + S(30));

    /* barre du haut : la date, puis l'heure, comme sur l'accueil */
    lk.top = glass(r, STATUS_H, LV_BORDER_SIDE_BOTTOM);
    lk.date = lv_label_create(lk.top);
    lv_obj_set_style_text_font(lk.date, font[F_SUB], 0);
    lv_obj_set_style_text_color(lk.date, lv_color_hex(0xE4E6EA), 0);
    lv_obj_align(lk.date, LV_ALIGN_TOP_MID, 0, S(26));
    lk.clock = clock_create(lk.top, font[F_LOCKCLOCK], 0xFFFFFF);
    lv_obj_align(lk.clock, LV_ALIGN_TOP_MID, 0, S(40));

    /* barre du bas : la glissière */
    lk.bottom = glass(r, h - BAR_H, LV_BORDER_SIDE_TOP);
    slider_create(lk.bottom);

    lk.timer = lv_timer_create(lock_tick, 1000, NULL);
    lock_refresh();
    statusbar_set_locked(1);
}
