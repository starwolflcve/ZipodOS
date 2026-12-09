/*
 * Simulateur ipodOS : faux Bluetooth pour zbt.
 *
 * Remplace ce qui parle au noyau (mgmt.c, l2cap.c, sdp.c, hid.c, a2dp.c,
 * avrcp.c) par un contrôleur imaginaire : la recherche trouve quelques
 * appareils, l'appairage et la connexion réussissent après un court délai,
 * comme pour de vrai. Le reste de zbt (commandes, mémoire des appareils,
 * tâches) est le vrai code, ce qui permet d'essayer l'écran Bluetooth.
 *
 *   - le casque et l'enceinte se jumellent sans code ;
 *   - le téléphone demande de confirmer un code (comme un iPhone) ;
 *   - le clavier affiche un code à taper : le simulateur le « tape » seul
 *     au bout de 4 s ;
 *   - « Casque cassé » refuse la connexion (message d'erreur).
 * Le son reste sur les haut-parleurs de l'ordinateur.
 */
#define _GNU_SOURCE
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "zbt.h"

static const struct fake {
    const char *name;
    uint32_t cls;
    int after_ms;                         /* apparition après le début de la recherche */
    int8_t rssi;
} fakes[] = {
    { "Casque Studio",       0x240404,  700, -48 },
    { "Manette sans fil",    0x002508, 1300, -55 },
    { "Enceinte du salon",   0x240414, 1900, -62 },
    { "Clavier Bluetooth",   0x002540, 2600, -58 },
    { "Téléphone",           0x5a020c, 3400, -70 },
    { "Casque cassé",        0x240418, 4200, -80 },
};
#define NFAKES (int)(sizeof fakes / sizeof fakes[0])

static long long scan_start;
static int confirm_answer;                /* -1 en attente, 0 non, 1 oui */

static long long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

static void fake_addr(int i, bdaddr *a)
{
    static const uint8_t base[6] = { 0x00, 0x00, 0x53, 0x5E, 0x00, 0x00 };
    memcpy(a->b, base, 6);                /* 00:00:5E:53:00:xx (documentation) */
    a->b[0] = (uint8_t)(0x10 + i);
}

static const struct fake *fake_of(const bdaddr *a)
{
    for (int i = 0; i < NFAKES; i++) {
        bdaddr b;
        fake_addr(i, &b);
        if (!memcmp(a->b, b.b, 6)) return &fakes[i];
    }
    return NULL;
}

static void wait_ms(int ms) { usleep(ms * 1000); }

/* ---- Contrôleur --------------------------------------------------------- */
int mgmt_open(void) { return 0; }
int mgmt_fd(void) { return -1; }
void mgmt_event(void) {}

void mgmt_init(void)
{
    bt_index = 0;
    static const uint8_t me[6] = { 0xFE, 0x00, 0x53, 0x5E, 0x00, 0x00 };
    memcpy(bt_local.b, me, 6);
}

int mgmt_power(int on)
{
    bt_powered = on;
    if (!on) bt_scanning = 0;
    for (struct dev *d = devs; d && !on; d = d->next) d->acl = 0;
    return 0;
}

int mgmt_scan(int on)
{
    bt_scanning = on && bt_powered;
    if (bt_scanning) scan_start = now_ms();
    return 0;
}

void mgmt_tick(void)
{
    if (!bt_scanning) return;
    long long t = now_ms() - scan_start;
    for (int i = 0; i < NFAKES; i++) {
        if (t < fakes[i].after_ms) continue;
        bdaddr a;
        fake_addr(i, &a);
        struct dev *d = dev_get(&a);
        if (!d) continue;
        if (!d->name[0]) dev_set_name(d, fakes[i].name, strlen(fakes[i].name));
        d->cls = fakes[i].cls;
        d->rssi = fakes[i].rssi;
        d->seen = time(NULL);
    }
}

void mgmt_confirm(int yes)
{
    if (pairing.active) confirm_answer = yes;
    pairing.active = 0;
}

int mgmt_disconnect(const bdaddr *a)
{
    struct dev *d = dev_find(a);
    if (d) d->acl = 0;
    return 0;
}

int mgmt_unpair(const bdaddr *a)
{
    struct dev *d = dev_find(a);
    if (d) d->paired = d->acl = 0;
    return 0;
}

/* appelé par la tâche de connexion, sans le verrou */
int mgmt_pair(const bdaddr *a)
{
    const struct fake *f = fake_of(a);
    if (!f) return -1;
    int major = (f->cls >> 8) & 0x1f;
    wait_ms(900);
    if (major == 2) {                     /* téléphone : confirmer le code */
        zbt_lock();
        pairing = (struct pending){ .active = 1, .addr = *a, .code = 482913 };
        confirm_answer = -1;
        zbt_unlock();
        for (int i = 0; i < 600; i++) {   /* 60 s */
            zbt_lock();
            int r = confirm_answer;
            zbt_unlock();
            if (r >= 0) {
                wait_ms(r ? 600 : 0);
                return r ? 0 : -1;
            }
            wait_ms(100);
        }
        return -1;
    }
    if (major == 5 && (f->cls & 0x40)) {  /* clavier : code à taper */
        zbt_lock();
        pairing = (struct pending){ .active = 2, .addr = *a, .code = 123456 };
        confirm_answer = -1;
        zbt_unlock();
        for (int i = 0; i < 40; i++) {    /* « tapé » au bout de 4 s */
            zbt_lock();
            int r = confirm_answer;
            zbt_unlock();
            if (r == 0) return -1;        /* annulé */
            wait_ms(100);
        }
    }
    return 0;
}

/* ---- Canaux L2CAP : aucun appareil ne nous appelle ---------------------- */
int l2_listen(int psm, int sec) { (void)psm; (void)sec; return -1; }
int l2_accept(int lfd, bdaddr *from) { (void)lfd; (void)from; return -1; }
int l2_connect(const bdaddr *a, int psm, int sec, int timeout_ms)
{
    (void)a; (void)psm; (void)sec; (void)timeout_ms;
    return -1;
}
int l2_omtu(int fd) { (void)fd; return 672; }
int recv_timeout(int fd, void *buf, size_t n, int ms)
{
    (void)fd; (void)buf; (void)n; (void)ms;
    return -1;
}

/* ---- Services ----------------------------------------------------------- */
int sdp_query(const bdaddr *a, struct sdp_info *in)
{
    const struct fake *f = fake_of(a);
    memset(in, 0, sizeof *in);
    if (!f) return -1;
    wait_ms(400);
    int major = (f->cls >> 8) & 0x1f;
    in->audio_sink = major == 4;
    in->hid = major == 5;
    if (in->hid) {
        static const uint8_t desc[] = { 0x05, 0x01, 0x09, 0x05, 0xa1, 0x01, 0xc0 };
        in->hid_desc = malloc(sizeof desc);
        if (in->hid_desc) {
            memcpy(in->hid_desc, desc, sizeof desc);
            in->hid_len = sizeof desc;
        }
        in->subclass = (uint8_t)(f->cls & 0xc0);
    }
    return 0;
}
void sdp_server(int fd) { (void)fd; }

static int link_up(struct dev *d, int audio)
{
    zbt_lock();
    bdaddr a = d->addr;
    zbt_unlock();
    const struct fake *f = fake_of(&a);
    wait_ms(1000);
    if (!f || strstr(f->name, "cassé")) return -1;
    zbt_lock();
    d->acl = 1;
    if (audio) d->audio_up = 1;
    else d->hid_up = 1;
    zbt_unlock();
    return 0;
}

int hid_connect(struct dev *d) { return link_up(d, 0); }
void hid_incoming(int fd, int psm, const bdaddr *from) { (void)fd; (void)psm; (void)from; }

int a2dp_connect(struct dev *d) { return link_up(d, 1); }
void a2dp_incoming(int fd, const bdaddr *from) { (void)fd; (void)from; }

/* casque déconnecté : la musique s'arrête, comme sur l'iPod */
void a2dp_disconnected(const bdaddr *a)
{
    struct dev *d = dev_find(a);
    if (d && d->audio_up) {
        d->audio_up = 0;
        zmusic_cmd("pause");
    }
}

int a2dp_active(void)
{
    for (struct dev *d = devs; d; d = d->next)
        if (d->audio_up) return 1;
    return 0;
}

int a2dp_poll(struct pollfd *p, int max) { (void)p; (void)max; return 0; }
void a2dp_events(struct pollfd *p, int n) { (void)p; (void)n; }
int a2dp_timeout(void) { return -1; }
void a2dp_tick(void) {}

void avrcp_incoming(int fd, const bdaddr *from) { (void)fd; (void)from; }
int avrcp_poll(struct pollfd *p, int max) { (void)p; (void)max; return 0; }
void avrcp_events(struct pollfd *p, int n) { (void)p; (void)n; }
void avrcp_disconnected(const bdaddr *a) { (void)a; }
