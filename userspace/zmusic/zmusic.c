/*
 * zmusic — lecteur de musique d'ipodOS.
 *
 *   zmusic daemon          service de lecture (lancé au démarrage)
 *   zmusic COMMANDE ...    pilote le service (voir zmusic --help)
 *
 * Le service joue la musique en arrière-plan : elle continue quand on change
 * d'écran ou d'application, comme sur un iPod. Il lit les fichiers de
 * /media/ipod/Musique (MP3, FLAC, WAV, OGG) et se pilote par un socket Unix
 * avec un protocole texte d'une ligne (le même pour la commande et pour
 * l'interface graphique).
 *
 * Le son va au haut-parleur (ALSA), ou au casque Bluetooth quand il y en a
 * un (service zbt). Si le casque se déconnecte, la lecture se met en pause,
 * comme sur l'iPhone quand on débranche ses écouteurs.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>

#include "zmusic.h"

#ifndef SOCK_CLOEXEC                /* macOS (simulateur) */
#define SOCK_CLOEXEC 0
#define accept4(s, addr, len, flags) accept(s, addr, len)
#endif
#ifndef MSG_NOSIGNAL                /* macOS : SIGPIPE est déjà ignoré */
#define MSG_NOSIGNAL 0
#endif
#ifdef IPOD_SIM                     /* simulateur : messages aussi dans le terminal */
#define LOG_OPTIONS LOG_PERROR
#else
#define LOG_OPTIONS 0
#endif

/* ---- Bibliothèque ------------------------------------------------------- */

static struct track *lib;
static int nlib, caplib;

static void add_file(const char *path)
{
    if (audio_format(path) < 0) return;
    if (nlib == caplib) {
        caplib = caplib ? caplib * 2 : 256;
        lib = realloc(lib, caplib * sizeof *lib);
        if (!lib) exit(1);
    }
    struct track *t = &lib[nlib];
    memset(t, 0, sizeof *t);
    snprintf(t->path, sizeof t->path, "%s", path);
    read_tags(path, t);

    /* valeurs par défaut tirées du nom de fichier et des dossiers :
     * Musique/Artiste/Album/01 Titre.mp3 */
    const char *rel = path + strlen(ZMUSIC_ROOT);
    while (*rel == '/') rel++;
    char parts[3][128] = { "", "", "" };
    int np = 0;
    for (const char *s = rel; *s && np < 3;) {
        const char *e = strchr(s, '/');
        if (!e) break;
        snprintf(parts[np++], sizeof parts[0], "%.*s", (int)(e - s), s);
        s = e + 1;
    }
    if (!t->title[0]) {
        const char *b = strrchr(path, '/');
        b = b ? b + 1 : path;
        const char *dot = strrchr(b, '.');
        int len = dot ? (int)(dot - b) : (int)strlen(b);
        if (!t->trackno && b[0] >= '0' && b[0] <= '9') {      /* "01 Titre" */
            t->trackno = atoi(b);
            while (len && *b >= '0' && *b <= '9') { b++; len--; }
            while (len && (*b == ' ' || *b == '-' || *b == '.' || *b == '_')) { b++; len--; }
        }
        snprintf(t->title, sizeof t->title, "%.*s", len, b);
    }
    if (!t->artist[0]) snprintf(t->artist, sizeof t->artist, "%s", np >= 2 ? parts[0] : "Artiste inconnu");
    if (!t->album[0]) snprintf(t->album, sizeof t->album, "%s", np >= 2 ? parts[1] : np == 1 ? parts[0] : "Album inconnu");
    nlib++;
}

static void scan_dir(const char *dir, int depth)
{
    DIR *d = opendir(dir);
    if (!d || depth > 8) { if (d) closedir(d); return; }
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;          /* fichiers cachés, ._ de macOS */
        char p[512];
        if (snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= (int)sizeof p) continue;
        struct stat st;
        if (stat(p, &st)) continue;
        if (S_ISDIR(st.st_mode)) scan_dir(p, depth + 1);
        else if (S_ISREG(st.st_mode)) add_file(p);
    }
    closedir(d);
}

/* Lettre de base d'un caractère UTF-8 latin (É -> e) pour trier comme un humain. */
static int fold(const unsigned char **p)
{
    static const char map[65] =       /* U+00C0..U+00FF */
        "aaaaaaaceeeeiiiidnooooo*ouuuuyts"
        "aaaaaaaceeeeiiiidnooooo/ouuuuyty";
    unsigned c = *(*p)++;
    if (c == 0xC3 && **p >= 0x80 && **p < 0xC0)
        return map[*(*p)++ - 0x80];
    if (c == 0xC5 && (**p == 0x92 || **p == 0x93)) { (*p)++; return 'o'; }  /* Œ œ */
    if (c >= 'A' && c <= 'Z') return (int)c + 32;
    return (int)c;
}

static int text_cmp(const char *a, const char *b)
{
    const unsigned char *x = (const unsigned char *)a, *y = (const unsigned char *)b;
    while (*x && *y) {
        int c = fold(&x) - fold(&y);
        if (c) return c;
    }
    return *x - *y;
}

static int track_cmp(const void *a, const void *b)
{
    const struct track *x = a, *y = b;
    int c = text_cmp(x->artist, y->artist);
    if (!c) c = text_cmp(x->album, y->album);
    if (!c) c = x->trackno - y->trackno;
    if (!c) c = text_cmp(x->title, y->title);
    return c;
}

/* ---- État de lecture (protégé par mu) ----------------------------------- */

enum { STOPPED, PLAYING, PAUSED };
static const char *state_name[] = { "stopped", "playing", "paused" };

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;

static int state = STOPPED;
static int *queue, nqueue;          /* indices dans lib */
static int qpos = -1;               /* position dans la file */
static unsigned gen;                /* incrémenté à chaque changement de morceau */
static long seek_to = -1;           /* secondes demandées, -1 = rien */
static int volume = 80;             /* 0..100 */
static int shuffle, repeat;         /* repeat : 0 non, 1 tout, 2 un */
static double elapsed, duration;    /* secondes */

static void set_queue_all(void)
{
    free(queue);
    queue = malloc((nlib ? nlib : 1) * sizeof *queue);
    for (int i = 0; i < nlib; i++) queue[i] = i;
    nqueue = nlib;
}

static void save_state(void)
{
    FILE *f;
    mkdir(ZMUSIC_DATA, 0755);
    if (!(f = fopen(ZMUSIC_STATE ".tmp", "w"))) return;
    fprintf(f, "volume=%d\nshuffle=%d\nrepeat=%d\n", volume, shuffle, repeat);
    fclose(f);
    rename(ZMUSIC_STATE ".tmp", ZMUSIC_STATE);
}

static void load_state(void)
{
    FILE *f = fopen(ZMUSIC_STATE, "r");
    char l[64];
    if (!f) return;
    while (fgets(l, sizeof l, f)) {
        sscanf(l, "volume=%d", &volume);
        sscanf(l, "shuffle=%d", &shuffle);
        sscanf(l, "repeat=%d", &repeat);
    }
    fclose(f);
    if (volume < 0 || volume > 100) volume = 80;
}

/* Morceau suivant selon répétition/aléatoire ; -1 = fin de la file. */
static int next_pos(int user)
{
    if (!nqueue) return -1;
    if (repeat == 2 && !user) return qpos;
    if (shuffle && nqueue > 1) {
        int p;
        do p = rand() % nqueue; while (p == qpos);
        return p;
    }
    if (qpos + 1 < nqueue) return qpos + 1;
    return (repeat == 1 || user) ? 0 : -1;
}

/* ---- Sortie : casque Bluetooth ou haut-parleur -------------------------- */
static struct pcm *pcm;             /* haut-parleur */
static int bt = -1;                 /* casque : socket vers zbt */
static int reopen_out;              /* un casque vient d'arriver : changer de sortie */

/* zbt répond « rate=N » s'il a un casque prêt (N : fréquence du flux), et
 * « none » sinon */
static int bt_open(unsigned *rate)
{
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    strcpy(a.sun_path, ZBT_AUDIO_SOCK);
    if (s < 0) return -1;
    struct timeval tv = { 1, 0 };
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    char l[32] = "";
    int n = 0;
    if (connect(s, (void *)&a, sizeof a) == 0)
        while (n < (int)sizeof l - 1 && read(s, l + n, 1) == 1 && l[n] != '\n') n++;
    l[n] = 0;
    unsigned r;
    if (sscanf(l, "rate=%u", &r) != 1 || !r) { close(s); return -1; }
    int sz = 8192;                  /* peu d'avance : la pause reste immédiate */
    setsockopt(s, SOL_SOCKET, SO_SNDBUF, &sz, sizeof sz);
    *rate = r;
    return s;
}

static int out_ready(void) { return pcm || bt >= 0; }

static int out_open(unsigned *rate)
{
    if ((bt = bt_open(rate)) >= 0) {
        syslog(LOG_INFO, "sortie : casque Bluetooth (%u Hz)", *rate);
        return 0;
    }
    return (pcm = pcm_open(rate)) ? 0 : -1;
}

static void out_stop(void) { if (pcm) pcm_stop(pcm); }

static void out_close(void)
{
    if (pcm) { pcm_close(pcm); pcm = NULL; }
    if (bt >= 0) { close(bt); bt = -1; }
}

/* -1 : erreur ; -2 : le casque est parti */
static int out_write(const short *buf, unsigned long frames)
{
    if (bt < 0) return pcm_write(pcm, buf, frames);
    const char *p = (const char *)buf;
    size_t left = frames * 4;
    while (left) {
        ssize_t n = send(bt, p, left, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -2;
        p += n;
        left -= (size_t)n;
    }
    return 0;
}

/* ---- Fil de lecture ----------------------------------------------------- */

static void *player(void *arg)
{
    (void)arg;
    struct decoder *dec = NULL;
    struct dec_info di = { 0 };
    unsigned out_rate = 0;
    unsigned cur_gen = 0;
    unsigned long done = 0;          /* trames décodées du morceau en cours */
    static short in[4096 * 8], st[4096 * 2], out[4096 * 2 * 7];
    unsigned long step = 0, t = 0;   /* rééchantillonnage linéaire (16.16) */
    short prev[2] = { 0, 0 };

    for (;;) {
        pthread_mutex_lock(&mu);
        if (reopen_out) { reopen_out = 0; out_close(); }  /* casque arrivé */
        while (state != PLAYING) {
            if (out_ready()) {       /* pause/arrêt : couper le son tout de suite */
                out_stop();
                if (state == STOPPED) out_close();
            }
            if (state == STOPPED && dec) { dec_close(dec); dec = NULL; cur_gen = 0; }
            pthread_cond_wait(&cv, &mu);
        }
        if (cur_gen != gen || !dec) {
            cur_gen = gen;
            if (dec) dec_close(dec);
            dec = NULL;
            if (qpos >= 0 && qpos < nqueue)
                dec = dec_open(lib[queue[qpos]].path, &di);
            if (!dec) {
                syslog(LOG_WARNING, "lecture impossible : %s",
                       qpos >= 0 && qpos < nqueue ? lib[queue[qpos]].path : "?");
                int np = next_pos(0);
                if (np < 0 || np == qpos) state = STOPPED;
                else { qpos = np; gen++; }
                pthread_mutex_unlock(&mu);
                continue;
            }
            done = 0;
            elapsed = 0;
            duration = di.frames ? (double)di.frames / di.rate : 0;
            out_stop();
            if (out_ready() && out_rate != (unsigned)di.rate) out_close();
            step = 0;
        }
        if (!out_ready()) {          /* premier morceau, ou sortie changée */
            out_rate = di.rate;
            if (out_open(&out_rate)) {
                syslog(LOG_ERR, "aucune sortie audio");
                state = STOPPED;
                pthread_mutex_unlock(&mu);
                continue;
            }
            step = 0;
        }
        if (!step) {                 /* rééchantillonnage vers la sortie */
            step = ((unsigned long long)di.rate << 16) / out_rate;
            t = 0;
            prev[0] = prev[1] = 0;
        }
        if (seek_to >= 0) {
            unsigned long f = (unsigned long)seek_to * di.rate;
            if (di.frames && f >= di.frames) f = di.frames - 1;
            if (dec_seek(dec, f, di.channels) == 0) done = f;
            seek_to = -1;
            out_stop();
        }
        int vol = volume;
        pthread_mutex_unlock(&mu);

        /* décoder un bloc */
        long n = dec_read(dec, in, 4096, di.channels);
        if (n <= 0) {                                    /* fin du morceau */
            pthread_mutex_lock(&mu);
            if (cur_gen == gen) {
                int np = next_pos(0);
                if (np < 0) { state = STOPPED; qpos = 0; }
                else qpos = np;
                gen++;
            }
            pthread_mutex_unlock(&mu);
            continue;
        }
        done += n;

        /* stéréo + volume (courbe quadratique, plus naturelle à l'oreille) */
        int g = vol * vol * 65536 / 10000;
        for (long i = 0; i < n; i++) {
            int l = in[i * di.channels];
            int r = di.channels > 1 ? in[i * di.channels + 1] : l;
            st[i * 2] = (short)((l * g) >> 16);
            st[i * 2 + 1] = (short)((r * g) >> 16);
        }

        /* rééchantillonnage si la carte n'accepte pas la fréquence du fichier */
        const short *o = st;
        long on = n;
        if (step != 1u << 16) {
            on = 0;
            while (t < (unsigned long)n << 16 && on < (long)(sizeof out / sizeof out[0] / 2)) {
                long i = t >> 16;
                int f = t & 0xffff;
                for (int c = 0; c < 2; c++) {
                    int a = i ? st[(i - 1) * 2 + c] : prev[c];
                    int b = st[i * 2 + c];
                    out[on * 2 + c] = (short)(a + (((b - a) * f) >> 16));
                }
                on++;
                t += step;
            }
            t -= (unsigned long)n << 16;
            prev[0] = st[(n - 1) * 2];
            prev[1] = st[(n - 1) * 2 + 1];
            o = out;
        }
        int w = out_write(o, on);
        if (w == -2) {               /* casque déconnecté : pause, comme l'iPhone */
            syslog(LOG_INFO, "casque Bluetooth parti : pause");
            out_close();
            pthread_mutex_lock(&mu);
            if (state == PLAYING) state = PAUSED;
            pthread_mutex_unlock(&mu);
            continue;
        }
        if (w < 0) {
            syslog(LOG_ERR, "erreur d'écriture audio");
            pthread_mutex_lock(&mu);
            state = STOPPED;
            pthread_mutex_unlock(&mu);
            continue;
        }
        pthread_mutex_lock(&mu);
        if (cur_gen == gen) elapsed = (double)done / di.rate;
        pthread_mutex_unlock(&mu);
    }
    return NULL;
}

/* ---- Commandes ---------------------------------------------------------- */

static void out(FILE *f, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
}

static void do_scan(void)
{
    /* appelé avec mu verrouillé, lecture arrêtée */
    nlib = 0;
    scan_dir(ZMUSIC_ROOT, 0);
    qsort(lib, nlib, sizeof *lib, track_cmp);
    set_queue_all();
    qpos = nlib ? 0 : -1;
    syslog(LOG_INFO, "bibliothèque : %d morceau(x)", nlib);
}

static void start_at(int pos)
{
    if (!nqueue) set_queue_all();
    if (!nqueue) return;
    if (pos < 0 || pos >= nqueue) pos = 0;
    qpos = pos;
    seek_to = -1;
    state = PLAYING;
    gen++;
}

static void command(char *line, FILE *f)
{
    char *argv[4096 + 2];
    int argc = 0;
    for (char *s = strtok(line, " \t\r\n"); s && argc < 4097; s = strtok(NULL, " \t\r\n"))
        argv[argc++] = s;
    if (!argc) return;
    const char *c = argv[0];

    pthread_mutex_lock(&mu);
    if (!strcmp(c, "status")) {
        out(f, "state=%s\n", state_name[state]);
        if (qpos >= 0 && qpos < nqueue) {
            struct track *t = &lib[queue[qpos]];
            out(f, "index=%d\nposition=%d\nqueue=%d\ntitle=%s\nartist=%s\nalbum=%s\npath=%s\n",
                queue[qpos], qpos, nqueue, t->title, t->artist, t->album, t->path);
        }
        out(f, "elapsed=%.1f\nduration=%.1f\nvolume=%d\nshuffle=%d\nrepeat=%d\ntracks=%d\n",
            state == STOPPED ? 0 : elapsed, state == STOPPED ? 0 : duration,
            volume, shuffle, repeat, nlib);
    } else if (!strcmp(c, "list")) {
        for (int i = 0; i < nlib; i++)
            out(f, "%d\t%s\t%s\t%d\t%s\t%s\n", i, lib[i].artist, lib[i].album,
                lib[i].trackno, lib[i].title, lib[i].path);
    } else if (!strcmp(c, "scan")) {
        state = STOPPED;
        gen++;
        pthread_cond_signal(&cv);
        do_scan();
        out(f, "ok %d\n", nlib);
    } else if (!strcmp(c, "queue") && argc > 1 && !strcmp(argv[1], "all")) {
        set_queue_all();
        qpos = nqueue ? 0 : -1;
        out(f, "ok %d\n", nqueue);
    } else if (!strcmp(c, "queue")) {            /* queue I1 I2 ... : nouvelle file */
        int *q = malloc((argc > 1 ? argc - 1 : 1) * sizeof *q), n = 0;
        for (int i = 1; i < argc; i++) {
            int k = atoi(argv[i]);
            if (k >= 0 && k < nlib) q[n++] = k;
        }
        free(queue);
        queue = q;
        nqueue = n;
        qpos = n ? 0 : -1;
        out(f, "ok %d\n", n);
    } else if (!strcmp(c, "play")) {             /* play [POS] */
        if (argc > 1) start_at(atoi(argv[1]));
        else if (state == PAUSED) state = PLAYING;
        else if (state == STOPPED) start_at(qpos);
        out(f, nqueue ? "ok\n" : "err bibliothèque vide\n");
    } else if (!strcmp(c, "pause")) {
        if (state == PLAYING) state = PAUSED;
        out(f, "ok\n");
    } else if (!strcmp(c, "toggle")) {
        if (state == PLAYING) state = PAUSED;
        else if (state == PAUSED) state = PLAYING;
        else start_at(qpos);
        out(f, "ok\n");
    } else if (!strcmp(c, "stop")) {
        state = STOPPED;
        gen++;
        out(f, "ok\n");
    } else if (!strcmp(c, "next")) {
        int np = next_pos(1);
        if (np >= 0) {
            qpos = np;
            if (state == STOPPED) state = PLAYING;
            gen++;
            elapsed = duration = 0;      /* en pause : nouveau morceau, pas encore ouvert */
        }
        out(f, "ok\n");
    } else if (!strcmp(c, "prev")) {
        if (elapsed > 3 || qpos <= 0) seek_to = 0;
        else { qpos--; gen++; elapsed = duration = 0; }
        if (state == STOPPED) { state = PLAYING; gen++; }
        out(f, "ok\n");
    } else if (!strcmp(c, "seek") && argc > 1) {
        long s = atol(argv[1]);
        if (argv[1][0] == '+' || argv[1][0] == '-') s += (long)elapsed;
        seek_to = s < 0 ? 0 : s;
        out(f, "ok\n");
    } else if (!strcmp(c, "volume") || !strcmp(c, "vol")) {
        if (argc > 1) {
            int v = atoi(argv[1]);
            if (argv[1][0] == '+' || argv[1][0] == '-') v += volume;
            volume = v < 0 ? 0 : v > 100 ? 100 : v;
            save_state();
        }
        out(f, "volume=%d\n", volume);
    } else if (!strcmp(c, "shuffle")) {
        if (argc > 1) { shuffle = !strcmp(argv[1], "on") || !strcmp(argv[1], "1"); save_state(); }
        out(f, "shuffle=%d\n", shuffle);
    } else if (!strcmp(c, "output")) {           /* zbt : un casque est prêt */
        reopen_out = 1;
        out(f, "ok\n");
    } else if (!strcmp(c, "repeat")) {
        if (argc > 1) {
            repeat = !strcmp(argv[1], "all") ? 1 : !strcmp(argv[1], "one") ? 2 : 0;
            save_state();
        }
        out(f, "repeat=%d\n", repeat);
    } else {
        out(f, "err commande inconnue : %s\n", c);
    }
    pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mu);
}

static int daemon_main(void)
{
    openlog("zmusic", LOG_OPTIONS, LOG_DAEMON);
    signal(SIGPIPE, SIG_IGN);
    if (pcm_init())
        syslog(LOG_ERR, "sortie audio indisponible");
    srand(time(NULL));
    load_state();
    pthread_mutex_lock(&mu);
    do_scan();
    pthread_mutex_unlock(&mu);

    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    strcpy(a.sun_path, ZMUSIC_SOCK);
    unlink(ZMUSIC_SOCK);
    if (s < 0 || bind(s, (void *)&a, sizeof a) || listen(s, 8)) {
        perror("zmusic: " ZMUSIC_SOCK);
        return 1;
    }
    chmod(ZMUSIC_SOCK, 0666);

    pthread_t th;
    pthread_create(&th, NULL, player, NULL);

    for (;;) {
        int c = accept4(s, NULL, NULL, SOCK_CLOEXEC);
        if (c < 0) continue;
        struct timeval tv = { 2, 0 };
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        FILE *f = fdopen(c, "r+");
        if (!f) { close(c); continue; }
        static char line[65536];
        if (fgets(line, sizeof line, f)) {
            fflush(f);              /* bascule lecture -> écriture sur le flux */
            command(line, f);
        }
        fclose(f);
    }
}

/* ---- Client ------------------------------------------------------------- */

static int request(const char *cmd, char **reply)
{
    int s = socket(AF_UNIX, SOCK_STREAM, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    strcpy(a.sun_path, ZMUSIC_SOCK);
    if (s < 0 || connect(s, (void *)&a, sizeof a)) {
        fprintf(stderr, "zmusic : le service ne tourne pas (lancer 'zmusic daemon &')\n");
        return -1;
    }
    if (write(s, cmd, strlen(cmd)) < 0 || write(s, "\n", 1) < 0) return -1;
    size_t cap = 4096, len = 0;
    char *b = malloc(cap);
    ssize_t r;
    while ((r = read(s, b + len, cap - len - 1)) > 0) {
        len += r;
        if (cap - len < 1024) b = realloc(b, cap *= 2);
    }
    b[len] = 0;
    close(s);
    *reply = b;
    return 0;
}

static const char *field(const char *reply, const char *key, char *buf, size_t n)
{
    size_t kl = strlen(key);
    for (const char *p = reply; p && *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL)
        if (!strncmp(p, key, kl) && p[kl] == '=') {
            const char *v = p + kl + 1, *e = strchr(v, '\n');
            snprintf(buf, n, "%.*s", e ? (int)(e - v) : (int)strlen(v), v);
            return buf;
        }
    buf[0] = 0;
    return buf;
}

static void mmss(double s, char *b)
{
    int t = (int)s;
    sprintf(b, "%d:%02d", t / 60, t % 60);
}

static int usage(void)
{
    puts("Utilisation : zmusic COMMANDE\n"
         "  status            morceau en cours\n"
         "  list              liste des morceaux (numéro, artiste, album, titre)\n"
         "  play [N]          lire (N : numéro dans la liste)\n"
         "  pause | toggle | stop | next | prev\n"
         "  seek SEC|+SEC|-SEC   se déplacer dans le morceau\n"
         "  volume [N|+N|-N]  volume de 0 à 100\n"
         "  shuffle on|off    lecture aléatoire\n"
         "  repeat off|all|one   répétition\n"
         "  scan              relire le dossier " ZMUSIC_ROOT "\n"
         "  daemon            service de lecture (lancé au démarrage)");
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 2 || !strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))
        return usage();
    if (!strcmp(argv[1], "daemon"))
        return daemon_main();

    char cmd[65536] = "";
    for (int i = 1; i < argc; i++) {
        strncat(cmd, argv[i], sizeof cmd - strlen(cmd) - 2);
        strcat(cmd, " ");
    }
    /* "zmusic play 12" : le numéro est celui de la bibliothèque, pas de la file */
    char *reply;
    if (!strcmp(argv[1], "play") && argc > 2) {
        if (request("queue all", &reply)) return 1;
        free(reply);
    }
    if (!strcmp(argv[1], "list")) {
        if (request("list", &reply)) return 1;
        char *save, *l;
        if (!*reply) puts("Aucun morceau. Copier de la musique dans " ZMUSIC_ROOT " puis 'zmusic scan'.");
        for (l = strtok_r(reply, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
            char *f[6] = { 0 };
            int n = 0;
            for (char *s = l; n < 6; n++) {
                f[n] = s;
                char *e = strchr(s, '\t');
                if (!e) { n++; break; }
                *e = 0;
                s = e + 1;
            }
            if (n >= 5) printf("%4s  %s - %s (%s)\n", f[0], f[1], f[4], f[2]);
        }
        free(reply);
        return 0;
    }
    if (request(cmd, &reply)) return 1;
    if (!strcmp(argv[1], "status") && isatty(1)) {
        char st[16], ti[200], ar[200], al[200], el[32], du[32], vo[8], a[16], b[16];
        field(reply, "state", st, sizeof st);
        field(reply, "title", ti, sizeof ti);
        field(reply, "artist", ar, sizeof ar);
        field(reply, "album", al, sizeof al);
        field(reply, "elapsed", el, sizeof el);
        field(reply, "duration", du, sizeof du);
        field(reply, "volume", vo, sizeof vo);
        mmss(atof(el), a);
        mmss(atof(du), b);
        const char *fr = !strcmp(st, "playing") ? "Lecture" : !strcmp(st, "paused") ? "Pause" : "Arrêt";
        if (ti[0] && strcmp(st, "stopped"))
            printf("%s : %s\n  %s - %s\n  %s / %s   volume %s%%\n", fr, ti, ar, al, a, b, vo);
        else
            printf("%s   volume %s%%\n", fr, vo);
    } else {
        fputs(reply, stdout);
    }
    int err = !strncmp(reply, "err", 3);
    free(reply);
    return err;
}
