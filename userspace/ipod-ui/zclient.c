/*
 * ipod-ui : client des services zmusic (musique, /run/zmusic.sock) et zbt
 * (Bluetooth, /run/zbt.sock). Le protocole est celui des commandes zmusic
 * et zbt : une ligne envoyée, une réponse texte (voir userspace/zmusic/zmusic.c
 * et userspace/zbt/zbt.c).
 */
#define _GNU_SOURCE
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#include "ui.h"

#define ZMUSIC_SOCK IPOD_ROOT "/run/zmusic.sock"
#define ZBT_SOCK    IPOD_ROOT "/run/zbt.sock"
#ifndef SOCK_CLOEXEC                     /* macOS (simulateur) */
#define SOCK_CLOEXEC 0
#endif

struct song *songs;
int nsongs;
struct player player = { .index = -1, .volume = 80 };

static int sock_request(const char *path, const char *cmd, char **reply)
{
    *reply = NULL;
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s", path);
    if (s < 0) return -1;
    struct timeval tv = { 3, 0 };
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    if (connect(s, (void *)&a, sizeof a) ||
        write(s, cmd, strlen(cmd)) < 0 || write(s, "\n", 1) < 0) {
        close(s);
        return -1;
    }
    size_t cap = 8192, len = 0;
    char *b = malloc(cap);
    ssize_t r;
    while (b && (r = read(s, b + len, cap - len - 1)) > 0) {
        len += r;
        if (cap - len < 2048) b = realloc(b, cap *= 2);
    }
    close(s);
    if (!b) return -1;
    b[len] = 0;
    *reply = b;
    return 0;
}

int zm_request(const char *cmd, char **reply) { return sock_request(ZMUSIC_SOCK, cmd, reply); }
int zbt_request(const char *cmd, char **reply) { return sock_request(ZBT_SOCK, cmd, reply); }

/* 0 si le service a accepté la commande (sa réponse ne commence pas par
 * « err ») */
static int vcmd(int (*req)(const char *, char **), const char *fmt, va_list ap)
{
    char cmd[512], *reply;
    vsnprintf(cmd, sizeof cmd, fmt, ap);
    if (req(cmd, &reply)) return -1;
    int err = !strncmp(reply, "err", 3);
    free(reply);
    return err ? -1 : 0;
}

int zm_cmd(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vcmd(zm_request, fmt, ap);
    va_end(ap);
    return r;
}

int zbt_cmd(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vcmd(zbt_request, fmt, ap);
    va_end(ap);
    return r;
}

/* ---- Bibliothèque ------------------------------------------------------- */
void library_load(void)
{
    for (int i = 0; i < nsongs; i++) {
        free(songs[i].artist);
        free(songs[i].album);
        free(songs[i].title);
    }
    free(songs);
    songs = NULL;
    nsongs = 0;

    char *reply, *save, *line;
    if (zm_request("list", &reply)) return;
    int cap = 0;
    for (line = strtok_r(reply, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        /* idx \t artiste \t album \t piste \t titre \t chemin */
        char *f[6];
        int n = 0;
        for (char *p = line; n < 6; n++) {
            f[n] = p;
            char *t = strchr(p, '\t');
            if (!t) { n++; break; }
            *t = 0;
            p = t + 1;
        }
        if (n < 5) continue;
        if (nsongs == cap) {
            cap = cap ? cap * 2 : 128;
            songs = realloc(songs, cap * sizeof *songs);
        }
        struct song *s = &songs[nsongs++];
        s->idx = atoi(f[0]);
        s->artist = strdup(f[1]);
        s->album = strdup(f[2]);
        s->trackno = atoi(f[3]);
        s->title = strdup(f[4]);
    }
    free(reply);
}

/* ---- État du lecteur ---------------------------------------------------- */
/* Valeur de « clé=valeur » dans une réponse ("" si absente) */
void reply_field(const char *reply, const char *key, char *out, size_t n)
{
    size_t kl = strlen(key);
    out[0] = 0;
    for (const char *p = reply; p && *p;) {
        if (!strncmp(p, key, kl) && p[kl] == '=') {
            const char *v = p + kl + 1, *e = strchr(v, '\n');
            snprintf(out, n, "%.*s", e ? (int)(e - v) : (int)strlen(v), v);
            return;
        }
        p = strchr(p, '\n');
        if (p) p++;
    }
}

void player_poll(void)
{
    char *reply, v[160];
    if (zm_request("status", &reply)) {
        player.state = 0;
        player.index = -1;
        return;
    }
    reply_field(reply, "state", v, sizeof v);
    player.state = !strcmp(v, "playing") ? 1 : !strcmp(v, "paused") ? 2 : 0;
    reply_field(reply, "index", v, sizeof v);
    player.index = v[0] ? atoi(v) : -1;
    reply_field(reply, "title", player.title, sizeof player.title);
    reply_field(reply, "artist", player.artist, sizeof player.artist);
    reply_field(reply, "album", player.album, sizeof player.album);
    reply_field(reply, "elapsed", v, sizeof v);
    player.elapsed = atof(v);
    reply_field(reply, "duration", v, sizeof v);
    player.duration = atof(v);
    reply_field(reply, "volume", v, sizeof v);
    player.volume = atoi(v);
    reply_field(reply, "shuffle", v, sizeof v);
    player.shuffle = atoi(v);
    reply_field(reply, "repeat", v, sizeof v);
    player.repeat = atoi(v);
    reply_field(reply, "tracks", v, sizeof v);
    player.tracks = atoi(v);
    free(reply);
}

/* Joue une liste de morceaux (numéros de bibliothèque) à partir de pos. */
void play_list(const int *idx, int n, int pos)
{
    if (n <= 0) return;
    if (n == nsongs) {                       /* toute la bibliothèque, dans l'ordre */
        int same = 1;
        for (int i = 0; i < n && same; i++) same = idx[i] == songs[i].idx;
        if (same) {
            zm_cmd("queue all");
            zm_cmd("play %d", pos);
            player_poll();
            return;
        }
    }
    size_t cap = 16 + n * 8, len;
    char *cmd = malloc(cap), *reply;
    len = snprintf(cmd, cap, "queue");
    for (int i = 0; i < n && len + 12 < cap; i++)
        len += snprintf(cmd + len, cap - len, " %d", idx[i]);
    if (!zm_request(cmd, &reply)) free(reply);
    free(cmd);
    zm_cmd("play %d", pos);
    player_poll();
}

/* ---- Tri « humain » : sans casse ni accents (É = e) --------------------- */
static int fold(const unsigned char **p)
{
    static const char map[65] =
        "aaaaaaaceeeeiiiidnooooo*ouuuuyts"
        "aaaaaaaceeeeiiiidnooooo/ouuuuyty";
    unsigned c = *(*p)++;
    if (c == 0xC3 && **p >= 0x80 && **p < 0xC0) return map[*(*p)++ - 0x80];
    if (c == 0xC5 && (**p == 0x92 || **p == 0x93)) { (*p)++; return 'o'; }
    if (c >= 'A' && c <= 'Z') return (int)c + 32;
    return (int)c;
}

int text_cmp(const char *a, const char *b)
{
    const unsigned char *x = (const unsigned char *)a, *y = (const unsigned char *)b;
    while (*x && *y) {
        int c = fold(&x) - fold(&y);
        if (c) return c;
    }
    return *x - *y;
}
