/*
 * btfake — adaptateur Bluetooth virtuel, pour essayer zbt et l'interface
 * sans matériel (QEMU n'émule pas de Bluetooth).
 *
 * Il crée un contrôleur par /dev/vhci (pilote hci_vhci du noyau) et joue
 * son rôle : il répond aux commandes HCI d'initialisation, et une recherche
 * trouve deux appareils, « Casque test » et « Manette test ». La connexion
 * échoue (délai dépassé, comme un appareil éteint) : de quoi éprouver la
 * recherche, l'affichage et les messages d'erreur, pas le son.
 *
 *   btfake &      puis : zbt power on ; zbt scan ; zbt devices
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int fd;

static const struct fake {
    uint8_t addr[6];                     /* petit-boutiste */
    uint32_t cls;
    const char *name;
} fakes[] = {
    { { 0x01, 0x53, 0x00, 0x5E, 0x00, 0x00 }, 0x240418, "Casque test" },   /* casque */
    { { 0x02, 0x53, 0x00, 0x5E, 0x00, 0x00 }, 0x002508, "Manette test" },  /* manette */
};
static const uint8_t local_addr[6] = { 0xFE, 0x53, 0x00, 0x5E, 0x00, 0x00 };

static void event(uint8_t code, const uint8_t *p, int n)
{
    uint8_t b[260] = { 0x04, code, (uint8_t)n };
    memcpy(b + 3, p, n);
    if (write(fd, b, 3 + n) < 0) perror("btfake");
}

/* Command Complete : commandes acceptées (1), code, puis la réponse (dont
 * le statut est le premier octet) */
static void complete(uint16_t op, const uint8_t *p, int n)
{
    uint8_t b[256] = { 1, (uint8_t)op, (uint8_t)(op >> 8) };
    memcpy(b + 3, p, n);
    event(0x0E, b, 3 + n);
}

static void status(uint16_t op, uint8_t st)
{
    uint8_t b[4] = { st, 1, (uint8_t)op, (uint8_t)(op >> 8) };
    event(0x0F, b, 4);
}

/* ---- Événements différés (résultats de recherche, échec de connexion) ---- */
static struct timer { long at; int what; uint8_t addr[6]; } timers[8];

static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

static void later(int ms, int what, const uint8_t *addr)
{
    for (int i = 0; i < 8; i++) {
        if (timers[i].at) continue;
        timers[i].at = now_ms() + ms;
        timers[i].what = what;
        if (addr) memcpy(timers[i].addr, addr, 6);
        return;
    }
}

enum { T_RESULT0, T_RESULT1, T_INQ_DONE, T_CONN_FAIL };

static void fire(struct timer *t)
{
    uint8_t b[255];
    if (t->what == T_RESULT0 || t->what == T_RESULT1) {      /* résultat étendu (EIR) */
        const struct fake *f = &fakes[t->what - T_RESULT0];
        memset(b, 0, sizeof b);
        b[0] = 1;
        memcpy(b + 1, f->addr, 6);
        b[7] = 1;                                            /* mode de balayage R1 */
        b[9] = (uint8_t)f->cls; b[10] = (uint8_t)(f->cls >> 8); b[11] = (uint8_t)(f->cls >> 16);
        b[14] = (uint8_t)-55;                                /* RSSI */
        int l = (int)strlen(f->name);
        b[15] = (uint8_t)(l + 1);
        b[16] = 0x09;                                        /* nom complet */
        memcpy(b + 17, f->name, l);
        event(0x2F, b, 255);
    } else if (t->what == T_INQ_DONE) {
        b[0] = 0;
        event(0x01, b, 1);
    } else if (t->what == T_CONN_FAIL) {                     /* appareil injoignable */
        memset(b, 0, 11);
        b[0] = 0x04;                                         /* Page Timeout */
        memcpy(b + 3, t->addr, 6);
        b[9] = 1;                                            /* ACL */
        event(0x03, b, 11);
    }
}

/* ---- Commandes HCI ------------------------------------------------------ */
static void command(const uint8_t *c, int n)
{
    if (n < 3) return;
    uint16_t op = (uint16_t)(c[0] | c[1] << 8);
    uint8_t r[248];
    memset(r, 0, sizeof r);
    switch (op) {
    case 0x0401:                                             /* Inquiry */
        status(op, 0);
        later(300, T_RESULT0, NULL);
        later(700, T_RESULT1, NULL);
        later(2500, T_INQ_DONE, NULL);
        return;
    case 0x0405:                                             /* Create Connection */
        status(op, 0);
        if (n >= 9) later(800, T_CONN_FAIL, c + 3);
        return;
    case 0x0419:                                             /* Remote Name Request */
        status(op, 0x04);
        return;
    case 0x080e: complete(op, r, 3); return;                 /* Read Default Link Policy */
    case 0x0c0d: r[1] = 8; complete(op, r, 5); return;       /* Read Stored Link Key */
    case 0x0c12: complete(op, r, 3); return;                 /* Delete Stored Link Key */
    case 0x0c14:                                             /* Read Local Name */
        strcpy((char *)r + 1, "btfake");
        complete(op, r, 1 + 248);
        return;
    case 0x0c1b: r[1] = 0x00; r[2] = 0x08; r[3] = 0x12; complete(op, r, 5); return;
    case 0x0c23: complete(op, r, 4); return;                 /* Read Class of Device */
    case 0x0c25: r[1] = 0x60; complete(op, r, 3); return;    /* Read Voice Setting */
    case 0x0c38: r[1] = 1; complete(op, r, 2); return;       /* Read Num Supported IAC */
    case 0x0c39:                                             /* Read Current IAC LAP */
        r[1] = 1; r[2] = 0x33; r[3] = 0x8b; r[4] = 0x9e;
        complete(op, r, 5);
        return;
    case 0x0c46: complete(op, r, 2); return;                 /* Read Page Scan Type */
    case 0x0c58: complete(op, r, 2); return;                 /* Read Inquiry Response TX Power */
    case 0x0c5a: complete(op, r, 2); return;                 /* Read Default Erroneous Data Rep. */
    case 0x1001:                                             /* Read Local Version : 2.1 */
        r[1] = 4; r[4] = 4; r[5] = 0xff; r[6] = 0xff;
        complete(op, r, 9);
        return;
    case 0x1002: complete(op, r, 65); return;                /* Read Local Commands */
    case 0x1003: {                                           /* Read Local Features */
        static const uint8_t f[8] = { 0xff, 0xff, 0x8f, 0xfe, 0x9b, 0xff, 0x09, 0x83 };
        memcpy(r + 1, f, 8);
        complete(op, r, 9);
        return;
    }
    case 0x1004:                                             /* Read Local Ext Features */
        r[1] = n > 3 ? c[3] : 0; r[2] = 1;
        complete(op, r, 11);
        return;
    case 0x1005:                                             /* Read Buffer Size */
        r[1] = 0xfd; r[2] = 0x03; r[3] = 64; r[4] = 8; r[6] = 8;
        complete(op, r, 8);
        return;
    case 0x1009: memcpy(r + 1, local_addr, 6); complete(op, r, 7); return;
    case 0x100c: r[2] = 16; complete(op, r, 3); return;      /* Read Local Pairing Options */
    default:
        complete(op, r, 1);                                  /* le reste : succès */
    }
}

int main(void)
{
    fd = open("/dev/vhci", O_RDWR | O_CLOEXEC);
    if (fd < 0) { perror("btfake : /dev/vhci"); return 1; }
    uint8_t create[2] = { 0xff, 0x00 };                      /* contrôleur principal */
    if (write(fd, create, 2) != 2) { perror("btfake"); return 1; }
    for (;;) {
        long now = now_ms(), wait = 1000;
        for (int i = 0; i < 8; i++) {
            if (!timers[i].at) continue;
            if (timers[i].at <= now) { struct timer t = timers[i]; timers[i].at = 0; fire(&t); }
            else if (timers[i].at - now < wait) wait = timers[i].at - now;
        }
        struct pollfd p = { .fd = fd, .events = POLLIN };
        if (poll(&p, 1, (int)wait) <= 0) continue;
        uint8_t b[1100];
        int n = (int)read(fd, b, sizeof b);
        if (n <= 0) return 0;
        if (b[0] == 0xff && n >= 4) {
            fprintf(stderr, "btfake : contrôleur hci%d\n", b[2] | b[3] << 8);
        } else if (b[0] == 0x01) {
            command(b + 1, n - 1);
        }
    }
}
