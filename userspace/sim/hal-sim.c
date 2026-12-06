/*
 * ipod-ui dans le simulateur : couche matérielle sur ordinateur (SDL3),
 * à la place de hal-linux.c. Le reste de l'interface est le code de l'iPod.
 *
 * L'écran de l'iPod est une fenêtre (un pixel de l'iPod = un pixel d'un écran
 * Retina), le doigt est la souris, les boutons sont des touches du clavier :
 *   Échap ou H     bouton principal (2 appuis rapides : En écoute)
 *   P              marche/veille (maintenu 2 s : éteindre)
 *   flèches ↑ ↓    volume
 *   espace         lecture/pause ; flèches ← → : morceau précédent/suivant
 *   C              capture d'écran (dossier captures/)
 * La molette, ou deux doigts sur le trackpad, font défiler les listes.
 *
 * Avec --stdin, le simulateur lit aussi des commandes sur l'entrée standard,
 * une par ligne, pour les tests automatiques (coordonnées en pixels de l'iPod) :
 *   tap X Y            toucher l'écran
 *   press X Y | move X Y | release     glisser le doigt
 *   wheel X Y DY       molette (DY > 0 : le contenu descend)
 *   key NOM [MS]       bouton home|power|volup|voldown|play|next|prev,
 *                      maintenu MS millisecondes (80 par défaut)
 *   wait MS            attendre avant la commande suivante
 *   shot FICHIER.png   capture d'écran
 *   quit               quitter
 *
 * Variables d'environnement : IPOD_W et IPOD_H (taille de l'écran, 640x1136
 * par défaut, comme sous QEMU) et IPOD_BATTERIE (niveau simulé, 80 par défaut).
 */
#define _GNU_SOURCE
#include <SDL3/SDL.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "ui.h"

static int W = 640, H = 1136;          /* écran de l'iPod, en pixels */
static SDL_Window *win;
static SDL_Renderer *ren;              /* NULL sans affichage : tout marche, sans fenêtre */
static SDL_Texture *tex;
static uint32_t *fb;                   /* image de l'écran (XRGB8888), rendue par LVGL */
static lv_indev_t *pointer;
static int touch_on = 1;
static int brightness = 80;            /* rétroéclairage simulé, en % */
static int scripted;                   /* --stdin : piloté par un test */

/* ---- Écran ---------------------------------------------------------------- */
static void present(void)
{
    if (!ren) return;
    /* rétroéclairage : assombrir l'image, sans jamais l'éteindre (sauf veille) */
    Uint8 m = brightness <= 0 ? 0 : (Uint8)(64 + brightness * 191 / 100);
    SDL_SetTextureColorMod(tex, m, m, m);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    SDL_RenderTexture(ren, tex, NULL, NULL);
    SDL_RenderPresent(ren);
}

static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    (void)px;
    if (tex) {                         /* recopier la zone redessinée */
        SDL_Rect r = { a->x1, a->y1, a->x2 - a->x1 + 1, a->y2 - a->y1 + 1 };
        SDL_UpdateTexture(tex, &r, fb + a->y1 * W + a->x1, W * 4);
        if (lv_display_flush_is_last(d)) present();
    }
    lv_display_flush_ready(d);
}

/* Taille de départ de la fenêtre : l'écran de l'iPod pixel pour pixel sur un
 * écran Retina (320x568 points), réduit si l'écran de l'ordinateur est trop
 * petit. La fenêtre se redimensionne ensuite à la souris, proportions gardées. */
static void window_fit(void)
{
    float density = SDL_GetWindowPixelDensity(win);
    if (density < 1) density = 1;
    int w = (int)(W / density), h = (int)(H / density);
    SDL_Rect r;
    if (SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(win), &r) && h > r.h - 60) {
        h = r.h - 60;
        w = h * W / H;
    }
    SDL_SetWindowSize(win, w, h);
    SDL_SetWindowMinimumSize(win, W / 4, H / 4);
    SDL_SetWindowAspectRatio(win, (float)W / H, (float)W / H);
    SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
}

/* ---- Doigt : la souris ---------------------------------------------------- */
static int ptr_x, ptr_y, ptr_down;
static int ptr_latched;                /* appui pas encore vu par LVGL (clic très court) */

static void pointer_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    data->point.x = ptr_x;
    data->point.y = ptr_y;
    data->state = ptr_down || ptr_latched ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    ptr_latched = 0;
}

static void pointer_at(float x, float y)
{
    ptr_x = x < 0 ? 0 : x >= W ? W - 1 : (int)x;
    ptr_y = y < 0 ? 0 : y >= H ? H - 1 : (int)y;
}

static void pointer_press(int down)
{
    ptr_down = down;
    if (down) ptr_latched = 1;
}

void hal_touch_enable(int on)
{
    touch_on = on;
    if (pointer) lv_indev_enable(pointer, on);
}

/* Molette ou trackpad : faire défiler la liste sous le pointeur, comme un
 * glissement du doigt (dy > 0 : le contenu descend). */
static void wheel(float x, float y, int dy)
{
    if (!touch_on || !dy) return;
    pointer_at(x, y);
    lv_point_t p = { ptr_x, ptr_y };
    lv_obj_t *o = NULL;
    if (lv_obj_get_child_count(lv_layer_top()))        /* menu par-dessus l'écran */
        o = lv_indev_search_obj(lv_layer_top(), &p);
    if (!o) o = lv_indev_search_obj(lv_screen_active(), &p);
    for (; o; o = lv_obj_get_parent(o))
        if (lv_obj_has_flag(o, LV_OBJ_FLAG_SCROLLABLE) &&
            (lv_obj_get_scroll_top(o) > 0 || lv_obj_get_scroll_bottom(o) > 0))
            break;
    if (o) {
        lv_obj_scroll_by_bounded(o, 0, dy, LV_ANIM_OFF);
        lv_display_trigger_activity(NULL);
    }
}

/* ---- Capture d'écran ------------------------------------------------------- */
static void screenshot(const char *path)
{
    char name[64], cwd[512] = "";
    if (!path || !*path) {
        time_t t = time(NULL);
        mkdir("captures", 0755);
        strftime(name, sizeof name, "captures/ipodOS-%Y%m%d-%H%M%S.png", localtime(&t));
        path = name;
    }
    SDL_Surface *s = SDL_CreateSurfaceFrom(W, H, SDL_PIXELFORMAT_XRGB8888, fb, W * 4);
    int ok = s && SDL_SavePNG(s, path);
    SDL_DestroySurface(s);
    if (!getcwd(cwd, sizeof cwd)) cwd[0] = 0;
    if (ok) fprintf(stderr, "ipod-ui : capture %s%s%s\n", path[0] == '/' ? "" : cwd,
                    path[0] == '/' ? "" : "/", path);
    else fprintf(stderr, "ipod-ui : capture impossible (%s)\n", SDL_GetError());
}

/* ---- Boutons : le clavier -------------------------------------------------- */
static int key_of(SDL_Keycode k, enum hw_key *out)
{
    switch (k) {
    case SDLK_ESCAPE: case SDLK_H: *out = HK_HOME; return 1;
    case SDLK_P:                   *out = HK_POWER; return 1;
    case SDLK_UP:                  *out = HK_VOLUP; return 1;
    case SDLK_DOWN:                *out = HK_VOLDOWN; return 1;
    case SDLK_SPACE:               *out = HK_PLAYPAUSE; return 1;
    case SDLK_RIGHT:               *out = HK_NEXT; return 1;
    case SDLK_LEFT:                *out = HK_PREV; return 1;
    default:                       return 0;
    }
}

static void on_key(const SDL_KeyboardEvent *e)
{
    enum hw_key k;
    if (e->mod & SDL_KMOD_GUI) {                       /* raccourcis du Mac */
        if (e->down && (e->key == SDLK_Q || e->key == SDLK_W)) exit(0);
        return;
    }
    if (e->down && !e->repeat && e->key == SDLK_C) { screenshot(NULL); return; }
    if (key_of(e->key, &k)) hw_key(k, !e->down ? 0 : e->repeat ? 2 : 1);
}

/* ---- Commandes sur l'entrée standard (--stdin, pour les tests) ------------ */
static char ctl_buf[16384];
static size_t ctl_len;
static int ctl_eof;
static uint32_t ctl_wait_until, tap_release_at, key_release_at;
static enum hw_key key_held;

static int key_named(const char *s, enum hw_key *k)
{
    static const char *const names[] = { "home", "power", "volup", "voldown", "play", "next", "prev" };
    for (int i = 0; i < 7; i++)
        if (!strcmp(s, names[i])) { *k = (enum hw_key)i; return 1; }
    return 0;
}

static void ctl_exec(char *line, uint32_t now)
{
    char cmd[16] = "", arg[32] = "";
    int a = 0, b = 0, c = 0;
    enum hw_key k;
    if (sscanf(line, "%15s", cmd) != 1) return;
    char *rest = line + strspn(line, " \t") + strlen(cmd);
    rest += strspn(rest, " \t");
    if (!strcmp(cmd, "tap") && sscanf(rest, "%d %d", &a, &b) == 2) {
        pointer_at(a, b);
        pointer_press(1);
        tap_release_at = now + 80;
    } else if (!strcmp(cmd, "press") && sscanf(rest, "%d %d", &a, &b) == 2) {
        pointer_at(a, b);
        pointer_press(1);
    } else if (!strcmp(cmd, "move") && sscanf(rest, "%d %d", &a, &b) == 2) {
        pointer_at(a, b);
    } else if (!strcmp(cmd, "release")) {
        pointer_press(0);
    } else if (!strcmp(cmd, "wheel") && sscanf(rest, "%d %d %d", &a, &b, &c) == 3) {
        wheel(a, b, c);
    } else if (!strcmp(cmd, "key") && sscanf(rest, "%31s %d", arg, &a) >= 1 && key_named(arg, &k)) {
        hw_key(k, 1);
        key_held = k;
        key_release_at = now + (a > 0 ? a : 80);
    } else if (!strcmp(cmd, "wait") && sscanf(rest, "%d", &a) == 1) {
        ctl_wait_until = now + a;
    } else if (!strcmp(cmd, "shot")) {
        rest[strcspn(rest, "\r\n")] = 0;
        screenshot(rest);
    } else if (!strcmp(cmd, "quit")) {
        exit(0);
    } else {
        fprintf(stderr, "ipod-ui : commande inconnue : %s\n", line);
    }
}

static void ctl_poll(void)
{
    uint32_t now = lv_tick_get();
    if (tap_release_at && now >= tap_release_at) { tap_release_at = 0; pointer_press(0); }
    if (key_release_at && now >= key_release_at) { key_release_at = 0; hw_key(key_held, 0); }
    if (!ctl_eof && ctl_len < sizeof ctl_buf - 1) {
        ssize_t r = read(0, ctl_buf + ctl_len, sizeof ctl_buf - 1 - ctl_len);
        if (r > 0) ctl_len += r;
        else if (r == 0) ctl_eof = 1;
    }
    /* une commande à la fois ; un toucher ou un bouton se termine avant la suite */
    while (now >= ctl_wait_until && !tap_release_at && !key_release_at) {
        char *nl = memchr(ctl_buf, '\n', ctl_len);
        if (!nl) break;
        *nl = 0;
        ctl_exec(ctl_buf, now);
        size_t used = nl + 1 - ctl_buf;
        memmove(ctl_buf, nl + 1, ctl_len - used);
        ctl_len -= used;
    }
}

/* ---- Boucle d'événements --------------------------------------------------- */
static void events_timer(lv_timer_t *t)
{
    (void)t;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (ren) SDL_ConvertEventToRenderCoordinates(ren, &e);   /* -> pixels de l'iPod */
        switch (e.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            exit(0);
        case SDL_EVENT_WINDOW_EXPOSED:
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            present();
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (e.button.button == SDL_BUTTON_LEFT) {
                pointer_at(e.button.x, e.button.y);
                pointer_press(e.button.down);
            }
            break;
        case SDL_EVENT_MOUSE_MOTION:
            pointer_at(e.motion.x, e.motion.y);
            break;
        case SDL_EVENT_MOUSE_WHEEL: {
            /* même vitesse que le doigt : 10 points par cran, convertis en pixels de l'iPod */
            int ww = 0;
            SDL_GetWindowSize(win, &ww, NULL);
            float k = ww > 0 ? 10.0f * W / ww : 20.0f;
            wheel(e.wheel.mouse_x, e.wheel.mouse_y, (int)(e.wheel.y * k));
            break;
        }
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            on_key(&e.key);
            break;
        default:
            break;
        }
    }
    if (scripted) ctl_poll();
}

/* ---- Démarrage ---------------------------------------------------------------- */
lv_display_t *hal_init(int argc, char **argv)
{
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--stdin")) scripted = 1;
    const char *v;
    if ((v = getenv("IPOD_W")) && atoi(v) >= 240) W = atoi(v);
    if ((v = getenv("IPOD_H")) && atoi(v) >= 320) H = atoi(v);

    SDL_SetHint(SDL_HINT_APP_NAME, "ipodOS");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "ipod-ui : SDL : %s\n", SDL_GetError());
        return NULL;
    }
    atexit(SDL_Quit);
    win = SDL_CreateWindow("ipodOS", W / 2, H / 2,
                           SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!win) {
        fprintf(stderr, "ipod-ui : fenêtre impossible (%s)\n", SDL_GetError());
        return NULL;
    }
    window_fit();
    ren = SDL_CreateRenderer(win, NULL);
    if (ren) {
        SDL_SetRenderLogicalPresentation(ren, W, H, SDL_LOGICAL_PRESENTATION_LETTERBOX);
        tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, W, H);
        if (tex) SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
    }
    if (!tex) fprintf(stderr, "ipod-ui : pas de rendu à l'écran (%s)\n", SDL_GetError());
    SDL_ShowWindow(win);

    fb = calloc((size_t)W * H, 4);
    if (!fb) return NULL;
    lv_display_t *disp = lv_display_create(W, H);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_XRGB8888);
    lv_display_set_buffers(disp, fb, NULL, (uint32_t)W * H * 4, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(disp, flush_cb);

    pointer = lv_indev_create();
    lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(pointer, pointer_read);

    if (scripted) fcntl(0, F_SETFL, fcntl(0, F_GETFL) | O_NONBLOCK);
    lv_timer_create(events_timer, 5, NULL);

    int ww = 0, wh = 0;
    SDL_GetWindowSize(win, &ww, &wh);
    fprintf(stderr, "ipod-ui : écran %dx%d, fenêtre %dx%d points (densité %.1f)\n",
            W, H, ww, wh, SDL_GetWindowPixelDensity(win));
    return disp;
}

/* ---- Rétroéclairage, batterie, système (simulés) ---------------------------- */
int hal_brightness_get(void) { return brightness; }

void hal_brightness_set(int pct)
{
    brightness = pct < 0 ? 0 : pct > 100 ? 100 : pct;
    present();
}

int hal_battery(int *charging)
{
    const char *v = getenv("IPOD_BATTERIE");
    if (charging) *charging = 0;
    return v && *v ? atoi(v) : 80;
}

const char *hal_model(void)
{
#ifdef __APPLE__
    return "Simulateur (Mac)";
#else
    return "Simulateur (ordinateur)";
#endif
}

int hal_poweroff(void)
{
    fprintf(stderr, "ipod-ui : extinction, fin du simulateur\n");
    exit(0);
}

/* Mode disque : sur l'ordinateur, la musique de l'iPod simulé est un dossier
 * (out/sim/musique, ou celui de MUSIQUE=). On l'ouvre pour y copier des
 * morceaux ; « Terminer » relit ensuite la bibliothèque. */
int hal_diskmode(int on, char *msg, size_t n)
{
    if (n) msg[0] = 0;
    if (on && !scripted) {
#ifdef __APPLE__
        int r = system("open media/ipod/Musique/");
#else
        int r = system("xdg-open media/ipod/Musique/ >/dev/null 2>&1 &");
#endif
        (void)r;
    }
    return 0;
}
