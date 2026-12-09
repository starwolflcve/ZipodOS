/*
 * zbt : manettes, claviers et souris (profil HID).
 *
 * Un appareil HID ouvre deux canaux L2CAP, contrôle et interruption. zbt
 * les établit (ou les accepte quand l'appareil revient de lui-même, comme
 * une manette qu'on rallume), puis les confie au noyau avec le descripteur
 * de rapports lu par SDP : le module HIDP en fait un périphérique d'entrée
 * ordinaire (/dev/input/event*), et les pilotes HID du noyau reconnaissent
 * les manettes connues par leur identité (vendeur, produit).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>

#include "bt.h"
#include "zbt.h"

struct hidinfo {
    uint8_t desc[2048];
    int len;
    uint16_t vid, pid, ver;
    uint8_t subclass, country;
    char name[64];
};

static int copy_info(const struct dev *d, struct hidinfo *h)
{
    if (!d->hid_desc || d->hid_len <= 0 || d->hid_len > (int)sizeof h->desc) return -1;
    memcpy(h->desc, d->hid_desc, d->hid_len);
    h->len = d->hid_len;
    h->vid = d->vid; h->pid = d->pid; h->ver = d->ver;
    h->subclass = d->subclass; h->country = d->country;
    snprintf(h->name, sizeof h->name, "%s", d->name[0] ? d->name : "Appareil Bluetooth");
    return 0;
}

/* Remet les deux canaux au noyau (qui les garde : on peut fermer les nôtres) */
static int hidp_add(int ctrl, int intr, struct hidinfo *h)
{
    int s = socket(AF_BLUETOOTH, SOCK_RAW | SOCK_CLOEXEC, BTPROTO_HIDP);
    if (s < 0) return -1;
    struct hidp_connadd_req r;
    memset(&r, 0, sizeof r);
    r.ctrl_sock = ctrl;
    r.intr_sock = intr;
    r.parser = 0x0100;
    r.rd_size = (uint16_t)h->len;
    r.rd_data = h->desc;
    r.country = h->country;
    r.subclass = h->subclass;
    r.vendor = h->vid;
    r.product = h->pid;
    r.version = h->ver;
    snprintf(r.name, sizeof r.name, "%s", h->name);
    int ret = ioctl(s, HIDPCONNADD, &r);
    if (ret) syslog(LOG_WARNING, "HIDP : %s", strerror(errno));
    close(s);
    return ret;
}

/* Connexion à l'appareil (tâche : bloquant) */
int hid_connect(struct dev *d)
{
    static struct hidinfo h;
    zbt_lock();
    bdaddr a = d->addr;
    int ok = copy_info(d, &h) == 0;
    zbt_unlock();
    if (!ok) return -1;
    int c = l2_connect(&a, PSM_HIDC, SEC_MEDIUM, 15000);
    if (c < 0) return -1;
    int i = l2_connect(&a, PSM_HIDI, SEC_MEDIUM, 10000);
    if (i < 0) { close(c); return -1; }
    int r = hidp_add(c, i, &h);
    close(c);
    close(i);
    if (r == 0) {
        zbt_lock();
        d->hid_up = 1;
        zbt_unlock();
    }
    return r;
}

/* Connexions venues de l'appareil : contrôle puis interruption (boucle
 * principale, verrou pris). Un canal de contrôle seul est gardé 10 s. */
static struct { int fd; bdaddr addr; time_t t; } pend[4] = {
    { .fd = -1 }, { .fd = -1 }, { .fd = -1 }, { .fd = -1 } };

void hid_incoming(int fd, int psm, const bdaddr *from)
{
    time_t now = time(NULL);
    for (int i = 0; i < 4; i++)
        if (pend[i].fd >= 0 && now - pend[i].t > 10) { close(pend[i].fd); pend[i].fd = -1; }
    struct dev *d = dev_find(from);
    if (!d || !d->paired || !d->hid_desc) {      /* inconnu : refuser */
        close(fd);
        return;
    }
    if (psm == PSM_HIDC) {
        for (int i = 0; i < 4; i++) {
            if (pend[i].fd < 0) { pend[i].fd = fd; pend[i].addr = *from; pend[i].t = now; return; }
        }
        close(fd);
        return;
    }
    for (int i = 0; i < 4; i++) {
        if (pend[i].fd >= 0 && !memcmp(&pend[i].addr, from, sizeof *from)) {
            static struct hidinfo h;
            if (copy_info(d, &h) == 0 && hidp_add(pend[i].fd, fd, &h) == 0) d->hid_up = 1;
            close(pend[i].fd);
            pend[i].fd = -1;
            break;
        }
    }
    close(fd);
}
