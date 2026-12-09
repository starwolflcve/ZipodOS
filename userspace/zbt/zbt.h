/*
 * zbt — service Bluetooth d'ipodOS.
 *
 * Le noyau fait l'essentiel (contrôleur HCI, L2CAP, appairage, HID) ; zbt le
 * pilote par l'API de gestion (mgmt) et ajoute ce qui se passe en espace
 * utilisateur :
 *   - appairage et connexion des appareils, mémorisés d'un démarrage à
 *     l'autre (clés de liaison) ;
 *   - écouteurs et enceintes : A2DP (son en SBC), boutons du casque (AVRCP) ;
 *   - manettes, claviers, souris : HID, remis au noyau (HIDP) qui en fait des
 *     périphériques d'entrée ordinaires (/dev/input/event*) ;
 *   - SDP, l'annuaire des services, dans les deux sens.
 *
 * Il se pilote comme zmusic : une ligne de commande sur /run/zbt.sock, une
 * réponse texte (voir « zbt aide »). zmusic envoie son son sur
 * /run/zbt-audio.sock quand un casque est connecté.
 */
#ifndef ZBT_H
#define ZBT_H

#include <poll.h>
#include <stdint.h>
#include <stddef.h>
#include <time.h>

#ifndef IPOD_ROOT
#define IPOD_ROOT ""
#endif
#define ZBT_SOCK        IPOD_ROOT "/run/zbt.sock"
#define ZBT_AUDIO_SOCK  IPOD_ROOT "/run/zbt-audio.sock"
#define ZBT_ZMUSIC_SOCK IPOD_ROOT "/run/zmusic.sock"
#define ZBT_CONF        IPOD_ROOT "/media/ipod/.ipod/bluetooth.conf"

/* ---- Appareils ------------------------------------------------------------ */
typedef struct { uint8_t b[6]; } bdaddr;     /* ordre du noyau : b[0] = octet faible */

enum kind { K_OTHER, K_HEADPHONES, K_SPEAKER, K_GAMEPAD, K_KEYBOARD, K_MOUSE,
            K_PHONE, K_COMPUTER };

enum dstate { D_FOUND, D_PAIRED, D_CONNECTING, D_CONNECTED };

struct dev {
    bdaddr addr;
    char name[64];
    uint32_t cls;                /* classe d'appareil (24 bits) */
    int8_t rssi;
    time_t seen;                 /* dernière apparition dans une recherche */
    int paired;                  /* clé de liaison connue */
    uint8_t key[16], key_type, pin_len;
    int audio, hid;              /* services trouvés (SDP) ou supposés (classe) */
    int acl;                     /* liaison radio établie */
    int busy;                    /* appairage ou connexion en cours */
    int audio_up, hid_up;        /* profil en service */
    /* HID : descripteur de rapports et identité, gardés pour les reconnexions */
    uint8_t *hid_desc;
    int hid_len;
    uint16_t vid, pid, ver;
    uint8_t subclass, country;
    struct dev *next;
};

/* ---- État partagé (zbt.c) ------------------------------------------------- */
extern struct dev *devs;
extern int bt_index;             /* contrôleur utilisé, -1 : aucun */
extern int bt_powered, bt_scanning, bt_want_power, bt_want_scan;
extern char bt_name[64];
extern bdaddr bt_local;

struct dev *dev_find(const bdaddr *a);
struct dev *dev_get(const bdaddr *a);            /* trouve ou crée */
enum kind dev_kind(const struct dev *d);
void dev_set_name(struct dev *d, const char *name, size_t len);
void store_save(void);
void notify(const char *fmt, ...);               /* message pour l'interface */
void zbt_lock(void);
void zbt_unlock(void);
void zbt_wake(void);                             /* réveille la boucle principale */
void ba2str(const bdaddr *a, char *s);           /* « AA:BB:CC:DD:EE:FF » */
int str2ba(const char *s, bdaddr *a);
int zmusic_cmd(const char *cmd);                 /* commande au lecteur de musique */

/* Appairage en attente d'une réponse de l'utilisateur (ou d'un code à
 * afficher pour un clavier) */
extern struct pending {
    int active;                  /* 0, 1 : confirmer le code, 2 : taper le code */
    bdaddr addr;
    uint32_t code;
} pairing;

/* ---- Contrôleur : API de gestion du noyau (mgmt.c) ------------------------ */
int mgmt_open(void);                             /* socket principal, ou -1 */
void mgmt_init(void);                            /* trouve le contrôleur */
void mgmt_event(void);                           /* lit un événement */
void mgmt_tick(void);                            /* chaque tour de boucle */
int mgmt_fd(void);
int mgmt_power(int on);
int mgmt_scan(int on);
void mgmt_confirm(int yes);                      /* réponse à pairing */
int mgmt_disconnect(const bdaddr *a);
int mgmt_unpair(const bdaddr *a);
int mgmt_pair(const bdaddr *a);                  /* bloquant : à appeler d'une tâche */

/* ---- Tâches longues (connexion, appairage), une à la fois (zbt.c) --------- */
int job_connect(const bdaddr *a);

/* ---- L2CAP (l2cap.c) ------------------------------------------------------ */
#define PSM_SDP    0x0001
#define PSM_HIDC   0x0011
#define PSM_HIDI   0x0013
#define PSM_AVCTP  0x0017
#define PSM_AVDTP  0x0019
int l2_listen(int psm, int sec);
int l2_accept(int lfd, bdaddr *from);
int l2_connect(const bdaddr *a, int psm, int sec, int timeout_ms);
int l2_omtu(int fd);
int recv_timeout(int fd, void *buf, size_t n, int ms);
#define SEC_LOW    1             /* SDP */
#define SEC_MEDIUM 2             /* chiffré (HID, A2DP) */

/* ---- SDP (sdp.c) ---------------------------------------------------------- */
struct sdp_info {
    int audio_sink;              /* service « Audio Sink » (A2DP) */
    int hid;                     /* service HID */
    uint8_t *hid_desc;
    int hid_len;
    uint8_t subclass, country;
    uint16_t vid, pid, ver;      /* « Device ID » (PnP) */
};
int sdp_query(const bdaddr *a, struct sdp_info *info);
void sdp_server(int fd);                         /* une requête reçue */

/* ---- HID (hid.c) ---------------------------------------------------------- */
int hid_connect(struct dev *d);                  /* bloquant */
void hid_incoming(int fd, int psm, const bdaddr *from);

/* ---- A2DP et AVRCP (a2dp.c, avrcp.c) -------------------------------------- */
int a2dp_connect(struct dev *d);                 /* bloquant : ouvre le flux */
void a2dp_incoming(int fd, const bdaddr *from);  /* AVDTP ouvert par le casque */
void a2dp_disconnected(const bdaddr *a);
int a2dp_poll(struct pollfd *p, int max);        /* descripteurs à surveiller */
void a2dp_events(struct pollfd *p, int n);
int a2dp_timeout(void);                          /* ms avant le prochain paquet */
void a2dp_tick(void);
int a2dp_active(void);
void avrcp_incoming(int fd, const bdaddr *from);
int avrcp_poll(struct pollfd *p, int max);
void avrcp_events(struct pollfd *p, int n);
void avrcp_disconnected(const bdaddr *a);

#endif
