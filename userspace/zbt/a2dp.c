/*
 * zbt : écouteurs et enceintes (profil A2DP, protocole AVDTP).
 *
 * L'iPod est la source. Un canal de signalisation sert à négocier : quels
 * « points d'extrémité » a le casque (DISCOVER), lesquels savent décoder du
 * SBC et avec quels réglages (GET_CAPABILITIES), lesquels on choisit
 * (SET_CONFIGURATION), puis OPEN (un second canal, le transport, porte le
 * son) et START. Le casque peut aussi mener la négociation lui-même quand
 * il se reconnecte : zbt répond alors aux mêmes questions.
 *
 * Le son vient de zmusic par /run/zbt-audio.sock (PCM stéréo 16 bits), est
 * encodé en SBC (libsbc) et part en paquets RTP au rythme de la lecture.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>

#include <sbc/sbc.h>

#include "zbt.h"

enum { DISCOVER = 1, GET_CAPS, SET_CONF, GET_CONF, RECONF, OPEN, START, CLOSE,
       SUSPEND, ABORT, SECURITY, GET_ALL_CAPS, DELAY_REPORT };
enum { CMD = 0, ACCEPT = 2, REJECT = 3 };
#define CAT_TRANSPORT 0x01
#define CAT_CODEC     0x07
#define LOCAL_SEID    1
#define MAX_BITPOOL   53                 /* « haute qualité » de la norme A2DP */

/* SBC : ce que l'iPod sait produire (fréquences 44,1 et 48 kHz, tout le reste) */
static const uint8_t our_caps[] = {
    CAT_TRANSPORT, 0,
    CAT_CODEC, 6, 0x00, 0x00, 0x30 | 0x0F, 0xFF, 2, MAX_BITPOOL,
};

#define RING (32 * 1024)                 /* ~185 ms de son à 44,1 kHz */

static struct {
    int sig, tr;                         /* signalisation, transport */
    int handed;                          /* signalisation surveillée par la boucle */
    bdaddr addr;
    uint8_t rseid;                       /* point d'extrémité du casque */
    uint8_t cfg[4];                      /* réglages SBC choisis */
    int configured, opened, started;
    uint8_t label;
    /* flux */
    sbc_t sbc;
    int sbc_ok, rate, codesize, frame_len, per_pkt, mono;
    int omtu;
    uint16_t seq;
    uint32_t ts;
    struct timespec next;
    int audio_l, audio;                  /* zmusic : écoute, client */
    uint8_t ring[RING];
    int r_head, r_len;
} av = { .sig = -1, .tr = -1, .audio_l = -1, .audio = -1 };

int a2dp_active(void) { return av.started && av.tr >= 0; }

/* ---- Messages AVDTP --------------------------------------------------- */
static int av_send(int fd, uint8_t label, int type, int sig, const uint8_t *p, int n)
{
    uint8_t b[64];
    if (n > 60) return -1;
    b[0] = (uint8_t)(label << 4 | type);
    b[1] = (uint8_t)sig;
    if (n) memcpy(b + 2, p, n);
    return send(fd, b, 2 + n, 0) == 2 + n ? 0 : -1;
}

static void sbc_setup(void)
{
    if (av.sbc_ok) sbc_finish(&av.sbc);
    sbc_init(&av.sbc, 0);
    uint8_t f = av.cfg[0], b = av.cfg[1];
    av.sbc.frequency = f & 0x80 ? SBC_FREQ_16000 : f & 0x40 ? SBC_FREQ_32000 :
                       f & 0x20 ? SBC_FREQ_44100 : SBC_FREQ_48000;
    av.rate = f & 0x80 ? 16000 : f & 0x40 ? 32000 : f & 0x20 ? 44100 : 48000;
    av.sbc.mode = f & 0x01 ? SBC_MODE_JOINT_STEREO : f & 0x02 ? SBC_MODE_STEREO :
                  f & 0x04 ? SBC_MODE_DUAL_CHANNEL : SBC_MODE_MONO;
    av.mono = !(f & 0x07);
    av.sbc.blocks = b & 0x10 ? SBC_BLK_16 : b & 0x20 ? SBC_BLK_12 : b & 0x40 ? SBC_BLK_8 : SBC_BLK_4;
    av.sbc.subbands = b & 0x04 ? SBC_SB_8 : SBC_SB_4;
    av.sbc.allocation = b & 0x01 ? SBC_AM_LOUDNESS : SBC_AM_SNR;
    av.sbc.bitpool = av.cfg[3] < MAX_BITPOOL ? av.cfg[3] : MAX_BITPOOL;
    av.sbc.endian = SBC_LE;
    av.codesize = (int)sbc_get_codesize(&av.sbc);
    av.frame_len = (int)sbc_get_frame_length(&av.sbc);
    av.per_pkt = 0;                        /* recalculé au premier paquet */
    av.sbc_ok = 1;
}

/* Choisit les meilleurs réglages parmi ceux du casque */
static int choose(const uint8_t *c, uint8_t *cfg)
{
    uint8_t f = c[0], b = c[1];
    cfg[0] = (f & 0x20 ? 0x20 : f & 0x10 ? 0x10 : 0) |
             (f & 0x01 ? 0x01 : f & 0x02 ? 0x02 : f & 0x04 ? 0x04 : f & 0x08 ? 0x08 : 0);
    cfg[1] = (b & 0x10 ? 0x10 : b & 0x20 ? 0x20 : b & 0x40 ? 0x40 : b & 0x80 ? 0x80 : 0) |
             (b & 0x04 ? 0x04 : b & 0x08 ? 0x08 : 0) |
             (b & 0x01 ? 0x01 : b & 0x02 ? 0x02 : 0);
    cfg[2] = c[2] < 2 ? 2 : c[2];
    cfg[3] = c[3] > MAX_BITPOOL ? MAX_BITPOOL : c[3];
    return (cfg[0] & 0xF0) && (cfg[0] & 0x0F) && (cfg[1] & 0xF0) && (cfg[1] & 0x0C) &&
           (cfg[1] & 0x03) && cfg[2] <= cfg[3] ? 0 : -1;
}

/* Cherche le codec SBC dans une liste de capacités */
static const uint8_t *find_sbc(const uint8_t *p, int n)
{
    for (int i = 0; i + 1 < n; i += 2 + p[i + 1]) {
        int cat = p[i], len = p[i + 1];
        if (i + 2 + len > n) break;
        if (cat == CAT_CODEC && len >= 6 && (p[i + 2] >> 4) == 0 && p[i + 3] == 0x00)
            return p + i + 4;
    }
    return NULL;
}

static void stream_stop(int close_sig);

/* Une commande du casque (à la boucle, ou pendant notre négociation) */
static void handle_cmd(const uint8_t *m, int n)
{
    uint8_t label = m[0] >> 4;
    int sig = m[1] & 0x3f;
    uint8_t r[16];
    switch (sig) {
    case DISCOVER:
        r[0] = LOCAL_SEID << 2 | (av.configured ? 0x02 : 0);
        r[1] = 0x00;                       /* audio, source */
        av_send(av.sig, label, ACCEPT, sig, r, 2);
        break;
    case GET_CAPS:
    case GET_ALL_CAPS:
        av_send(av.sig, label, ACCEPT, sig, our_caps, sizeof our_caps);
        break;
    case SET_CONF:
    case RECONF: {
        const uint8_t *c = n > 4 ? find_sbc(m + 4, n - 4) : NULL;
        if (sig == RECONF) c = n > 3 ? find_sbc(m + 3, n - 3) : NULL;
        if (!c || (sig == SET_CONF && av.configured)) {
            r[0] = CAT_CODEC;
            r[1] = av.configured ? 0x13 : 0x29;     /* occupé ; réglages refusés */
            av_send(av.sig, label, REJECT, sig, r, 2);
            break;
        }
        if (sig == SET_CONF) av.rseid = m[3] >> 2;
        memcpy(av.cfg, c, 4);
        av.configured = 1;
        av_send(av.sig, label, ACCEPT, sig, NULL, 0);
        break;
    }
    case GET_CONF: {
        uint8_t g[10] = { CAT_TRANSPORT, 0, CAT_CODEC, 6, 0x00, 0x00 };
        memcpy(g + 6, av.cfg, 4);
        av_send(av.sig, label, ACCEPT, sig, g, sizeof g);
        break;
    }
    case OPEN:
        av.opened = 1;                     /* le casque ouvre ensuite le transport */
        av_send(av.sig, label, ACCEPT, sig, NULL, 0);
        break;
    case START:
        av_send(av.sig, label, ACCEPT, sig, NULL, 0);
        av.started = 1;
        sbc_setup();
        clock_gettime(CLOCK_MONOTONIC, &av.next);
        zmusic_cmd("output");              /* zmusic passe sur le casque */
        break;
    case SUSPEND:
        av_send(av.sig, label, ACCEPT, sig, NULL, 0);
        av.started = 0;
        if (av.audio >= 0) { close(av.audio); av.audio = -1; }
        break;
    case CLOSE:
    case ABORT:
        av_send(av.sig, label, ACCEPT, sig, NULL, 0);
        stream_stop(0);
        break;
    case DELAY_REPORT:
        av_send(av.sig, label, ACCEPT, sig, NULL, 0);
        break;
    default:
        av_send(av.sig, label, 1, sig, NULL, 0);    /* rejet général */
    }
}

/* Envoie une commande et attend sa réponse (négociation, depuis la tâche) */
static int request(int sig, const uint8_t *p, int n, uint8_t *rsp, int rmax)
{
    uint8_t label = av.label++ & 0x0f;
    if (av_send(av.sig, label, CMD, sig, p, n)) return -1;
    for (;;) {
        uint8_t m[512];
        int k = recv_timeout(av.sig, m, sizeof m, 4000);
        if (k < 2) return -1;
        int type = m[0] & 3;
        if (type == CMD) {                 /* le casque parle en même temps */
            zbt_lock();
            handle_cmd(m, k);
            zbt_unlock();
            continue;
        }
        if ((m[0] >> 4) != label || (m[1] & 0x3f) != sig) continue;
        if (type != ACCEPT) return -1;
        int len = k - 2 < rmax ? k - 2 : rmax;
        if (rsp && len > 0) memcpy(rsp, m + 2, len);
        return k - 2;
    }
}

/* ---- Connexion vers le casque (tâche : bloquant) ----------------------- */
int a2dp_connect(struct dev *d)
{
    zbt_lock();
    bdaddr a = d->addr;
    int busy = av.sig >= 0;
    zbt_unlock();
    if (busy) return a2dp_active() ? 0 : -1;
    int fd = l2_connect(&a, PSM_AVDTP, SEC_MEDIUM, 15000);
    if (fd < 0) return -1;
    zbt_lock();
    av.sig = fd;
    av.addr = a;
    av.handed = 0;
    av.configured = av.opened = av.started = 0;
    zbt_unlock();

    uint8_t seps[64], caps[256], cfg[4], q[16];
    int ns = request(DISCOVER, NULL, 0, seps, sizeof seps), ok = 0;
    for (int i = 0; i + 1 < ns && !ok; i += 2) {
        int seid = seps[i] >> 2, inuse = seps[i] & 2;
        int media = seps[i + 1] >> 4, sink = (seps[i + 1] >> 3) & 1;
        if (inuse || media != 0 || !sink) continue;
        q[0] = (uint8_t)(seid << 2);
        int nc = request(GET_CAPS, q, 1, caps, sizeof caps);
        const uint8_t *c = nc > 0 ? find_sbc(caps, nc) : NULL;
        if (!c || choose(c, cfg)) continue;
        uint8_t sc[] = { (uint8_t)(seid << 2), LOCAL_SEID << 2, CAT_TRANSPORT, 0,
                         CAT_CODEC, 6, 0x00, 0x00, cfg[0], cfg[1], cfg[2], cfg[3] };
        if (request(SET_CONF, sc, sizeof sc, NULL, 0) < 0) continue;
        zbt_lock();
        av.rseid = (uint8_t)seid;
        memcpy(av.cfg, cfg, 4);
        av.configured = 1;
        zbt_unlock();
        ok = 1;
    }
    int tr = -1;
    if (ok) {
        q[0] = (uint8_t)(av.rseid << 2);
        ok = request(OPEN, q, 1, NULL, 0) >= 0 &&
             (tr = l2_connect(&a, PSM_AVDTP, SEC_MEDIUM, 10000)) >= 0 &&
             request(START, q, 1, NULL, 0) >= 0;
    }
    zbt_lock();
    if (ok) {
        av.tr = tr;
        av.omtu = l2_omtu(tr);
        fcntl(tr, F_SETFL, fcntl(tr, F_GETFL) | O_NONBLOCK);
        av.opened = av.started = 1;
        av.handed = 1;
        sbc_setup();
        clock_gettime(CLOCK_MONOTONIC, &av.next);
        d->audio_up = 1;
    } else {
        if (tr >= 0) close(tr);
        stream_stop(1);
    }
    zbt_unlock();
    if (ok) {
        char s[18];
        ba2str(&a, s);
        syslog(LOG_INFO, "A2DP %s : SBC %d Hz, bitpool %d", s, av.rate, av.sbc.bitpool);
        zmusic_cmd("output");
        zbt_wake();
    }
    return ok ? 0 : -1;
}

/* ---- Connexions venues du casque (boucle, verrou pris) ----------------- */
void a2dp_incoming(int fd, const bdaddr *from)
{
    if (av.sig >= 0 && !memcmp(&av.addr, from, sizeof *from) && av.opened && av.tr < 0) {
        av.tr = fd;                        /* second canal : le transport */
        av.omtu = l2_omtu(fd);
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
        struct dev *d = dev_find(from);
        if (d) d->audio_up = 1;
        return;
    }
    struct dev *d = dev_find(from);
    if (av.sig >= 0 || !d || !d->paired) { close(fd); return; }
    av.sig = fd;
    av.addr = *from;
    av.handed = 1;
    av.configured = av.opened = av.started = 0;
    d->audio = 1;
}

static void stream_stop(int close_sig)
{
    if (av.tr >= 0) { close(av.tr); av.tr = -1; }
    if (av.audio >= 0) { close(av.audio); av.audio = -1; }   /* zmusic se met en pause */
    av.started = av.opened = av.configured = 0;
    av.r_len = 0;
    struct dev *d = dev_find(&av.addr);
    if (d) d->audio_up = 0;
    if (close_sig && av.sig >= 0) { close(av.sig); av.sig = -1; av.handed = 0; }
}

void a2dp_disconnected(const bdaddr *a)
{
    if (av.sig >= 0 && !memcmp(&av.addr, a, sizeof *a)) stream_stop(1);
}

/* ---- Son de zmusic --------------------------------------------------------- */
static void audio_listen(void)
{
    if (av.audio_l >= 0) return;
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    strcpy(a.sun_path, ZBT_AUDIO_SOCK);
    unlink(ZBT_AUDIO_SOCK);
    if (s < 0 || bind(s, (void *)&a, sizeof a) || listen(s, 2)) {
        if (s >= 0) close(s);
        return;
    }
    chmod(ZBT_AUDIO_SOCK, 0666);
    av.audio_l = s;
}

static void audio_accept(void)
{
    int c = accept4(av.audio_l, NULL, NULL, SOCK_CLOEXEC);
    if (c < 0) return;
    char l[32];
    if (!a2dp_active()) {                  /* pas de casque : zmusic garde le haut-parleur */
        if (write(c, "none\n", 5) < 0) {}
        close(c);
        return;
    }
    if (av.audio >= 0) close(av.audio);
    av.audio = c;
    av.r_len = 0;
    int sz = 16384;
    setsockopt(c, SOL_SOCKET, SO_RCVBUF, &sz, sizeof sz);
    snprintf(l, sizeof l, "rate=%d\n", av.rate);
    if (write(c, l, strlen(l)) < 0) {}
    clock_gettime(CLOCK_MONOTONIC, &av.next);
}

static void audio_read(void)
{
    while (RING - av.r_len >= 4096) {
        int tail = (av.r_head + av.r_len) % RING;
        int room = RING - av.r_len, chunk = RING - tail < room ? RING - tail : room;
        ssize_t n = recv(av.audio, av.ring + tail, chunk, MSG_DONTWAIT);
        if (n <= 0) {
            if (n == 0 || (errno != EAGAIN && errno != EINTR)) { close(av.audio); av.audio = -1; }
            return;
        }
        av.r_len += (int)n;
    }
}

static long ns_until(const struct timespec *t)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (t->tv_sec - now.tv_sec) * 1000000000L + (t->tv_nsec - now.tv_nsec);
}

/* Un paquet RTP : en-tête, nombre de trames, trames SBC */
static int send_packet(void)
{
    uint8_t pkt[4096], pcm[2048];
    if (!av.per_pkt) {                     /* autant de trames que le canal en porte */
        int mtu = av.omtu < (int)sizeof pkt ? av.omtu : (int)sizeof pkt;
        av.per_pkt = (mtu - 13) / av.frame_len;
        if (av.per_pkt > 15) av.per_pkt = 15;   /* 4 bits dans l'en-tête */
        if (av.per_pkt < 1) av.per_pkt = 1;
    }
    int need = av.per_pkt * av.codesize * (av.mono ? 2 : 1);
    if (av.r_len < need) return -1;
    int len = 13, frames = 0;
    for (int f = 0; f < av.per_pkt; f++) {
        int in = av.codesize * (av.mono ? 2 : 1);
        for (int i = 0; i < in; i++) pcm[i] = av.ring[(av.r_head + i) % RING];
        av.r_head = (av.r_head + in) % RING;
        av.r_len -= in;
        if (av.mono) {                     /* casque mono : moyenne des deux voies */
            int16_t *s = (int16_t *)pcm;
            for (int i = 0; i < av.codesize / 2; i++) s[i] = (int16_t)((s[2 * i] + s[2 * i + 1]) / 2);
        }
        ssize_t wr = 0;
        if (sbc_encode(&av.sbc, pcm, av.codesize, pkt + len, sizeof pkt - len, &wr) <= 0) break;
        len += (int)wr;
        frames++;
    }
    int samples = frames * av.codesize / (av.sbc.mode == SBC_MODE_MONO ? 2 : 4);
    pkt[0] = 0x80;                         /* RTP version 2 */
    pkt[1] = 0x60;                         /* type 96 (dynamique) */
    pkt[2] = av.seq >> 8; pkt[3] = av.seq & 0xff;
    pkt[4] = (uint8_t)(av.ts >> 24); pkt[5] = (uint8_t)(av.ts >> 16);
    pkt[6] = (uint8_t)(av.ts >> 8); pkt[7] = (uint8_t)av.ts;
    pkt[8] = 0; pkt[9] = 0; pkt[10] = 0; pkt[11] = 1;   /* source */
    pkt[12] = (uint8_t)frames;
    av.seq++;
    av.ts += (uint32_t)samples;
    if (send(av.tr, pkt, len, MSG_DONTWAIT) < 0 && errno != EAGAIN) return -2;
    long dur = (long)samples * 1000000000L / av.rate;
    av.next.tv_nsec += dur;
    while (av.next.tv_nsec >= 1000000000L) { av.next.tv_nsec -= 1000000000L; av.next.tv_sec++; }
    return 0;
}

/* Envoie ce qui est dû, avec 40 ms d'avance pour absorber les à-coups */
void a2dp_tick(void)
{
    if (!a2dp_active() || av.audio < 0) return;
    if (ns_until(&av.next) < -200000000L)  /* sous-alimentation : repartir maintenant */
        clock_gettime(CLOCK_MONOTONIC, &av.next);
    while (ns_until(&av.next) < 40000000L) {
        int r = send_packet();
        if (r == -2) { stream_stop(1); return; }
        if (r) break;
    }
}

int a2dp_timeout(void)
{
    if (!a2dp_active() || av.audio < 0 || av.r_len < av.codesize) return -1;
    long ns = ns_until(&av.next) - 40000000L;
    return ns <= 0 ? 0 : (int)(ns / 1000000L) + 1;
}

/* ---- Boucle principale -------------------------------------------------- */
enum { P_LISTEN, P_AUDIO, P_SIG, P_TR };
static int ptype[8];

int a2dp_poll(struct pollfd *p, int max)
{
    int n = 0;
    audio_listen();
    if (max < 4) return 0;
    if (av.audio_l >= 0) { p[n].fd = av.audio_l; p[n].events = POLLIN; ptype[n++] = P_LISTEN; }
    if (av.audio >= 0) {
        p[n].fd = av.audio;
        p[n].events = (RING - av.r_len >= 4096 && av.started) ? POLLIN : 0;
        ptype[n++] = P_AUDIO;
    }
    if (av.sig >= 0 && av.handed) { p[n].fd = av.sig; p[n].events = POLLIN; ptype[n++] = P_SIG; }
    if (av.tr >= 0) { p[n].fd = av.tr; p[n].events = POLLIN; ptype[n++] = P_TR; }
    return n;
}

void a2dp_events(struct pollfd *p, int n)
{
    for (int i = 0; i < n; i++) {
        if (!p[i].revents) continue;
        switch (ptype[i]) {
        case P_LISTEN:
            audio_accept();
            break;
        case P_AUDIO:
            if (av.audio == p[i].fd) {
                if (p[i].revents & (POLLHUP | POLLERR)) { close(av.audio); av.audio = -1; }
                else audio_read();
            }
            break;
        case P_SIG: {
            if (av.sig != p[i].fd) break;
            uint8_t m[512];
            int k = (int)recv(av.sig, m, sizeof m, MSG_DONTWAIT);
            if (k <= 0 && errno != EAGAIN) { stream_stop(1); break; }
            if (k >= 2 && (m[0] & 3) == CMD) handle_cmd(m, k);
            break;
        }
        case P_TR:                         /* le casque ne parle pas sur le transport */
            if (av.tr == p[i].fd && (p[i].revents & (POLLHUP | POLLERR))) stream_stop(0);
            else if (av.tr == p[i].fd) {
                uint8_t m[64];
                if (recv(av.tr, m, sizeof m, MSG_DONTWAIT) == 0) stream_stop(0);
            }
            break;
        }
    }
}
