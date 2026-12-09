/*
 * ipod-ui : Bluetooth (Réglages > Bluetooth), client du service zbt.
 *
 * Comme les Réglages de l'iPhone :
 *   - un interrupteur « Bluetooth » ;
 *   - « Mes appareils » : les appareils jumelés et leur état ; toucher
 *     ouvre leur écran (se connecter, se déconnecter, oublier) ;
 *   - « Autres appareils » : ce que trouve la recherche, lancée tant que
 *     l'écran est ouvert ; toucher jumelle puis connecte.
 * Un minuteur relit l'état de zbt chaque seconde, où que l'on soit : icône
 * de la barre d'état, messages (échec de connexion…) et demandes de code de
 * jumelage, qui s'affichent par-dessus tout.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui.h"

#define MAX_DEVS 32

struct btdev {
    char addr[18], kind[16], state[16], name[64];
};

/* ---- État de zbt (« zbt status ») ----------------------------------------- */
static struct {
    int ok;                              /* le service répond */
    int adapter, powered, scanning, connected;
    unsigned seq;                        /* numéro du dernier message */
    char msg[160];
    int pair;                            /* 0, 1 : confirmer le code, 2 : le taper */
    char code[8], pair_name[64];
} bt;

static void bt_poll(void)
{
    char *r, v[192];
    if (zbt_request("status", &r)) {
        bt.ok = bt.adapter = bt.powered = bt.scanning = bt.connected = bt.pair = 0;
        return;
    }
    bt.ok = 1;
    reply_field(r, "adapter", v, sizeof v);
    bt.adapter = atoi(v);
    reply_field(r, "powered", v, sizeof v);
    bt.powered = atoi(v);
    reply_field(r, "scanning", v, sizeof v);
    bt.scanning = atoi(v);
    reply_field(r, "connected", v, sizeof v);
    bt.connected = atoi(v);
    reply_field(r, "msg", v, sizeof v);  /* « 3 Impossible de… » */
    char *text;
    bt.seq = (unsigned)strtoul(v, &text, 10);
    snprintf(bt.msg, sizeof bt.msg, "%s", *text == ' ' ? text + 1 : "");
    reply_field(r, "pairing", v, sizeof v);   /* « confirm 482913 Téléphone » */
    char how[16];
    unsigned code;
    int at = 0;
    bt.pair = 0;
    if (sscanf(v, "%15s %u %n", how, &code, &at) == 2 && at > 0) {
        bt.pair = strcmp(how, "confirm") ? 2 : 1;
        snprintf(bt.code, sizeof bt.code, "%06u", code % 1000000);
        snprintf(bt.pair_name, sizeof bt.pair_name, "%s", v + at);
    }
    free(r);
}

int bt_icon(void)
{
    if (!bt.ok || !bt.adapter || !bt.powered) return 0;
    return bt.connected ? 2 : 1;
}

/* « zbt devices » : adresse, type, état, nom (le plus récent d'abord) */
static int devices_load(struct btdev *d, char *raw, size_t rawn)
{
    char *r, *save, *line;
    int n = 0;
    raw[0] = 0;
    if (zbt_request("devices", &r)) return 0;
    snprintf(raw, rawn, "%s", r);
    for (line = strtok_r(r, "\n", &save); line && n < MAX_DEVS; line = strtok_r(NULL, "\n", &save)) {
        char *f[4];
        int k = 0;
        for (char *p = line; k < 4;) {
            f[k++] = p;
            char *t = k < 4 ? strchr(p, '\t') : NULL;
            if (!t) break;
            *t = 0;
            p = t + 1;
        }
        if (k < 4) continue;
        snprintf(d[n].addr, sizeof d[n].addr, "%s", f[0]);
        snprintf(d[n].kind, sizeof d[n].kind, "%s", f[1]);
        snprintf(d[n].state, sizeof d[n].state, "%s", f[2]);
        snprintf(d[n].name, sizeof d[n].name, "%s", f[3]);
        n++;
    }
    free(r);
    return n;
}

static int is_mine(const struct btdev *d)        /* jumelé */
{
    return strcmp(d->state, "found") && strcmp(d->state, "pairing");
}

static const char *kind_label(const char *k)
{
    static const char *const names[][2] = {
        { "headphones", "Casque" }, { "speaker", "Enceinte" }, { "gamepad", "Manette" },
        { "keyboard", "Clavier" }, { "mouse", "Souris" }, { "phone", "Téléphone" },
        { "computer", "Ordinateur" },
    };
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        if (!strcmp(k, names[i][0])) return names[i][1];
    return "Appareil";
}

static const char *state_label(const char *s)
{
    return !strcmp(s, "connected") ? "Connecté" : !strcmp(s, "connecting") ? "Connexion…" :
           !strcmp(s, "pairing") ? "Jumelage…" : !strcmp(s, "paired") ? "Non connecté" : "";
}

/* ---- Écrans ------------------------------------------------------------------ */
static struct {
    lv_obj_t *scr;                       /* Bluetooth */
    lv_obj_t *dev;                       /* un appareil jumelé */
    char dev_addr[18];
    char sig[4096], dev_sig[256];        /* dernier affichage : reconstruire s'il change */
    struct btdev loaded[MAX_DEVS];       /* dernière liste de zbt */
    int nloaded;
    struct btdev shown[MAX_DEVS];        /* appareils des lignes affichées */
    int ticks;
} ui;
static lv_obj_t *settings_row;           /* ligne « Bluetooth » des Réglages */

static void refresh(void);
static void refresh_cb(lv_timer_t *t) { (void)t; bt_poll(); refresh(); }

/* après une commande : relire bientôt (l'interrupteur finit de glisser) */
static void refresh_soon(void)
{
    lv_timer_t *t = lv_timer_create(refresh_cb, 250, NULL);
    lv_timer_set_repeat_count(t, 1);
}

/* un doigt sur l'écran : ne pas reconstruire la liste sous lui */
static int touching(void)
{
    for (lv_indev_t *i = lv_indev_get_next(NULL); i; i = lv_indev_get_next(i))
        if (lv_indev_get_type(i) == LV_INDEV_TYPE_POINTER &&
            lv_indev_get_state(i) == LV_INDEV_STATE_PRESSED)
            return 1;
    return 0;
}

static void rebuild(lv_obj_t *scr, void (*build)(lv_obj_t *c))
{
    lv_obj_t *c = screen_content(scr);
    int32_t y = lv_obj_get_scroll_y(c);
    lv_obj_clean(c);
    build(c);
    lv_obj_update_layout(c);
    lv_obj_scroll_to_y(c, y, LV_ANIM_OFF);          /* même position */
}

static lv_obj_t *row_switch(lv_obj_t *row, int on, lv_event_cb_t cb)
{
    lv_obj_t *sw = lv_switch_create(row);
    lv_obj_set_size(sw, S(100), S(56));
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(sw, lv_color_hex(COL_SEP), LV_PART_MAIN);
    lv_obj_set_style_bg_color(sw, lv_color_hex(COL_ACCENT), LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(sw, lv_color_white(), LV_PART_KNOB);
    if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
    if (cb) lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, NULL);
    else lv_obj_add_state(sw, LV_STATE_DISABLED);
    return sw;
}

static void row_color(lv_obj_t *row, uint32_t col)  /* texte d'une ligne-bouton */
{
    lv_obj_set_style_text_color(lv_obj_get_child(row, 0), lv_color_hex(col), 0);
}

/* petite roue à droite du titre de section pendant la recherche */
static void section_spinner(lv_obj_t *title)
{
    lv_point_t sz;                       /* le titre prend la largeur : la roue est dedans */
    lv_text_get_size(&sz, lv_label_get_text(title), font[F_SUB], 0, 0, LV_COORD_MAX,
                     LV_TEXT_FLAG_NONE);
    lv_obj_set_width(title, LV_PCT(100));
    lv_obj_t *sp = lv_spinner_create(title);
    lv_spinner_set_anim_params(sp, 1000, 240);
    lv_obj_set_size(sp, S(28), S(28));
    lv_obj_set_style_arc_width(sp, S(4) > 2 ? S(4) : 2, LV_PART_MAIN);
    lv_obj_set_style_arc_width(sp, S(4) > 2 ? S(4) : 2, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(sp, lv_color_hex(COL_SEP), LV_PART_MAIN);
    lv_obj_set_style_arc_color(sp, lv_color_hex(COL_TEXT2), LV_PART_INDICATOR);
    lv_obj_remove_flag(sp, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(sp, LV_ALIGN_LEFT_MID, sz.x + S(18), 0);
}

/* ---- Dialogues : demande de code, « Oublier » ----------------------------- */
static lv_obj_t *dialog;
static int dialog_pair;                  /* le dialogue est une demande de jumelage */
static char dialog_code[8], answered[8]; /* code affiché ; code déjà accepté ou refusé */

static void dialog_close(void)
{
    if (!dialog) return;
    lv_obj_delete_async(dialog);         /* peut venir d'un de ses boutons */
    dialog = NULL;
    dialog_pair = 0;
}

static lv_obj_t *dialog_new(const char *title, const char *text)
{
    dialog_close();
    lv_obj_t *p = dialog = lv_obj_create(lv_layer_top());
    lv_obj_set_size(p, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_radius(p, 0, 0);
    lv_obj_set_style_border_width(p, 0, 0);
    lv_obj_set_style_bg_color(p, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(p, theme->veil_opa, 0);
    lv_obj_set_style_text_color(p, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_pad_hor(p, S(40), 0);
    lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(p, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(p, S(30), 0);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(p, LV_OBJ_FLAG_CLICKABLE);              /* bloque l'écran dessous */

    lv_obj_t *l = lv_label_create(p);
    lv_label_set_text(l, LV_SYMBOL_BLUETOOTH);
    lv_obj_set_style_text_font(l, font[F_ICON_L], 0);
    lv_obj_set_style_text_color(l, lv_color_hex(COL_ACCENT), 0);
    l = lv_label_create(p);
    lv_label_set_text(l, title);
    lv_obj_set_width(l, LV_PCT(100));              /* un long nom passe à la ligne */
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(l, font[F_TITLE], 0);
    l = list_note(p, text);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    return p;
}

static void dialog_button(const char *text, uint32_t bg, uint32_t fg, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_button_create(dialog);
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
}

static void on_dialog_cancel(lv_event_t *e) { (void)e; dialog_close(); }

static void pair_answer(int yes)
{
    snprintf(answered, sizeof answered, "%s", dialog_code);
    zbt_cmd(yes ? "confirm yes" : "confirm no");
    dialog_close();
    refresh_soon();
}
static void on_pair_yes(lv_event_t *e) { (void)e; pair_answer(1); }
static void on_pair_no(lv_event_t *e) { (void)e; pair_answer(0); }

static void pair_dialog_open(void)
{
    char text[256];
    if (bt.pair == 1)
        snprintf(text, sizeof text, "«\u00a0%s\u00a0» souhaite se jumeler avec l'iPod. Vérifiez que "
                 "ce code s'affiche aussi sur l'appareil.", bt.pair_name);
    else
        snprintf(text, sizeof text, "Tapez ce code sur «\u00a0%s\u00a0», puis appuyez sur Entrée.",
                 bt.pair_name);
    dialog_new("Jumelage Bluetooth", text);
    dialog_pair = 1;
    snprintf(dialog_code, sizeof dialog_code, "%s", bt.code);
    lv_obj_t *l = lv_label_create(dialog);
    lv_label_set_text_fmt(l, "%.3s %.3s", bt.code, bt.code + 3);    /* « 482 913 » */
    lv_obj_set_style_text_font(l, font[F_LARGE], 0);
    lv_obj_set_style_text_letter_space(l, S(4), 0);
    if (bt.pair == 1) dialog_button("Jumeler", COL_ACCENT, 0xFFFFFF, on_pair_yes);
    dialog_button("Annuler", COL_PRESSED, COL_TEXT, on_pair_no);
}

/* ---- Écran d'un appareil jumelé ------------------------------------------- */
static struct btdev cur;                 /* l'appareil de cet écran */

static void on_dev_connect(lv_event_t *e)
{
    (void)e;
    int r = !strcmp(cur.state, "connected") ? zbt_cmd("disconnect %s", cur.addr)
                                             : zbt_cmd("connect %s", cur.addr);
    if (r) toast("Une connexion est déjà en cours");
    refresh_soon();
}

static void on_forget_yes(lv_event_t *e)
{
    (void)e;
    dialog_close();
    zbt_cmd("forget %s", cur.addr);
    if (lv_screen_active() == ui.dev) nav_pop();
    refresh_soon();
}

static void on_dev_forget(lv_event_t *e)
{
    (void)e;
    char title[96];
    snprintf(title, sizeof title, "Oublier «\u00a0%s\u00a0»\u00a0?", cur.name);
    dialog_new(title, "Il faudra le jumeler à nouveau pour l'utiliser avec l'iPod.");
    dialog_button("Oublier l'appareil", COL_RED, 0xFFFFFF, on_forget_yes);
    dialog_button("Annuler", COL_PRESSED, COL_TEXT, on_dialog_cancel);
}

static void device_build(lv_obj_t *c)
{
    int on = !strcmp(cur.state, "connected"), busy = !strcmp(cur.state, "connecting");
    list_section(c, "");
    lv_obj_t *r = list_row(c, on ? "Se déconnecter" : busy ? "Connexion…" : "Se connecter",
                           NULL, NULL, busy ? NULL : on_dev_connect, NULL);
    row_color(r, busy ? COL_TEXT2 : COL_ACCENT);

    list_section(c, "Informations");
    list_row(c, "État", NULL, state_label(cur.state), NULL, NULL);
    list_row(c, "Type", NULL, kind_label(cur.kind), NULL, NULL);
    list_row(c, "Adresse", NULL, cur.addr, NULL, NULL);
    if (on && (!strcmp(cur.kind, "headphones") || !strcmp(cur.kind, "speaker")))
        list_note(c, "La musique passe par cet appareil. Ses boutons lecture, "
                     "suivant et volume commandent l'iPod.");
    else if (on && strcmp(cur.kind, "phone") && strcmp(cur.kind, "computer"))
        list_note(c, "L'appareil fonctionne comme une manette, un clavier ou une souris "
                     "branchés sur l'iPod.");

    list_section(c, "");
    r = list_row(c, "Oublier cet appareil", NULL, NULL, on_dev_forget, NULL);
    row_color(r, COL_RED);
}

static void device_refresh(int force)
{
    static struct btdev all[MAX_DEVS];
    static char raw[3600];
    int n = devices_load(all, raw, sizeof raw), i = 0;
    while (i < n && strcmp(all[i].addr, ui.dev_addr)) i++;
    if (i == n || !is_mine(&all[i])) {                  /* oublié */
        if (lv_screen_active() == ui.dev && !force) nav_pop();
        return;
    }
    char sig[256];
    snprintf(sig, sizeof sig, "%s|%s|%s", all[i].state, all[i].kind, all[i].name);
    if (!force && (!strcmp(sig, ui.dev_sig) || touching())) return;
    snprintf(ui.dev_sig, sizeof ui.dev_sig, "%s", sig);
    cur = all[i];
    rebuild(ui.dev, device_build);
}

static void on_dev_deleted(lv_event_t *e)
{
    (void)e;
    ui.dev = NULL;
    if (!dialog_pair) dialog_close();           /* « Oublier ? » de cet écran */
}

static void device_open(const struct btdev *d)
{
    if (ui.dev) return;
    snprintf(ui.dev_addr, sizeof ui.dev_addr, "%s", d->addr);
    cur = *d;
    ui.dev = screen_new(d->name, "Bluetooth");
    lv_obj_add_event_cb(ui.dev, on_dev_deleted, LV_EVENT_DELETE, NULL);
    ui.dev_sig[0] = 0;
    device_refresh(1);
    nav_push(ui.dev);
}

/* ---- Écran Bluetooth ---------------------------------------------------------- */
static void on_power(lv_event_t *e)
{
    int on = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
    zbt_cmd(on ? "power on" : "power off");
    if (on) zbt_cmd("scan on");
    ui.ticks = 0;
    refresh_soon();
}

static void on_mine(lv_event_t *e)
{
    device_open(lv_event_get_user_data(e));
}

static void on_other(lv_event_t *e)
{
    struct btdev *d = lv_event_get_user_data(e);
    if (!strcmp(d->state, "pairing")) return;
    if (zbt_cmd("connect %s", d->addr)) toast("Une connexion est déjà en cours");
    refresh_soon();
}

static void list_build(lv_obj_t *c)
{
    list_section(c, "");
    lv_obj_t *row = list_row(c, "Bluetooth", NULL, NULL, NULL, NULL);
    if (!bt.ok || !bt.adapter) {
        row_switch(row, 0, NULL);
        list_note(c, !bt.ok ? "Le service Bluetooth ne répond pas."
                            : "Aucun adaptateur Bluetooth n'a été trouvé.");
        return;
    }
    row_switch(row, bt.powered, on_power);
    if (!bt.powered) {
        list_note(c, "Activez le Bluetooth pour écouter la musique avec un casque ou une "
                     "enceinte sans fil, ou pour jouer avec une manette.");
        return;
    }

    /* les jumelés par ordre alphabétique, les autres dans l'ordre où ils sont apparus */
    struct btdev *d = ui.shown, *all = ui.loaded;
    int n = 0, na = ui.nloaded;
    for (int i = 0; i < na; i++)
        if (is_mine(&all[i])) {
            int j = n++;
            while (j > 0 && text_cmp(d[j - 1].name, all[i].name) > 0) { d[j] = d[j - 1]; j--; }
            d[j] = all[i];
        }
    int nmine = n;
    for (int i = na - 1; i >= 0; i--)
        if (!is_mine(&all[i])) d[n++] = all[i];

    if (nmine) {
        list_section(c, "Mes appareils");
        for (int i = 0; i < nmine; i++)
            list_row(c, d[i].name, kind_label(d[i].kind), state_label(d[i].state), on_mine, &d[i]);
    }
    lv_obj_t *t = list_section(c, "Autres appareils");
    if (bt.scanning) section_spinner(t);
    for (int i = nmine; i < n; i++)
        list_row(c, d[i].name, kind_label(d[i].kind),
                 !strcmp(d[i].state, "pairing") ? state_label(d[i].state) : NULL, on_other, &d[i]);
    list_note(c, n > nmine ? "Touchez un appareil pour le jumeler. S'il n'apparaît pas, "
                             "mettez-le en mode jumelage (voir sa notice)."
                           : "Mettez le casque, l'enceinte ou la manette en mode jumelage "
                             "(voir sa notice) pour qu'il apparaisse ici.");
}

static void list_refresh(int force)
{
    char raw[3600], sig[4096];
    ui.nloaded = devices_load(ui.loaded, raw, sizeof raw);
    snprintf(sig, sizeof sig, "%d %d %d %d\n%s", bt.ok, bt.adapter, bt.powered, bt.scanning, raw);
    if (!force && (!strcmp(sig, ui.sig) || touching())) return;
    snprintf(ui.sig, sizeof ui.sig, "%s", sig);
    rebuild(ui.scr, list_build);
}

static void on_scr_deleted(lv_event_t *e)
{
    (void)e;
    ui.scr = NULL;
    if (bt.powered) zbt_cmd("scan off");       /* on ne cherche que sur cet écran */
}

void bt_open(void)
{
    if (ui.scr) return;
    ui.scr = screen_new("Bluetooth", "Réglages");
    lv_obj_add_event_cb(ui.scr, on_scr_deleted, LV_EVENT_DELETE, NULL);
    bt_poll();
    if (bt.powered) zbt_cmd("scan on");
    ui.ticks = 0;
    ui.sig[0] = 0;
    list_refresh(1);
    nav_push(ui.scr);
}

/* ---- Ligne des Réglages ------------------------------------------------------ */
static void settings_row_update(void)
{
    if (!settings_row) return;
    char b[48];
    snprintf(b, sizeof b, "%s  " LV_SYMBOL_RIGHT,
             !bt.ok || !bt.adapter ? "Indisponible" : bt.powered ? "Oui" : "Non");
    lv_obj_t *r = lv_obj_get_child(settings_row, lv_obj_get_child_count(settings_row) - 1);
    if (strcmp(lv_label_get_text(r), b)) lv_label_set_text(r, b);
}

static void on_settings_open(lv_event_t *e) { (void)e; bt_open(); }
static void on_settings_row_deleted(lv_event_t *e) { (void)e; settings_row = NULL; }

void bt_settings_row(lv_obj_t *c)
{
    bt_poll();
    settings_row = list_row(c, LV_SYMBOL_BLUETOOTH "   Bluetooth", NULL,
                            "Indisponible  " LV_SYMBOL_RIGHT, on_settings_open, NULL);
    lv_obj_add_event_cb(settings_row, on_settings_row_deleted, LV_EVENT_DELETE, NULL);
    settings_row_update();
}

/* ---- Chaque seconde ------------------------------------------------------------ */
static unsigned seen_seq;
static int seq_known;

static void refresh(void)
{
    /* message de zbt (connexion impossible…), une fois */
    if (bt.ok && seq_known && bt.seq != seen_seq && bt.msg[0]) toast(bt.msg);
    if (bt.ok) { seen_seq = bt.seq; seq_known = 1; }

    /* demande de code : par-dessus tout, jusqu'à la réponse */
    if (bt.pair && strcmp(answered, bt.code)) {
        if (!dialog_pair || strcmp(dialog_code, bt.code)) pair_dialog_open();
        lv_obj_move_foreground(dialog);           /* au-dessus de l'écran verrouillé */
    } else if (dialog_pair) {
        dialog_close();
    }
    if (!bt.pair) answered[0] = 0;

    if (ui.scr) {
        if (bt.powered && ++ui.ticks % 10 == 0) zbt_cmd("scan on");   /* 30 s de plus */
        list_refresh(0);
    }
    if (ui.dev) device_refresh(0);
    settings_row_update();
    statusbar_update();
}

static void bt_tick(lv_timer_t *t)
{
    (void)t;
    bt_poll();
    refresh();
}

void bt_init(void)
{
    bt_poll();
    if (bt.ok) { seen_seq = bt.seq; seq_known = 1; }  /* pas les messages d'avant */
    lv_timer_create(bt_tick, 1000, NULL);
}
