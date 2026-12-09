/*
 * ipod-ui : apparence, polices, icônes, navigation et éléments communs.
 */
#define _GNU_SOURCE
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "ui.h"
#include "src/libs/lodepng/lodepng.h"      /* décodeur PNG fourni avec LVGL */

const lv_font_t *font[F_COUNT];

/* ---- Apparence -------------------------------------------------------------- */
const struct theme theme_dark = {
    .name = "sombre", .dark = 1,
    .bg = 0x000000, .bg2 = 0x1C1C1E,     /* le noir du premier iPhone */
    .nav = 0x1C1C1E, .nav2 = 0x111112,
    .surface = 0x1C1C1E, .pressed = 0x2C2C2E, .sep = 0x38383A,
    .text = 0xFFFFFF, .text2 = 0x8E8E93,
    .accent = 0x0A84FF,                  /* bleu vif : lisible sur noir */
    .card = 0x1C1C1E, .card_opa = LV_OPA_COVER, .card_pr = 0x2C2C2E, .card_pr_opa = LV_OPA_COVER,
    .card_shadow = LV_OPA_TRANSP,
    .dock = 0xFFFFFF, .dock_opa = 20, .dock_edge = 36,   /* verre, liseré de lumière */
    .toast = 0x2C2C2E, .veil_opa = LV_OPA_90,
};

const struct theme theme_light = {
    .name = "clair", .dark = 0,
    .bg = 0xF2F2F7, .bg2 = 0xDFDFE5,
    .nav = 0xFBFBFD, .nav2 = 0xEFEFF3,
    .surface = 0xFFFFFF, .pressed = 0xE5E5EA, .sep = 0xD1D1D6,
    .text = 0x000000, .text2 = 0x6E6E73,
    .accent = 0x007AFF,
    .card = 0xFFFFFF, .card_opa = LV_OPA_COVER, .card_pr = 0xF2F2F7, .card_pr_opa = LV_OPA_COVER,
    .card_shadow = 26,                   /* widget posé sur le fond */
    .dock = 0xFFFFFF, .dock_opa = LV_OPA_70, .dock_edge = LV_OPA_TRANSP,
    .toast = 0x1C1C1E, .veil_opa = 247,  /* sur blanc, le texte dessous se verrait */
};

const struct theme *theme = &theme_dark;

/* Réglages d'ipod-ui, dans le stockage de l'iPod (dossier caché .ipod, à
 * côté de l'état de zmusic) : une ligne « clé=valeur » par réglage. */
#define UI_CONF MEDIA "/.ipod/ipod-ui.conf"

/* Thème de LVGL, pour les éléments qui ne sont pas stylés à la main
 * (curseur de luminosité, barres de défilement) */
static void theme_apply(void)
{
    lv_display_t *d = lv_display_get_default();
    lv_display_set_theme(d, lv_theme_default_init(d, lv_color_hex(theme->accent),
                                                  lv_color_hex(theme->accent), theme->dark,
                                                  LV_FONT_DEFAULT));
}

void theme_load(void)
{
    char line[64];
    FILE *f = fopen(UI_CONF, "r");
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strcmp(line, "apparence=clair")) theme = &theme_light;
        else if (!strcmp(line, "apparence=sombre")) theme = &theme_dark;
    }
    if (f) fclose(f);
    theme_apply();
}

/* Écriture dans un fichier temporaire puis renommage : une coupure de
 * courant ne laisse jamais un fichier à moitié écrit. */
static void conf_save(void)
{
    mkdir(MEDIA "/.ipod", 0755);
    FILE *f = fopen(UI_CONF ".tmp", "w");
    if (!f) return;
    fprintf(f, "# Réglages de l'interface d'ipodOS\napparence=%s\n", theme->name);
    int ok = fflush(f) == 0 && fsync(fileno(f)) == 0;
    if (fclose(f) == 0 && ok) rename(UI_CONF ".tmp", UI_CONF);
    else unlink(UI_CONF ".tmp");
}

void theme_set(const struct theme *t)
{
    if (t == theme) return;
    theme = t;
    theme_apply();
    conf_save();
}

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
    size_t lr = 0, lb = 0, lm = 0;
    void *reg = load_file(IPOD_ROOT "/usr/share/fonts/Inter-Regular.ttf", &lr);
    void *bold = load_file(IPOD_ROOT "/usr/share/fonts/Inter-SemiBold.ttf", &lb);
    void *medium = load_file(IPOD_ROOT "/usr/share/fonts/Inter-Medium.ttf", &lm);
    if (!medium) { medium = reg; lm = lr; }         /* police absente : Regular */
    const lv_font_t *i24 = icon_font(24), *i32 = icon_font(32), *i48 = icon_font(48);
    font[F_SMALL]  = ttf(bold, lb, 24, i24);   /* barre d'état, petites étiquettes */
    font[F_SUB]    = ttf(reg, lr, 26, i24);    /* sous-titres de liste */
    font[F_SLIDE]  = ttf(reg, lr, 30, i32);    /* « faire glisser pour déverrouiller » */
    font[F_BODY]   = ttf(reg, lr, 34, i32);    /* texte courant (17 pt) */
    font[F_BODY_B] = ttf(bold, lb, 34, i32);   /* titres de barre */
    font[F_TITLE]  = ttf(bold, lb, 44, i48);
    font[F_LARGE]  = ttf(bold, lb, 60, i48);   /* grands titres */
    font[F_CLOCK]  = ttf(medium, lm, 180, i48); /* horloge (accueil, verrouillage) */
    font[F_ICON]   = i32;
    font[F_ICON_L] = i48;
}

/* ---- Grande horloge ------------------------------------------------------- */
lv_obj_t *clock_create(lv_obj_t *parent, const lv_font_t *f, uint32_t color)
{
    lv_obj_t *c = lv_obj_create(parent);
    lv_obj_set_size(c, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(c, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(c, 0, 0);
    lv_obj_set_style_pad_all(c, 0, 0);
    lv_obj_set_style_pad_column(c, 0, 0);               /* le thème espace les éléments */
    lv_obj_set_style_text_font(c, f, 0);
    lv_obj_set_style_text_color(c, lv_color_hex(color), 0);
    /* en très grand, des chiffres trop espacés : resserrer de 0,022 em,
     * l'approche d'Inter aux grandes tailles (« Display ») */
    int32_t em = lv_font_get_line_height(f) * 100 / 121;
    lv_obj_set_style_text_letter_space(c, -(em * 22 + 500) / 1000, 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
    lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_label_create(c);                                  /* heures */
    lv_obj_t *colon = lv_label_create(c);
    lv_label_set_text(colon, ":");
    /* Inter : deux-points calés sur les minuscules ; les chiffres sont plus
     * hauts (0,73 em contre 0,55) : remonter de 0,09 em (ligne = 1,21 em).
     * Ses marges sont faites pour le texte : resserrer à 0,05 em de chaque côté. */
    lv_obj_set_style_translate_y(colon, -em * 9 / 100, 0);
    lv_font_glyph_dsc_t g;
    if (lv_font_get_glyph_dsc(f, &g, ':', '0')) {
        int32_t lsb = g.ofs_x, rsb = g.adv_w - g.box_w - g.ofs_x;
        lv_obj_set_style_margin_left(colon, em / 20 - lsb, 0);
        lv_obj_set_style_margin_right(colon, em / 20 - rsb, 0);
    }
    lv_label_create(c);                                  /* minutes */
    return c;
}

void clock_set(lv_obj_t *c, int h, int m)
{
    lv_label_set_text_fmt(lv_obj_get_child(c, 0), "%02d", h);
    lv_label_set_text_fmt(lv_obj_get_child(c, 2), "%02d", m);
}

/* ---- Icônes d'applications -------------------------------------------------
 * PNG de 256 px dans /usr/share/ipod-ui/icons, décodés une fois puis réduits
 * à la taille exacte de l'écran par moyenne des surfaces : plus net que la
 * mise à l'échelle de LVGL au moment du dessin. Gardés pour toute la durée
 * du programme (quelques centaines de Ko). */
#define ICON_DIR  IPOD_ROOT "/usr/share/ipod-ui/icons/"
#define ICONS_MAX 16

static struct { char name[16]; int px; lv_image_dsc_t dsc; } icons[ICONS_MAX];
static int nicons;

/* Réduction w x h (RGBA, stride octets par ligne) -> px x px (ARGB8888 de
 * LVGL : B, G, R, A), en deux passes, couleurs prémultipliées par l'alpha. */
static uint8_t *icon_resize(const uint8_t *src, unsigned w, unsigned h, unsigned stride, int px)
{
    float sx = (float)w / px, sy = (float)h / px;
    float *tmp = calloc((size_t)h * px * 4, sizeof *tmp);
    uint8_t *out = malloc((size_t)px * px * 4);
    if (!tmp || !out) { free(tmp); free(out); return NULL; }
    for (unsigned y = 0; y < h; y++)
        for (int ox = 0; ox < px; ox++) {
            float a = ox * sx, b = a + sx, *acc = tmp + ((size_t)y * px + ox) * 4;
            for (unsigned x = (unsigned)a; x < w && x < b; x++) {
                const uint8_t *p = src + (size_t)y * stride + x * 4;
                float cov = fminf(b, x + 1) - fmaxf(a, x), al = p[3] * cov;
                acc[0] += p[0] * al; acc[1] += p[1] * al; acc[2] += p[2] * al; acc[3] += al;
            }
        }
    for (int oy = 0; oy < px; oy++)
        for (int ox = 0; ox < px; ox++) {
            float a = oy * sy, b = a + sy, acc[4] = { 0 };
            for (unsigned y = (unsigned)a; y < h && y < b; y++) {
                float cov = fminf(b, y + 1) - fmaxf(a, y);
                const float *t = tmp + ((size_t)y * px + ox) * 4;
                for (int k = 0; k < 4; k++) acc[k] += t[k] * cov;
            }
            uint8_t *o = out + ((size_t)oy * px + ox) * 4;
            float al = acc[3];
            for (int k = 0; k < 3; k++)
                o[2 - k] = al > 0 ? (uint8_t)fminf(acc[k] / al + 0.5f, 255) : 0;
            o[3] = (uint8_t)fminf(al / (sx * sy) + 0.5f, 255);
        }
    free(tmp);
    return out;
}

const lv_image_dsc_t *app_icon(const char *name, int px)
{
    for (int i = 0; i < nicons; i++)
        if (icons[i].px == px && !strcmp(icons[i].name, name)) return &icons[i].dsc;
    if (nicons == ICONS_MAX || px <= 0 || strlen(name) >= sizeof icons[0].name) return NULL;
    char path[160];
    snprintf(path, sizeof path, ICON_DIR "%s.png", name);
    size_t len = 0;
    void *png = load_file(path, &len);
    if (!png) return NULL;
    /* Le lodepng de LVGL est modifié : il rend un lv_draw_buf_t (pixels
     * RGBA dans ->data), pas un simple tableau d'octets. */
    lv_draw_buf_t *buf = NULL;
    unsigned w = 0, h = 0;
    unsigned err = lodepng_decode32((unsigned char **)&buf, &w, &h, png, len);
    free(png);
    uint8_t *data = err || !buf ? NULL : icon_resize(buf->data, w, h, buf->header.stride, px);
    if (buf) lv_draw_buf_destroy(buf);
    if (!data) return NULL;
    lv_image_dsc_t *d = &icons[nicons].dsc;
    d->header.magic = LV_IMAGE_HEADER_MAGIC;
    d->header.cf = LV_COLOR_FORMAT_ARGB8888;
    d->header.w = d->header.h = px;
    d->header.stride = px * 4;
    d->data_size = px * px * 4;
    d->data = data;
    snprintf(icons[nicons].name, sizeof icons[0].name, "%s", name);
    icons[nicons].px = px;
    return &icons[nicons++].dsc;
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

    /* barre de titre : le dégradé des barres des premiers iOS, en très léger */
    lv_obj_t *bar = lv_obj_create(scr);
    lv_obj_set_size(bar, LV_PCT(100), NAVBAR_H);
    lv_obj_set_pos(bar, 0, STATUS_H);
    lv_obj_set_style_bg_color(bar, lv_color_hex(theme->nav), 0);
    lv_obj_set_style_bg_grad_color(bar, lv_color_hex(theme->nav2), 0);
    lv_obj_set_style_bg_grad_dir(bar, LV_GRAD_DIR_VER, 0);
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

/* Remplace toute la pile par un nouvel accueil et, au-dessus, l'écran top
 * (ou rien) : sert au changement d'apparence, qui recrée les écrans. Les
 * anciens sont supprimés ; celui affiché s'efface en fondu vers le nouveau. */
void nav_replace(lv_obj_t *home, lv_obj_t *top)
{
    lv_obj_t *cur = lv_screen_active();
    for (int i = 0; i < depth; i++)
        if (stack[i] != cur) lv_obj_delete(stack[i]);
    depth = 0;
    if (top) {
        stack[depth++] = home;
        stack[depth++] = top;
    }
    lv_screen_load_anim(top ? top : home, LV_SCR_LOAD_ANIM_FADE_IN, 250, 0, true);
}

/* ---- Listes -----------------------------------------------------------------
 * Le dernier enfant du parent dit où va une nouvelle ligne : dans le groupe
 * en cours s'il en est un ; sinon dans un nouveau groupe, en retrait et
 * arrondi s'il suit un titre de section. Les marques sont des adresses. */
static char tag_section, tag_inset, tag_plain;

lv_obj_t *list_section(lv_obj_t *parent, const char *title)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, title);
    lv_obj_set_user_data(l, &tag_section);
    lv_obj_set_style_text_font(l, font[F_SUB], 0);
    lv_obj_set_style_text_color(l, lv_color_hex(COL_TEXT2), 0);
    lv_obj_set_style_pad_left(l, 2 * MARGIN, 0);      /* aligné sur le texte des lignes */
    lv_obj_set_style_pad_top(l, S(32), 0);
    lv_obj_set_style_pad_bottom(l, S(10), 0);
    return l;
}

lv_obj_t *list_group(lv_obj_t *parent)
{
    uint32_t n = lv_obj_get_child_count(parent);
    lv_obj_t *last = n ? lv_obj_get_child(parent, n - 1) : NULL;
    void *tag = last ? lv_obj_get_user_data(last) : NULL;
    if (tag == &tag_inset || tag == &tag_plain) return last;
    int inset = tag == &tag_section;
    lv_obj_t *g = lv_obj_create(parent);
    lv_obj_set_user_data(g, inset ? &tag_inset : &tag_plain);
    lv_obj_set_size(g, lv_display_get_horizontal_resolution(NULL) - (inset ? 2 * MARGIN : 0),
                    LV_SIZE_CONTENT);
    if (inset) {
        lv_obj_set_style_margin_left(g, MARGIN, 0);
        lv_obj_set_style_radius(g, S(20), 0);
        lv_obj_set_style_clip_corner(g, true, 0);      /* appui sur la première ligne */
    } else {
        lv_obj_set_style_radius(g, 0, 0);
    }
    lv_obj_set_style_bg_color(g, lv_color_hex(COL_SURFACE), 0);
    lv_obj_set_style_bg_opa(g, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(g, 0, 0);
    lv_obj_set_style_pad_all(g, 0, 0);
    lv_obj_set_style_pad_row(g, 0, 0);
    lv_obj_set_flex_flow(g, LV_FLEX_FLOW_COLUMN);
    lv_obj_remove_flag(g, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return g;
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
    lv_obj_t *g = list_group(parent);
    int inset = lv_obj_get_user_data(g) == &tag_inset;
    int first = lv_obj_get_child_count(g) == 0;
    lv_obj_t *row = lv_obj_create(g);
    lv_obj_set_size(row, LV_PCT(100), sub ? S(112) : ROW_H);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);            /* le groupe fait le fond */
    lv_obj_set_style_bg_color(row, lv_color_hex(COL_PRESSED), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_radius(row, 0, 0);
    lv_obj_set_style_border_width(row, first ? 0 : 1, 0);     /* séparateur au-dessus */
    lv_obj_set_style_border_side(row, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_color(row, lv_color_hex(COL_SEP), 0);
    lv_obj_set_style_pad_hor(row, MARGIN, 0);
    lv_obj_set_style_pad_ver(row, 0, 0);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    if (cb) lv_obj_add_event_cb(row, cb, LV_EVENT_CLICKED, data);
    else lv_obj_remove_flag(row, LV_OBJ_FLAG_CLICKABLE);

    /* le texte prend toute la place que la valeur de droite laisse */
    int32_t text_w = S(640 - (inset ? 4 : 2) * 32);
    if (right) {
        lv_point_t sz;
        lv_text_get_size(&sz, right, font[F_SUB], 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        text_w -= sz.x + S(24);
        if (text_w < S(160)) text_w = S(160);
    }
    lv_obj_t *t = lv_label_create(row);
    lv_label_set_text(t, text);
    one_line(t, font[F_BODY], text_w);
    if (sub) {
        lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, S(14));
        lv_obj_t *s = lv_label_create(row);
        lv_label_set_text(s, sub);
        one_line(s, font[F_SUB], text_w);
        lv_obj_set_style_text_color(s, lv_color_hex(COL_TEXT2), 0);
        lv_obj_align(s, LV_ALIGN_BOTTOM_LEFT, 0, -S(14));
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

/* Bouton principal (lecture) : un disque plein de la couleur du texte, le
 * symbole en négatif. Il s'enfonce dès que le doigt le touche. */
void button_primary(lv_obj_t *b)
{
    static const lv_style_prop_t props[] = { LV_STYLE_TRANSFORM_SCALE_X, LV_STYLE_TRANSFORM_SCALE_Y,
                                             LV_STYLE_BG_COLOR, 0 };
    static lv_style_transition_dsc_t tr;
    if (!tr.props) lv_style_transition_dsc_init(&tr, props, lv_anim_path_ease_out, 120, 0, NULL);
    lv_obj_set_style_bg_color(b, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(COL_TEXT2), LV_STATE_PRESSED);
    lv_obj_set_style_transform_pivot_x(b, LV_PCT(50), 0);
    lv_obj_set_style_transform_pivot_y(b, LV_PCT(50), 0);
    lv_obj_set_style_transform_scale(b, 240, LV_STATE_PRESSED);     /* 94 % */
    lv_obj_set_style_transition(b, &tr, 0);
    lv_obj_set_style_transition(b, &tr, LV_STATE_PRESSED);
    lv_obj_set_style_text_color(lv_obj_get_child(b, 0),
                                lv_color_hex(theme->dark ? 0x000000 : 0xFFFFFF), 0);
}

/* Verre du dock : blanc translucide et liseré clair en sombre, blanc
 * laiteux en clair ; la glissière de l'écran de verrouillage le reprend */
void dock_material(lv_obj_t *o)
{
    lv_obj_set_style_bg_color(o, lv_color_hex(theme->dock), 0);
    lv_obj_set_style_bg_opa(o, theme->dock_opa, 0);
    lv_obj_set_style_border_width(o, theme->dock_edge ? 1 : 0, 0);
    lv_obj_set_style_border_color(o, lv_color_white(), 0);
    lv_obj_set_style_border_opa(o, theme->dock_edge, 0);
}

/* Curseur : piste fine, remplissage bleu et bouton blanc ombré, comme les
 * curseurs des premiers iOS, sans le relief ; zone tactile élargie (doigt) */
void slider_style(lv_obj_t *s)
{
    lv_obj_set_height(s, S(8));
    lv_obj_set_style_bg_color(s, lv_color_hex(COL_SEP), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s, lv_color_hex(COL_ACCENT), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, lv_color_white(), LV_PART_KNOB);
    lv_obj_set_style_pad_all(s, S(14), LV_PART_KNOB);
    lv_obj_set_style_shadow_width(s, S(10), LV_PART_KNOB);
    lv_obj_set_style_shadow_offset_y(s, S(2), LV_PART_KNOB);
    lv_obj_set_style_shadow_color(s, lv_color_black(), LV_PART_KNOB);
    lv_obj_set_style_shadow_opa(s, LV_OPA_30, LV_PART_KNOB);
    lv_obj_set_ext_click_area(s, S(36));
}

/* ---- Barre d'état (lecture, Bluetooth, batterie), au-dessus de tous les écrans
 * La même partout que sur l'écran de verrouillage : verre noir, texte blanc,
 * sans heure (elle est en grand sur l'accueil et l'écran verrouillé). Sur
 * l'écran verrouillé, un cadenas au milieu. */
static lv_obj_t *sb_bar, *sb_left, *sb_right, *sb_bt, *sb_lock;
static int sb_locked;
static lv_obj_t *toast_box;
static lv_timer_t *toast_timer;

/* Appelée au démarrage, puis à chaque changement d'apparence : recrée la
 * barre d'état ; le message bref sera recréé aux nouvelles couleurs. */
void statusbar_init(void)
{
    if (sb_bar) lv_obj_delete(sb_bar);
    if (toast_box) { lv_obj_delete(toast_box); toast_box = NULL; }
    if (toast_timer) { lv_timer_delete(toast_timer); toast_timer = NULL; }
    lv_obj_t *top = lv_layer_top();
    lv_obj_t *bar = sb_bar = lv_obj_create(top);
    lv_obj_move_to_index(bar, 0);         /* sous le menu Éteindre s'il est ouvert */
    lv_obj_set_size(bar, LV_PCT(100), STATUS_H);
    lv_obj_set_style_border_width(bar, 0, 0);
    lv_obj_set_style_radius(bar, 0, 0);
    lv_obj_set_style_pad_hor(bar, S(16), 0);
    lv_obj_set_style_pad_ver(bar, 0, 0);
    lv_obj_set_style_text_font(bar, font[F_SMALL], 0);
    lv_obj_set_style_bg_color(bar, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_80, 0);           /* lisible sur l'apparence claire */
    lv_obj_set_style_text_color(bar, lv_color_white(), 0);
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    sb_left = lv_label_create(bar);
    lv_obj_align(sb_left, LV_ALIGN_LEFT_MID, 0, 0);
    sb_right = lv_label_create(bar);
    lv_obj_align(sb_right, LV_ALIGN_RIGHT_MID, 0, 0);
    sb_bt = lv_label_create(bar);                 /* Bluetooth, à gauche de la batterie */
    lv_label_set_text(sb_bt, LV_SYMBOL_BLUETOOTH);
    lv_obj_add_flag(sb_bt, LV_OBJ_FLAG_HIDDEN);

    /* cadenas (écran verrouillé) : anse en anneau, corps plein */
    sb_lock = lv_obj_create(bar);
    lv_obj_set_size(sb_lock, S(22), S(28));
    lv_obj_align(sb_lock, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_opa(sb_lock, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(sb_lock, 0, 0);
    lv_obj_set_style_pad_all(sb_lock, 0, 0);
    lv_obj_remove_flag(sb_lock, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *anse = lv_obj_create(sb_lock);
    lv_obj_set_size(anse, S(14), S(20));
    lv_obj_align(anse, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_radius(anse, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(anse, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(anse, S(3) > 2 ? S(3) : 2, 0);
    lv_obj_set_style_border_color(anse, lv_color_white(), 0);
    lv_obj_t *corps = lv_obj_create(sb_lock);
    lv_obj_set_size(corps, S(22), S(16));
    lv_obj_align(corps, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_radius(corps, S(3), 0);
    lv_obj_set_style_bg_color(corps, lv_color_white(), 0);
    lv_obj_set_style_border_width(corps, 0, 0);
    statusbar_set_locked(sb_locked);
    statusbar_update();
}

void statusbar_set_locked(int on)
{
    sb_locked = on;
    if (!sb_bar) return;
    if (on) lv_obj_remove_flag(sb_lock, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(sb_lock, LV_OBJ_FLAG_HIDDEN);
}

void statusbar_update(void)
{
    if (!sb_left) return;
    lv_label_set_text(sb_left, player.state == 1 ? LV_SYMBOL_PLAY "  ipodOS" :
                               player.state == 2 ? LV_SYMBOL_PAUSE "  ipodOS" : "ipodOS");
    /* Bluetooth : estompé s'il est allumé, net quand un appareil est connecté */
    int b = bt_icon();
    if (b) lv_obj_remove_flag(sb_bt, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(sb_bt, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_text_opa(sb_bt, b == 2 ? LV_OPA_COVER : LV_OPA_50, 0);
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
    if (b) {
        lv_obj_update_layout(sb_right);               /* largeur du nouveau texte */
        lv_obj_align_to(sb_bt, sb_right, LV_ALIGN_OUT_LEFT_MID, bat < 0 ? 0 : -S(16), 0);
    }
}

/* ---- Message bref en surimpression (volume, erreurs) -------------------- */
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
        lv_obj_set_style_bg_color(toast_box, lv_color_hex(theme->toast), 0);
        lv_obj_set_style_bg_opa(toast_box, LV_OPA_90, 0);
        lv_obj_set_style_radius(toast_box, S(24), 0);
        lv_obj_set_style_pad_hor(toast_box, S(36), 0);
        lv_obj_set_style_pad_ver(toast_box, S(22), 0);
        lv_obj_set_style_text_font(toast_box, font[F_BODY], 0);
        lv_obj_set_style_text_color(toast_box, lv_color_white(), 0);
        lv_obj_set_style_max_width(toast_box, S(560), 0);
        lv_label_set_long_mode(toast_box, LV_LABEL_LONG_WRAP);
        lv_obj_align(toast_box, LV_ALIGN_BOTTOM_MID, 0, -S(140));
    }
    lv_label_set_text(toast_box, text);
    lv_obj_remove_flag(toast_box, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(toast_box);       /* au-dessus de l'écran verrouillé */
    if (toast_timer) lv_timer_delete(toast_timer);
    toast_timer = lv_timer_create(toast_hide, 1500, NULL);
    lv_timer_set_repeat_count(toast_timer, 1);
}
