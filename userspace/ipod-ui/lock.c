/*
 * ipod-ui : écran de verrouillage.
 *
 * C'est l'accueil, sans le dock : même fond, la date et l'heure à la même
 * place, et le widget « En écoute » quand un morceau est en cours. À la place
 * du dock, la glissière « faire glisser pour déverrouiller » : une capsule du
 * même verre, un bouton rond comme celui de lecture, un texte parcouru d'un
 * reflet. Au déverrouillage, l'écran s'efface sur l'accueil : l'heure ne
 * bouge pas.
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

#define TRACK_W  DOCK_W                  /* glissière : une capsule à la place du dock */
#define TRACK_H  S(112)
#define KNOB_W   S(96)                   /* bouton rond */
#define KNOB_PAD S(8)                    /* entre le bouton et le bord de la capsule */
#define SHINE_W  S(170)                  /* largeur du reflet */
#define DECEL    0.99                    /* projection du lancer (Apple : 0,99 à 0,998) */

static struct {
    lv_obj_t *root, *clock, *date;
    struct np_widget np;
    lv_obj_t *track, *trail, *knob, *text, *shine, *shine_lbl;
    lv_timer_t *timer;
    int day;                             /* jour affiché + 1 (0 : aucun) */
    int32_t grab;                        /* doigt - bord gauche du bouton */
    struct { int32_t x; uint32_t t; } hist[8];   /* dernières positions du bouton */
    int hn, hi;                          /* nombre ; prochaine case */
    int unlocking;
} lk;

int lock_active(void) { return lk.root != NULL; }

/* ---- Heure, date et morceau, chaque seconde -------------------------------- */
static void lock_refresh(void)
{
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    clock_set(lk.clock, tm.tm_hour, tm.tm_min);
    if (lk.day != tm.tm_yday + 1) {
        date_set(lk.date, &tm);
        lk.day = tm.tm_yday + 1;
    }
    if (player.index >= 0 && player.state) {
        np_widget_refresh(&lk.np);
        lv_obj_remove_flag(lk.np.card, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(lk.np.card, LV_OBJ_FLAG_HIDDEN);
    }
}

void lock_update(void)
{
    if (lk.root && !lk.unlocking) lock_refresh();
}

static void lock_tick(lv_timer_t *t)
{
    (void)t;
    if (hal_sleeping() || lk.unlocking) return;
    player_poll();                       /* l'écran dessous n'est pas forcément l'accueil */
    lock_refresh();
}

/* ---- Reflet du texte : une bande douce (masque A8) glisse sur une copie
 * du texte, posée exactement sur le texte gris ------------------------- */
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

/* Le bouton tire derrière lui une traînée ; le texte s'efface à mesure
 * qu'il avance (à mi-course : invisible) */
static void knob_move(void *obj, int32_t x)
{
    (void)obj;
    lv_obj_set_x(lk.knob, x);
    lv_obj_set_width(lk.trail, x - KNOB_PAD + KNOB_W);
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

/* fondu d'un seul bloc (calque) : là où les deux écrans sont pareils, rien
 * ne change, au lieu de voir chaque élément s'effacer sur celui de dessous */
static void root_fade(void *obj, int32_t v) { lv_obj_set_style_opa_layered(obj, (lv_opa_t)v, 0); }

/* Déverrouiller : l'écran s'efface sur celui qu'on avait quitté. Sur
 * l'accueil, le fond, la date et l'heure sont les mêmes et ne bougent pas :
 * seule la glissière laisse la place au dock. */
static void unlock(void)
{
    lk.unlocking = 1;
    lv_anim_delete(lk.shine, NULL);
    lv_obj_remove_flag(lk.root, LV_OBJ_FLAG_CLICKABLE);
    statusbar_set_locked(0);
    statusbar_update();
    home_refresh();
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, lk.root);
    lv_anim_set_values(&a, LV_OPA_COVER, LV_OPA_TRANSP);
    lv_anim_set_exec_cb(&a, root_fade);
    lv_anim_set_duration(&a, 280);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_completed_cb(&a, unlock_done);
    lv_anim_start(&a);
}

static void knob_anim(int32_t from, int32_t to, uint32_t ms, lv_anim_completed_cb_t done)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, lk.knob);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_exec_cb(&a, knob_move);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    if (done) lv_anim_set_completed_cb(&a, done);
    lv_anim_start(&a);
}

static void knob_arrived(lv_anim_t *a) { (void)a; unlock(); }

/* Vitesse du doigt au lâcher (px/s) : le chemin parcouru pendant les
 * dernières 100 ms. Nulle si le doigt s'est arrêté avant de lâcher. */
static void hist_push(int32_t x, uint32_t t)
{
    lk.hist[lk.hi].x = x;
    lk.hist[lk.hi].t = t;
    lk.hi = (lk.hi + 1) % 8;
    if (lk.hn < 8) lk.hn++;
}

static int32_t release_speed(uint32_t now)
{
    if (lk.hn < 2) return 0;
    int last = (lk.hi + 7) % 8, first = last;
    for (int n = 1; n < lk.hn; n++) {
        int j = (last + 8 - n) % 8;
        if (now - lk.hist[j].t > 100) break;
        first = j;
    }
    uint32_t dt = lk.hist[last].t - lk.hist[first].t;
    if (now - lk.hist[last].t > 100 || dt < 16) return 0;
    return (lk.hist[last].x - lk.hist[first].x) * 1000 / (int32_t)dt;
}

/* Le bouton suit le doigt là où il a été saisi, même hors de la capsule ;
 * il peut être rattrapé pendant son retour. Au lâcher, la vitesse du doigt
 * projette le point d'arrivée (comme un défilement qui ralentit) : un geste
 * vif vers la droite suffit, sans aller jusqu'au bout. */
static void on_knob(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_point_t p;
    if (lk.unlocking) return;
    lv_indev_get_point(lv_indev_active(), &p);
    uint32_t now = lv_tick_get();
    if (code == LV_EVENT_PRESSED) {
        lv_anim_delete(lk.knob, NULL);
        lk.grab = p.x - lv_obj_get_x(lk.knob);
        lk.hn = lk.hi = 0;
        hist_push(lv_obj_get_x(lk.knob), now);
    } else if (code == LV_EVENT_PRESSING) {
        int32_t x = p.x - lk.grab, max = knob_max();
        x = x < KNOB_PAD ? KNOB_PAD : x > max ? max : x;
        knob_move(NULL, x);
        hist_push(x, now);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        int32_t x = lv_obj_get_x(lk.knob), max = knob_max();
        int32_t end = x + (int32_t)(release_speed(now) / 1000.0 * DECEL / (1 - DECEL));
        if (x >= max - S(6)) {
            unlock();
        } else if (end >= max) {                  /* lancé : finir la course, puis ouvrir */
            lk.unlocking = 1;
            knob_anim(x, max, 140, knob_arrived);
        } else {                                  /* retour au départ */
            knob_anim(x, KNOB_PAD, 300, NULL);
        }
    }
}

static lv_obj_t *plain(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return o;
}

static void slider_create(lv_obj_t *parent)
{
    /* capsule du verre du dock, centrée là où se trouve le dock */
    lv_obj_t *t = lk.track = plain(parent);
    lv_obj_set_size(t, TRACK_W, TRACK_H);
    lv_obj_align(t, LV_ALIGN_BOTTOM_MID, 0, -(DOCK_GAP + (DOCK_H - TRACK_H) / 2));
    lv_obj_set_style_radius(t, LV_RADIUS_CIRCLE, 0);
    dock_material(t);
    int32_t bw = lv_obj_get_style_border_width(t, 0);

    /* traînée du bouton (sous le texte) : du bord gauche au bouton */
    lk.trail = plain(t);
    lv_obj_set_size(lk.trail, KNOB_W, KNOB_W);
    lv_obj_align(lk.trail, LV_ALIGN_LEFT_MID, KNOB_PAD, 0);
    lv_obj_set_style_radius(lk.trail, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(lk.trail, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_bg_opa(lk.trail, 30, 0);

    /* texte gris et sa copie, de la couleur du texte, dans la bande du reflet */
    static const char txt[] = "faire glisser pour déverrouiller";
    int32_t tx = KNOB_PAD + KNOB_W + S(8), tw = TRACK_W - 2 * bw - tx - KNOB_PAD;
    /* une seule ligne : sur un petit écran, l'arrondi des chasses peut
     * allonger le texte au-delà de la place ; prendre alors la police plus
     * petite */
    const lv_font_t *f = font[F_SLIDE];
    lv_point_t sz;
    lv_text_get_size(&sz, txt, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (sz.x > tw) f = font[F_SUB];
    int32_t lh = lv_font_get_line_height(f);
    lv_obj_t *g = lk.text = plain(t);
    lv_obj_set_size(g, tw, lh);
    lv_obj_align(g, LV_ALIGN_LEFT_MID, tx, 0);
    lv_obj_set_style_text_font(g, f, 0);
    lv_obj_set_style_text_align(g, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *l = lv_label_create(g);
    lv_label_set_text_static(l, txt);
    lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(l, tw);
    lv_obj_set_style_text_color(l, lv_color_hex(COL_TEXT2), 0);
    lk.shine = plain(g);
    lv_obj_set_size(lk.shine, SHINE_W, lh);
    lv_obj_set_style_bitmap_mask_src(lk.shine, shine_mask_get(SHINE_W, lh), 0);
    lk.shine_lbl = lv_label_create(lk.shine);
    lv_label_set_text_static(lk.shine_lbl, txt);
    lv_label_set_long_mode(lk.shine_lbl, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(lk.shine_lbl, tw);
    lv_obj_set_style_text_color(lk.shine_lbl, lv_color_hex(COL_TEXT), 0);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, lk.shine);
    lv_anim_set_values(&a, -SHINE_W, tw);
    lv_anim_set_exec_cb(&a, shine_move);
    lv_anim_set_duration(&a, 2300);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_repeat_delay(&a, 300);
    lv_anim_start(&a);

    /* bouton : le disque du bouton de lecture, flèche en négatif */
    lv_obj_t *k = lk.knob = plain(t);
    lv_obj_set_size(k, KNOB_W, KNOB_W);
    lv_obj_align(k, LV_ALIGN_LEFT_MID, KNOB_PAD, 0);
    lv_obj_set_style_radius(k, LV_RADIUS_CIRCLE, 0);
    lv_obj_add_flag(k, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);   /* le doigt peut sortir du bouton */
    lv_obj_set_ext_click_area(k, S(20));
    lv_obj_t *arrow = lv_label_create(k);
    lv_label_set_text(arrow, LV_SYMBOL_RIGHT);
    lv_obj_set_style_text_font(arrow, font[F_ICON], 0);
    lv_obj_center(arrow);
    button_primary(k);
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
    /* le fond de l'accueil ; bloque l'écran dessous, sous la barre d'état */
    lv_obj_t *r = lk.root = lv_obj_create(lv_layer_top());
    lv_obj_set_size(r, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_radius(r, 0, 0);
    lv_obj_set_style_border_width(r, 0, 0);
    lv_obj_set_style_pad_all(r, 0, 0);
    lv_obj_set_style_bg_color(r, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_grad_color(r, lv_color_hex(COL_BG2), 0);
    lv_obj_set_style_bg_grad_dir(r, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_text_color(r, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_text_font(r, font[F_BODY], 0);
    lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_move_to_index(r, 0);

    /* l'heure et le widget à la place qu'ils ont sur l'accueil */
    int32_t gap = home_gap(), y = STATUS_H + gap;
    clock_block(r, y, &lk.date, &lk.clock);
    np_widget_create(&lk.np, r, y + CLOCK_H + gap, NULL);
    slider_create(r);

    lk.timer = lv_timer_create(lock_tick, 1000, NULL);
    lock_refresh();
    statusbar_set_locked(1);
}
