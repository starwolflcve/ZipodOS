/*
 * zbt : le contrôleur Bluetooth, par l'API de gestion du noyau (mgmt).
 *
 * Le noyau fait l'appairage lui-même (SSP) ; il demande seulement à
 * l'espace utilisateur de confirmer un code, et lui remet les clés de
 * liaison à garder. zbt les recharge à chaque démarrage.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>

#include "bt.h"
#include "zbt.h"

static int mfd = -1;                     /* socket de la boucle principale */
static int need_index = 1;               /* rechercher le contrôleur */

int mgmt_fd(void) { return mfd; }

static int mgmt_socket(void)
{
    int fd = socket(AF_BLUETOOTH, SOCK_RAW | SOCK_CLOEXEC, BTPROTO_HCI);
    if (fd < 0) return -1;
    struct sockaddr_hci a = { .hci_family = AF_BLUETOOTH, .hci_dev = HCI_DEV_NONE,
                              .hci_channel = HCI_CHANNEL_CONTROL };
    if (bind(fd, (void *)&a, sizeof a)) { close(fd); return -1; }
    return fd;
}

int mgmt_open(void)
{
    mfd = mgmt_socket();
    return mfd;
}

static int send_cmd(int fd, uint16_t op, int idx, const void *p, uint16_t len)
{
    uint8_t buf[sizeof(struct mgmt_hdr) + 512];
    struct mgmt_hdr h = { op, (uint16_t)idx, len };
    if (len > 512) return -1;
    memcpy(buf, &h, sizeof h);
    if (len) memcpy(buf + sizeof h, p, len);
    return write(fd, buf, sizeof h + len) == (ssize_t)(sizeof h + len) ? 0 : -1;
}

static void handle_event(const uint8_t *buf, int n);

/* Commande et réponse ; les autres événements reçus entre-temps sont traités.
 * Renvoie le statut mgmt (0 : succès), ou -1 si pas de réponse. */
static int cmd_sync(int fd, uint16_t op, int idx, const void *p, uint16_t len,
                    void *rp, size_t rlen, int timeout_ms)
{
    if (send_cmd(fd, op, idx, p, len)) return -1;
    uint8_t buf[1024];
    struct timespec t0, t;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (;;) {
        clock_gettime(CLOCK_MONOTONIC, &t);
        int left = timeout_ms - (int)((t.tv_sec - t0.tv_sec) * 1000 + (t.tv_nsec - t0.tv_nsec) / 1000000);
        if (left <= 0) return -1;
        struct pollfd pf = { .fd = fd, .events = POLLIN };
        if (poll(&pf, 1, left) <= 0) continue;
        int n = (int)read(fd, buf, sizeof buf);
        if (n < (int)sizeof(struct mgmt_hdr)) continue;
        struct mgmt_hdr h;
        memcpy(&h, buf, sizeof h);
        const uint8_t *d = buf + sizeof h;
        if ((h.opcode == MGMT_EV_CMD_COMPLETE || h.opcode == MGMT_EV_CMD_STATUS) &&
            h.len >= 3 && (d[0] | d[1] << 8) == op) {
            if (h.opcode == MGMT_EV_CMD_COMPLETE && rp && rlen) {
                size_t m = (size_t)(h.len - 3) < rlen ? (size_t)(h.len - 3) : rlen;
                memcpy(rp, d + 3, m);
            }
            /* une commande longue répond d'abord « en cours » (CMD_STATUS
             * succès) puis par CMD_COMPLETE : n'arrêter que sur le résultat */
            if (h.opcode == MGMT_EV_CMD_STATUS && d[2] == 0) continue;
            return d[2];
        }
        if (fd == mfd) handle_event(buf, n);
    }
}

static int simple(uint16_t op, uint8_t val)
{
    return cmd_sync(mfd, op, bt_index, &val, 1, NULL, 0, 3000);
}

/* ---- Clés de liaison ---------------------------------------------------- */
static void load_keys(void)
{
    int n = 0;
    for (struct dev *d = devs; d; d = d->next) n += d->paired;
    size_t len = 3 + (size_t)n * 25;
    uint8_t *cp = calloc(1, len);
    if (!cp) return;
    cp[1] = (uint8_t)n;
    cp[2] = (uint8_t)(n >> 8);
    uint8_t *k = cp + 3;
    for (struct dev *d = devs; d; d = d->next) {
        if (!d->paired) continue;
        memcpy(k, d->addr.b, 6);
        k[6] = BDADDR_BREDR;
        k[7] = d->key_type;
        memcpy(k + 8, d->key, 16);
        k[24] = d->pin_len;
        k += 25;
    }
    if (len <= 512) cmd_sync(mfd, MGMT_OP_LOAD_LINK_KEYS, bt_index, cp, (uint16_t)len, NULL, 0, 3000);
    else syslog(LOG_WARNING, "trop d'appareils appairés");
    free(cp);
}

/* ---- Contrôleur -------------------------------------------------------- */
static void setup_controller(void)
{
    uint8_t info[280];
    memset(info, 0, sizeof info);
    if (cmd_sync(mfd, MGMT_OP_READ_INFO, bt_index, NULL, 0, info, sizeof info, 3000)) {
        bt_index = -1;
        return;
    }
    memcpy(bt_local.b, info, 6);
    /* adresse (6), version (1), fabricant (2), réglages possibles (4), actuels (4) */
    uint32_t cur = info[13] | info[14] << 8 | info[15] << 16 | (uint32_t)info[16] << 24;
    bt_powered = !!(cur & MGMT_SETTING_POWERED);
    if (bt_powered) simple(MGMT_OP_SET_POWERED, 0);   /* réglages : contrôleur éteint */
    bt_powered = 0;
    simple(MGMT_OP_SET_IO_CAPABILITY, IO_CAP_DISPLAY_YESNO);
    simple(MGMT_OP_SET_SSP, 1);
    simple(MGMT_OP_SET_BONDABLE, 1);
    simple(MGMT_OP_SET_CONNECTABLE, 1);  /* les appareils connus peuvent revenir */
    uint8_t name[HCI_MAX_NAME_LENGTH + 1 + 11];
    memset(name, 0, sizeof name);
    snprintf((char *)name, HCI_MAX_NAME_LENGTH, "%s", bt_name);
    memcpy(name + HCI_MAX_NAME_LENGTH + 1, bt_name, strnlen(bt_name, 10));   /* nom court */
    cmd_sync(mfd, MGMT_OP_SET_LOCAL_NAME, bt_index, name, sizeof name, NULL, 0, 3000);
    uint8_t cls[2] = { 0x04, 0x07 << 2 };  /* audio/vidéo : baladeur */
    cmd_sync(mfd, MGMT_OP_SET_DEV_CLASS, bt_index, cls, 2, NULL, 0, 3000);
    load_keys();
    char a[18];
    ba2str(&bt_local, a);
    syslog(LOG_INFO, "contrôleur hci%d (%s)", bt_index, a);
}

/* Premier contrôleur présent (hci0 en général) */
void mgmt_init(void)
{
    need_index = 0;
    uint8_t rp[64];
    memset(rp, 0, sizeof rp);
    if (cmd_sync(mfd, MGMT_OP_READ_INDEX_LIST, MGMT_INDEX_NONE, NULL, 0, rp, sizeof rp, 3000))
        return;
    int n = rp[0] | rp[1] << 8;
    int idx = n > 0 ? (rp[2] | rp[3] << 8) : -1;
    if (idx == bt_index) return;
    bt_index = idx;
    bt_powered = bt_scanning = 0;
    if (bt_index >= 0) setup_controller();
}

int mgmt_power(int on)
{
    if (bt_index < 0) return -1;
    int r = simple(MGMT_OP_SET_POWERED, (uint8_t)!!on);
    if (r == 0) bt_powered = !!on;
    if (!on) bt_scanning = 0;
    return r;
}

int mgmt_scan(int on)
{
    if (bt_index < 0 || !bt_powered) return -1;
    uint8_t type = 1 << BDADDR_BREDR;    /* Bluetooth classique (casques, manettes) */
    int r = simple(on ? MGMT_OP_START_DISCOVERY : MGMT_OP_STOP_DISCOVERY, type);
    if (r == 0) bt_scanning = !!on;
    return r;
}

static uint8_t *addr_info(uint8_t *p, const bdaddr *a)
{
    memcpy(p, a->b, 6);
    p[6] = BDADDR_BREDR;
    return p + 7;
}

/* Réponse de l'utilisateur : code confirmé ou refusé ; « non » pendant
 * qu'un clavier attend son code annule le jumelage. */
void mgmt_confirm(int yes)
{
    uint8_t cp[7];
    addr_info(cp, &pairing.addr);
    if (pairing.active == 1)
        send_cmd(mfd, yes ? MGMT_OP_USER_CONFIRM_REPLY : MGMT_OP_USER_CONFIRM_NEG_REPLY,
                 bt_index, cp, 7);
    else if (pairing.active == 2 && !yes)
        send_cmd(mfd, MGMT_OP_CANCEL_PAIR_DEVICE, bt_index, cp, 7);
    pairing.active = 0;
}

int mgmt_disconnect(const bdaddr *a)
{
    uint8_t cp[7];
    addr_info(cp, a);
    return cmd_sync(mfd, MGMT_OP_DISCONNECT, bt_index, cp, 7, NULL, 0, 5000);
}

int mgmt_unpair(const bdaddr *a)
{
    uint8_t cp[8];
    addr_info(cp, a)[0] = 1;             /* et déconnecter */
    return cmd_sync(mfd, MGMT_OP_UNPAIR_DEVICE, bt_index, cp, 8, NULL, 0, 5000);
}

/* Appairage (bloquant, jusqu'à une minute : l'utilisateur peut devoir
 * confirmer un code). Sur son propre socket, appelé depuis une tâche ; les
 * événements (demande de confirmation, nouvelle clé) arrivent sur le socket
 * principal et sont traités par la boucle. */
int mgmt_pair(const bdaddr *a)
{
    int fd = mgmt_socket();
    if (fd < 0) return -1;
    uint8_t cp[8];
    addr_info(cp, a)[0] = IO_CAP_DISPLAY_YESNO;
    int r = cmd_sync(fd, MGMT_OP_PAIR_DEVICE, bt_index, cp, 8, NULL, 0, 60000);
    close(fd);
    return r == MGMT_STATUS_ALREADY_PAIRED ? 0 : r;
}

/* ---- Événements -------------------------------------------------------- */
static void parse_eir(struct dev *d, const uint8_t *e, int len)
{
    for (int i = 0; i + 1 < len && e[i]; i += e[i] + 1) {
        int l = e[i], t = e[i + 1];
        if (i + 1 + l > len) break;
        if (t == EIR_NAME_COMPLETE || (t == EIR_NAME_SHORT && !d->name[0]))
            dev_set_name(d, (const char *)e + i + 2, (size_t)l - 1);
        else if (t == EIR_CLASS_OF_DEV && l >= 4)
            d->cls = e[i + 2] | e[i + 3] << 8 | (uint32_t)e[i + 4] << 16;
    }
}

static void handle_event(const uint8_t *buf, int n)
{
    struct mgmt_hdr h;
    memcpy(&h, buf, sizeof h);
    const uint8_t *d = buf + sizeof h;
    int len = n - (int)sizeof h;
    if (len < (int)h.len) return;
    bdaddr a;
    if (len >= 6) memcpy(a.b, d, 6);

    switch (h.opcode) {
    case MGMT_EV_INDEX_ADDED:
    case MGMT_EV_INDEX_REMOVED:
        need_index = 1;
        return;
    }
    if (h.index != bt_index) return;
    switch (h.opcode) {
    case MGMT_EV_NEW_SETTINGS:
        if (len >= 4) {
            bt_powered = d[0] & MGMT_SETTING_POWERED;
            if (!bt_powered) bt_scanning = 0;
        }
        break;
    case MGMT_EV_DISCOVERING:
        if (len >= 2) bt_scanning = d[1];
        break;
    case MGMT_EV_DEVICE_FOUND:
        if (len >= 14 && d[6] == BDADDR_BREDR) {
            struct dev *v = dev_get(&a);
            if (!v) break;
            v->rssi = (int8_t)d[7];
            uint32_t flags = d[8] | d[9] << 8 | d[10] << 16 | (uint32_t)d[11] << 24;
            int el = d[12] | d[13] << 8;
            if (14 + el <= len) parse_eir(v, d + 14, el);
            v->seen = time(NULL);
            if (flags & MGMT_DEV_FOUND_CONFIRM_NAME) {
                uint8_t cp[8];
                addr_info(cp, &a)[0] = v->name[0] != 0;   /* sinon le noyau le demande */
                send_cmd(mfd, MGMT_OP_CONFIRM_NAME, bt_index, cp, 8);
            }
        }
        break;
    case MGMT_EV_NEW_LINK_KEY:
        if (len >= 26) {
            memcpy(a.b, d + 1, 6);
            struct dev *v = dev_get(&a);
            if (!v) break;
            v->paired = 1;
            v->key_type = d[8];
            memcpy(v->key, d + 9, 16);
            v->pin_len = d[25];
            store_save();
        }
        break;
    case MGMT_EV_DEVICE_CONNECTED:
        if (len >= 13) {
            struct dev *v = dev_get(&a);
            if (!v) break;
            v->acl = 1;
            int el = d[11] | d[12] << 8;
            if (13 + el <= len) parse_eir(v, d + 13, el);
        }
        break;
    case MGMT_EV_DEVICE_DISCONNECTED:
        if (len >= 7) {
            struct dev *v = dev_find(&a);
            if (v) v->acl = v->audio_up = v->hid_up = 0;
            a2dp_disconnected(&a);
            avrcp_disconnected(&a);
        }
        break;
    case MGMT_EV_PIN_CODE_REQUEST:      /* appareil ancien : code « 0000 » */
        if (len >= 7) {
            uint8_t cp[7 + 17];
            memset(cp, 0, sizeof cp);
            addr_info(cp, &a)[0] = 4;
            memcpy(cp + 8, "0000", 4);
            send_cmd(mfd, MGMT_OP_PIN_CODE_REPLY, bt_index, cp, sizeof cp);
        }
        break;
    case MGMT_EV_USER_CONFIRM_REQUEST:
        if (len >= 12) {
            uint32_t v = d[8] | d[9] << 8 | d[10] << 16 | (uint32_t)d[11] << 24;
            pairing.addr = a;
            pairing.code = v;
            pairing.active = 1;
            if (d[7]) mgmt_confirm(1);   /* « just works » (casque) : rien à vérifier */
        }
        break;
    case MGMT_EV_USER_PASSKEY_REQUEST:  /* l'iPod a un écran : il affiche, ne tape pas */
        if (len >= 7) send_cmd(mfd, 0x001F, bt_index, d, 7);
        break;
    case MGMT_EV_PASSKEY_NOTIFY:        /* clavier : code à taper dessus */
        if (len >= 11) {
            pairing.addr = a;
            pairing.code = d[7] | d[8] << 8 | d[9] << 16 | (uint32_t)d[10] << 24;
            pairing.active = 2;
        }
        break;
    case MGMT_EV_AUTH_FAILED:
        if (pairing.active && !memcmp(&pairing.addr, &a, 6)) pairing.active = 0;
        break;
    case MGMT_EV_DEVICE_UNPAIRED:
        if (len >= 7) {
            struct dev *v = dev_find(&a);
            if (v) v->paired = 0;
        }
        break;
    }
}

void mgmt_tick(void)
{
    if (need_index && mfd >= 0) mgmt_init();
}

void mgmt_event(void)
{
    uint8_t buf[1024];
    int n = (int)read(mfd, buf, sizeof buf);
    if (n >= (int)sizeof(struct mgmt_hdr)) handle_event(buf, n);
    if (need_index) mgmt_init();
}
