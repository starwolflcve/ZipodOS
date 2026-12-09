/*
 * zbt : les boutons du casque (profil AVRCP, protocole AVCTP).
 *
 * Le casque envoie des « appuis » (PASSTHROUGH) : lecture, pause, suivant,
 * précédent, volume. zbt les transmet à zmusic. Les questions plus
 * évoluées (métadonnées, notifications) reçoivent « non disponible » : le
 * casque se contente alors des boutons, comme avec un iPod d'époque.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "zbt.h"

#define MAXC 2
static struct { int fd; bdaddr addr; } conn[MAXC] = { { .fd = -1 }, { .fd = -1 } };

void avrcp_incoming(int fd, const bdaddr *from)
{
    struct dev *d = dev_find(from);
    if (!d || !d->paired) { close(fd); return; }
    for (int i = 0; i < MAXC; i++) {
        if (conn[i].fd < 0) { conn[i].fd = fd; conn[i].addr = *from; return; }
    }
    close(fd);
}

void avrcp_disconnected(const bdaddr *a)
{
    for (int i = 0; i < MAXC; i++) {
        if (conn[i].fd >= 0 && !memcmp(&conn[i].addr, a, sizeof *a)) {
            close(conn[i].fd);
            conn[i].fd = -1;
        }
    }
}

int avrcp_poll(struct pollfd *p, int max)
{
    int n = 0;
    for (int i = 0; i < MAXC && n < max; i++) {
        if (conn[i].fd < 0) continue;
        p[n].fd = conn[i].fd;
        p[n].events = POLLIN;
        n++;
    }
    return n;
}

static void button(int op)
{
    switch (op) {
    case 0x44: zmusic_cmd("play"); break;            /* PLAY */
    case 0x46:                                        /* PAUSE */
    case 0x45: zmusic_cmd("pause"); break;           /* STOP */
    case 0x4B: zmusic_cmd("next"); break;            /* FORWARD */
    case 0x4C: zmusic_cmd("prev"); break;            /* BACKWARD */
    case 0x41: zmusic_cmd("volume +5"); break;       /* VOLUME UP */
    case 0x42: zmusic_cmd("volume -5"); break;       /* VOLUME DOWN */
    }
}

/* Un message : en-tête AVCTP (3 octets), puis la trame AV/C */
static void message(int fd)
{
    uint8_t m[512];
    int n = (int)recv(fd, m, sizeof m, MSG_DONTWAIT);
    if (n <= 0) {
        if (n == 0 || errno != EAGAIN) {
            for (int i = 0; i < MAXC; i++) if (conn[i].fd == fd) { close(fd); conn[i].fd = -1; }
        }
        return;
    }
    if (n < 6 || (m[0] & 0x02)) return;  /* trop court, ou une réponse */
    uint8_t r[512];
    memcpy(r, m, n);
    r[0] = (uint8_t)((m[0] & 0xF0) | 0x02);          /* même transaction, réponse */
    int pid_ok = m[1] == 0x11 && m[2] == 0x0E;       /* A/V Remote Control */
    if (!pid_ok) {                       /* profil inconnu : drapeau IPID */
        r[0] |= 0x01;
        send(fd, r, 3, 0);
        return;
    }
    uint8_t *av = r + 3;
    int opcode = m[5];
    if (opcode == 0x7C && n >= 8) {      /* PASSTHROUGH */
        av[0] = 0x09;                    /* ACCEPTED */
        if (!(m[6] & 0x80)) button(m[6] & 0x7F);      /* à l'appui, pas au relâcher */
        send(fd, r, n, 0);
    } else if (opcode == 0x30 || opcode == 0x31) {    /* UNIT INFO / SUBUNIT INFO */
        static const uint8_t unit[] = { 0x0C, 0xFF, 0x30, 0x07, 0x48, 0xFF, 0xFF, 0xFF };
        memcpy(av, unit, sizeof unit);
        av[2] = (uint8_t)opcode;
        send(fd, r, 3 + (int)sizeof unit, 0);
    } else {                             /* le reste : non disponible */
        av[0] = 0x08;                    /* NOT IMPLEMENTED */
        send(fd, r, n, 0);
    }
}

void avrcp_events(struct pollfd *p, int n)
{
    for (int i = 0; i < n; i++)
        if (p[i].revents) message(p[i].fd);
}
