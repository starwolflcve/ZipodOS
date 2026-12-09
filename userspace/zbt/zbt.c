/*
 * zbt — service Bluetooth d'ipodOS (voir zbt.h).
 *
 *   zbt daemon          lance le service (au démarrage, par rcS)
 *   zbt status          état du Bluetooth
 *   zbt devices         appareils connus et trouvés
 *   zbt power on|off    allume ou éteint le Bluetooth
 *   zbt scan [on|off]   recherche les appareils alentour (30 s)
 *   zbt connect ADR     jumelle si besoin, puis connecte
 *   zbt disconnect ADR  déconnecte
 *   zbt forget ADR      oublie l'appareil (et sa clé)
 *   zbt confirm yes|no  répond à une demande de code
 *
 * Un fil principal surveille tout (contrôleur, connexions, son) ; les
 * opérations longues (appairage, connexion) passent par une tâche à part,
 * une à la fois, pour que le service réponde toujours à l'interface.
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>

#include "zbt.h"

#ifndef SOCK_CLOEXEC                     /* macOS (simulateur) */
#define SOCK_CLOEXEC 0
#endif
#ifndef LOG_PERROR
#define LOG_PERROR 0
#endif

struct dev *devs;
int bt_index = -1;
int bt_powered, bt_scanning, bt_want_power, bt_want_scan;
char bt_name[64] = "ipodOS";
bdaddr bt_local;
struct pending pairing;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t job_cv = PTHREAD_COND_INITIALIZER;
static int wake_pipe[2] = { -1, -1 };
static time_t scan_until;
static int job_busy;                     /* une tâche en cours */
static bdaddr job_addr;
static int job_pending;
static unsigned msg_seq;                 /* messages pour l'interface */
static char msg_text[160];

void zbt_lock(void) { pthread_mutex_lock(&mu); }
void zbt_unlock(void) { pthread_mutex_unlock(&mu); }

void zbt_wake(void)
{
    if (wake_pipe[1] >= 0 && write(wake_pipe[1], "", 1) < 0) {}
}

void notify(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg_text, sizeof msg_text, fmt, ap);
    va_end(ap);
    msg_seq++;
    syslog(LOG_INFO, "%s", msg_text);
}

/* ---- Adresses --------------------------------------------------------------- */
void ba2str(const bdaddr *a, char *s)
{
    sprintf(s, "%02X:%02X:%02X:%02X:%02X:%02X",
            a->b[5], a->b[4], a->b[3], a->b[2], a->b[1], a->b[0]);
}

int str2ba(const char *s, bdaddr *a)
{
    unsigned v[6];
    if (sscanf(s, "%2x:%2x:%2x:%2x:%2x:%2x", &v[5], &v[4], &v[3], &v[2], &v[1], &v[0]) != 6)
        return -1;
    for (int i = 0; i < 6; i++) a->b[i] = (uint8_t)v[i];
    return 0;
}

/* ---- Appareils ---------------------------------------------------------- */
struct dev *dev_find(const bdaddr *a)
{
    for (struct dev *d = devs; d; d = d->next)
        if (!memcmp(&d->addr, a, sizeof *a)) return d;
    return NULL;
}

struct dev *dev_get(const bdaddr *a)
{
    struct dev *d = dev_find(a);
    if (d) return d;
    d = calloc(1, sizeof *d);
    if (!d) return NULL;
    d->addr = *a;
    d->next = devs;
    devs = d;
    return d;
}

static void dev_free(struct dev *d)
{
    for (struct dev **p = &devs; *p; p = &(*p)->next) {
        if (*p == d) { *p = d->next; break; }
    }
    free(d->hid_desc);
    free(d);
}

void dev_set_name(struct dev *d, const char *name, size_t len)
{
    if (len >= sizeof d->name) len = sizeof d->name - 1;
    size_t j = 0;
    for (size_t i = 0; i < len && name[i]; i++)        /* une ligne, pas de tabulation */
        d->name[j++] = (name[i] == '\t' || name[i] == '\n' || name[i] == '\r') ? ' ' : name[i];
    d->name[j] = 0;
}

/* Type d'appareil, d'après sa classe (et à défaut ce qu'en dit SDP) */
enum kind dev_kind(const struct dev *d)
{
    int major = (d->cls >> 8) & 0x1f, minor = (d->cls >> 2) & 0x3f;
    switch (major) {
    case 1: return K_COMPUTER;
    case 2: return K_PHONE;
    case 4: return (minor == 5 || minor == 8) ? K_SPEAKER : K_HEADPHONES;
    case 5:
        if ((minor & 0x0f) == 1 || (minor & 0x0f) == 2) return K_GAMEPAD;
        if (minor & 0x10) return K_KEYBOARD;
        if (minor & 0x20) return K_MOUSE;
        return d->hid ? K_GAMEPAD : K_OTHER;
    }
    if (d->audio) return K_HEADPHONES;
    if (d->hid) return d->subclass & 0x40 ? K_KEYBOARD : d->subclass & 0x80 ? K_MOUSE : K_GAMEPAD;
    return K_OTHER;
}

static const char *kind_name[] = { "other", "headphones", "speaker", "gamepad", "keyboard",
                                   "mouse", "phone", "computer" };

static const char *state_name(const struct dev *d)
{
    if (d->busy) return d->paired ? "connecting" : "pairing";
    if (d->audio_up || d->hid_up || (d->acl && d->paired && !d->audio && !d->hid)) return "connected";
    return d->paired ? "paired" : "found";
}

/* ---- Mémoire : les appareils appairés et l'état du Bluetooth ----------- */
static void hex(FILE *f, const uint8_t *p, int n)
{
    for (int i = 0; i < n; i++) fprintf(f, "%02x", p[i]);
}

static int unhex(const char *s, uint8_t *p, int max)
{
    int n = 0;
    while (n < max && isxdigit((unsigned char)s[0]) && isxdigit((unsigned char)s[1])) {
        unsigned v;
        sscanf(s, "%2x", &v);
        p[n++] = (uint8_t)v;
        s += 2;
    }
    return n;
}

void store_save(void)
{
    char tmp[256];
    snprintf(tmp, sizeof tmp, "%s.tmp", ZBT_CONF);
    mkdir(IPOD_ROOT "/media/ipod/.ipod", 0755);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "# ipodOS : Bluetooth (fichier tenu par zbt)\npower=%d\n", bt_want_power);
    for (struct dev *d = devs; d; d = d->next) {
        if (!d->paired) continue;
        char a[18];
        ba2str(&d->addr, a);
        fprintf(f, "\n[%s]\nname=%s\nclass=%06x\nkey=", a, d->name, d->cls & 0xffffff);
        hex(f, d->key, 16);
        fprintf(f, "\nkeytype=%d\npinlen=%d\naudio=%d\nhid=%d\n", d->key_type, d->pin_len,
                d->audio, d->hid);
        if (d->hid_desc) {
            fprintf(f, "hiddesc=");
            hex(f, d->hid_desc, d->hid_len);
            fprintf(f, "\nvid=%04x\npid=%04x\nver=%04x\nsubclass=%02x\ncountry=%02x\n",
                    d->vid, d->pid, d->ver, d->subclass, d->country);
        }
    }
    if (fclose(f) == 0) rename(tmp, ZBT_CONF);
}

static void store_load(void)
{
    FILE *f = fopen(ZBT_CONF, "r");
    if (!f) return;
    static char l[8192];
    struct dev *d = NULL;
    while (fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0;
        bdaddr a;
        unsigned v;
        if (l[0] == '[' && str2ba(l + 1, &a) == 0) {
            d = dev_get(&a);
            if (d) d->paired = 1;
        } else if (!d) {
            if (sscanf(l, "power=%u", &v) == 1) bt_want_power = !!v;
        } else if (!strncmp(l, "name=", 5)) {
            dev_set_name(d, l + 5, strlen(l + 5));
        } else if (sscanf(l, "class=%x", &v) == 1) {
            d->cls = v;
        } else if (!strncmp(l, "key=", 4)) {
            unhex(l + 4, d->key, 16);
        } else if (sscanf(l, "keytype=%u", &v) == 1) {
            d->key_type = (uint8_t)v;
        } else if (sscanf(l, "pinlen=%u", &v) == 1) {
            d->pin_len = (uint8_t)v;
        } else if (sscanf(l, "audio=%u", &v) == 1) {
            d->audio = !!v;
        } else if (sscanf(l, "hid=%u", &v) == 1) {
            d->hid = !!v;
        } else if (!strncmp(l, "hiddesc=", 8)) {
            int n = (int)strlen(l + 8) / 2;
            free(d->hid_desc);
            d->hid_desc = malloc(n ? n : 1);
            d->hid_len = d->hid_desc ? unhex(l + 8, d->hid_desc, n) : 0;
        } else if (sscanf(l, "vid=%x", &v) == 1) {
            d->vid = (uint16_t)v;
        } else if (sscanf(l, "pid=%x", &v) == 1) {
            d->pid = (uint16_t)v;
        } else if (sscanf(l, "ver=%x", &v) == 1) {
            d->ver = (uint16_t)v;
        } else if (sscanf(l, "subclass=%x", &v) == 1) {
            d->subclass = (uint8_t)v;
        } else if (sscanf(l, "country=%x", &v) == 1) {
            d->country = (uint8_t)v;
        }
    }
    fclose(f);
}

/* ---- zmusic ------------------------------------------------------------- */
int zmusic_cmd(const char *cmd)
{
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    strcpy(a.sun_path, ZBT_ZMUSIC_SOCK);
    if (s < 0) return -1;
    struct timeval tv = { 2, 0 };
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    int ok = connect(s, (void *)&a, sizeof a) == 0 &&
             write(s, cmd, strlen(cmd)) >= 0 && write(s, "\n", 1) == 1;
    char b[256];
    while (ok && read(s, b, sizeof b) > 0) {}
    close(s);
    return ok ? 0 : -1;
}

/* ---- Tâche : jumeler et connecter -------------------------------------- */
static void do_connect(const bdaddr *a)
{
    zbt_lock();
    struct dev *d = dev_get(a);
    if (!d) { zbt_unlock(); return; }
    d->busy = 1;
    int paired = d->paired;
    char name[64];
    snprintf(name, sizeof name, "%s", d->name[0] ? d->name : "l'appareil");
    zbt_unlock();
    zbt_wake();                           /* la boucle arrête la recherche */

    if (!paired) {
        int r = mgmt_pair(a);
        zbt_lock();
        pairing.active = 0;
        if (r == 0) d->paired = 1;
        else notify("Impossible de jumeler «\u00a0%s\u00a0»", name);
        paired = d->paired;
        if (!paired) d->busy = 0;
        zbt_unlock();
        if (!paired) return;
    }
    /* ce que propose l'appareil, la première fois */
    zbt_lock();
    int known = d->audio || (d->hid && d->hid_desc);
    zbt_unlock();
    if (!known) {
        struct sdp_info in;
        int r = sdp_query(a, &in);
        zbt_lock();
        if (r == 0) {
            d->audio = in.audio_sink;
            d->hid = in.hid;
            if (in.hid_desc) {
                free(d->hid_desc);
                d->hid_desc = in.hid_desc;
                d->hid_len = in.hid_len;
                d->subclass = in.subclass;
                d->country = in.country;
                d->vid = in.vid; d->pid = in.pid; d->ver = in.ver;
            }
        } else {                          /* sans réponse : d'après la classe */
            enum kind k = dev_kind(d);
            d->audio = k == K_HEADPHONES || k == K_SPEAKER;
        }
        store_save();
        zbt_unlock();
    }
    int r = 0;
    zbt_lock();
    int audio = d->audio, hid = d->hid && d->hid_desc;
    zbt_unlock();
    if (audio) r = a2dp_connect(d);
    else if (hid) r = hid_connect(d);
    zbt_lock();
    if (r) notify("Impossible de se connecter à «\u00a0%s\u00a0»", name);
    else if (!audio && !hid) notify("«\u00a0%s\u00a0» est jumelé", name);
    d->busy = 0;
    zbt_unlock();
}

static void *job_thread(void *arg)
{
    (void)arg;
    for (;;) {
        zbt_lock();
        while (!job_pending) pthread_cond_wait(&job_cv, &mu);
        bdaddr a = job_addr;
        job_pending = 0;
        job_busy = 1;
        zbt_unlock();
        do_connect(&a);
        zbt_lock();
        job_busy = 0;
        zbt_unlock();
        zbt_wake();
    }
    return NULL;
}

int job_connect(const bdaddr *a)
{
    if (job_busy || job_pending) return -1;
    job_addr = *a;
    job_pending = 1;
    pthread_cond_signal(&job_cv);
    return 0;
}

/* ---- État voulu ↔ état du contrôleur ----------------------------------- */
static time_t retry_at;

static void maintain(void)
{
    time_t now = time(NULL);
    mgmt_tick();
    if (bt_index < 0 || now < retry_at) return;
    if (bt_want_power != bt_powered) {
        if (mgmt_power(bt_want_power)) retry_at = now + 5;
        if (!bt_powered)
            for (struct dev *d = devs; d; d = d->next) {
                if (d->acl || d->audio_up) a2dp_disconnected(&d->addr);
                d->acl = d->audio_up = d->hid_up = 0;
            }
    }
    if (bt_want_scan && now > scan_until) bt_want_scan = 0;
    int scan = bt_want_scan && bt_powered && !job_busy && !job_pending;
    if (scan && !bt_scanning) { if (mgmt_scan(1)) retry_at = now + 3; }
    else if (!scan && bt_scanning) mgmt_scan(0);
    /* appareils trouvés il y a longtemps (et jamais jumelés) : oubliés */
    for (struct dev *d = devs, *n; d; d = n) {
        n = d->next;
        if (!d->paired && !d->busy && !d->acl && now - d->seen > 120) dev_free(d);
    }
}

/* ---- Commandes ---------------------------------------------------------- */
static void out(FILE *f, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
}

static void command(char *line, FILE *f)
{
    char *argv[4] = { 0 };
    int argc = 0;
    for (char *t = strtok(line, " \t\r\n"); t && argc < 4; t = strtok(NULL, " \t\r\n"))
        argv[argc++] = t;
    if (!argc) return;
    const char *c = argv[0];
    bdaddr a;
    int has_addr = argc > 1 && str2ba(argv[1], &a) == 0;

    if (!strcmp(c, "status")) {
        int n = 0;
        for (struct dev *d = devs; d; d = d->next) n += !strcmp(state_name(d), "connected");
        char ad[18];
        ba2str(&bt_local, ad);
        out(f, "adapter=%d\npowered=%d\nscanning=%d\nname=%s\naddress=%s\nconnected=%d\n"
               "audio=%d\nmsg=%u %s\n", bt_index >= 0, bt_powered, bt_scanning,
            bt_name, bt_index >= 0 ? ad : "", n, a2dp_active(), msg_seq, msg_text);
        if (pairing.active) {
            struct dev *d = dev_find(&pairing.addr);
            out(f, "pairing=%s %06u %s\n", pairing.active == 1 ? "confirm" : "type",
                (unsigned)(pairing.code % 1000000), d && d->name[0] ? d->name : "Appareil");
        }
    } else if (!strcmp(c, "devices")) {
        for (struct dev *d = devs; d; d = d->next) {
            char ad[18];
            ba2str(&d->addr, ad);
            out(f, "%s\t%s\t%s\t%s\n", ad, kind_name[dev_kind(d)], state_name(d),
                d->name[0] ? d->name : ad);
        }
    } else if (!strcmp(c, "power") && argc > 1) {
        bt_want_power = !strcmp(argv[1], "on");
        store_save();
        retry_at = 0;
        maintain();
        out(f, "powered=%d\n", bt_powered);
    } else if (!strcmp(c, "scan")) {
        bt_want_scan = argc < 2 || strcmp(argv[1], "off");
        scan_until = time(NULL) + 30;
        retry_at = 0;
        maintain();
        out(f, "scanning=%d\n", bt_want_scan);
    } else if (!strcmp(c, "connect") && has_addr) {
        if (bt_index < 0 || !bt_powered) out(f, "error Bluetooth désactivé\n");
        else if (job_connect(&a)) out(f, "error occupé\n");
        else {
            struct dev *d = dev_get(&a);
            if (d) d->busy = 1;            /* « connexion… » tout de suite */
            out(f, "ok\n");
        }
    } else if (!strcmp(c, "disconnect") && has_addr) {
        a2dp_disconnected(&a);
        avrcp_disconnected(&a);
        struct dev *d = dev_find(&a);
        if (d && d->acl) mgmt_disconnect(&a);
        if (d) d->audio_up = d->hid_up = 0;
        out(f, "ok\n");
    } else if (!strcmp(c, "forget") && has_addr) {
        struct dev *d = dev_find(&a);
        a2dp_disconnected(&a);
        avrcp_disconnected(&a);
        if (bt_index >= 0) mgmt_unpair(&a);
        if (d && !d->busy) dev_free(d);
        store_save();
        out(f, "ok\n");
    } else if (!strcmp(c, "confirm") && argc > 1) {
        mgmt_confirm(!strcmp(argv[1], "yes"));
        out(f, "ok\n");
    } else {
        out(f, "error commande inconnue : %s\n", c);
    }
}

/* ---- Boucle principale -------------------------------------------------- */
enum { T_MGMT, T_WAKE, T_CTRL, T_L2, T_SDPC, T_A2DP, T_AVRCP };

static int ctrl_listen(void)
{
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    strcpy(a.sun_path, ZBT_SOCK);
    unlink(ZBT_SOCK);
    if (s < 0 || bind(s, (void *)&a, sizeof a) || listen(s, 8)) {
        perror("zbt: " ZBT_SOCK);
        return -1;
    }
    chmod(ZBT_SOCK, 0666);
    return s;
}

static void ctrl_client(int ls)
{
    int c = accept(ls, NULL, NULL);
    if (c < 0) return;
    fcntl(c, F_SETFD, FD_CLOEXEC);
    struct timeval tv = { 2, 0 };
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    FILE *f = fdopen(c, "r+");
    if (!f) { close(c); return; }
    char line[256];
    if (fgets(line, sizeof line, f)) {
        fflush(f);
        command(line, f);
    }
    fclose(f);
}

static int daemon_main(void)
{
    openlog("zbt", LOG_PID, LOG_DAEMON);
    signal(SIGPIPE, SIG_IGN);
    if (pipe(wake_pipe) == 0) {
        fcntl(wake_pipe[0], F_SETFL, O_NONBLOCK);
        fcntl(wake_pipe[1], F_SETFL, O_NONBLOCK);
    }
    store_load();
    int ls = ctrl_listen();
    if (ls < 0) return 1;
    if (mgmt_open() < 0) syslog(LOG_WARNING, "pas de Bluetooth dans le noyau");
    zbt_lock();
    mgmt_init();
    zbt_unlock();
    pthread_t th;
    pthread_create(&th, NULL, job_thread, NULL);

    /* services ouverts aux appareils (le noyau vérifie le chiffrement) */
    static const struct { int psm, sec; } srv[] = {
        { PSM_SDP, SEC_LOW }, { PSM_AVDTP, SEC_MEDIUM }, { PSM_AVCTP, SEC_MEDIUM },
        { PSM_HIDC, SEC_MEDIUM }, { PSM_HIDI, SEC_MEDIUM },
    };
    int lfd[5] = { -1, -1, -1, -1, -1 };
    int sdpc[4] = { -1, -1, -1, -1 };
    time_t sdpt[4] = { 0 };

    for (;;) {
        struct pollfd p[48];
        int type[48], idx[48], n = 0;
        zbt_lock();
        for (int i = 0; i < 5; i++)
            if (lfd[i] < 0) lfd[i] = l2_listen(srv[i].psm, srv[i].sec);
        if (mgmt_fd() >= 0) { p[n] = (struct pollfd){ mgmt_fd(), POLLIN, 0 }; type[n++] = T_MGMT; }
        p[n] = (struct pollfd){ wake_pipe[0], POLLIN, 0 }; type[n++] = T_WAKE;
        p[n] = (struct pollfd){ ls, POLLIN, 0 }; type[n++] = T_CTRL;
        for (int i = 0; i < 5; i++)
            if (lfd[i] >= 0) { p[n] = (struct pollfd){ lfd[i], POLLIN, 0 }; idx[n] = i; type[n++] = T_L2; }
        for (int i = 0; i < 4; i++)
            if (sdpc[i] >= 0) { p[n] = (struct pollfd){ sdpc[i], POLLIN, 0 }; idx[n] = i; type[n++] = T_SDPC; }
        int a0 = n, na = a2dp_poll(p + n, 8);
        for (int i = 0; i < na; i++) type[n++] = T_A2DP;
        int r0 = n, nr = avrcp_poll(p + n, 4);
        for (int i = 0; i < nr; i++) type[n++] = T_AVRCP;
        int timeout = a2dp_timeout();
        if (timeout < 0 || timeout > 1000) timeout = 1000;
        zbt_unlock();

        poll(p, n, timeout);

        zbt_lock();
        for (int i = 0; i < n; i++) {
            if (!p[i].revents) continue;
            bdaddr from;
            switch (type[i]) {
            case T_MGMT:
                mgmt_event();
                break;
            case T_WAKE: {
                char b[64];
                while (read(wake_pipe[0], b, sizeof b) > 0) {}
                break;
            }
            case T_CTRL:
                ctrl_client(ls);
                break;
            case T_L2: {
                int fd = l2_accept(lfd[idx[i]], &from);
                if (fd < 0) break;
                int psm = srv[idx[i]].psm;
                if (psm == PSM_SDP) {
                    int k;
                    for (k = 0; k < 4 && sdpc[k] >= 0; k++) {}
                    if (k == 4) { k = 0; close(sdpc[0]); }
                    sdpc[k] = fd;
                    sdpt[k] = time(NULL);
                } else if (psm == PSM_AVDTP) a2dp_incoming(fd, &from);
                else if (psm == PSM_AVCTP) avrcp_incoming(fd, &from);
                else hid_incoming(fd, psm, &from);
                break;
            }
            case T_SDPC: {
                int k = idx[i];
                if (p[i].revents & (POLLHUP | POLLERR)) { close(sdpc[k]); sdpc[k] = -1; }
                else sdp_server(sdpc[k]);
                break;
            }
            }
        }
        a2dp_events(p + a0, na);
        avrcp_events(p + r0, nr);
        a2dp_tick();
        time_t now = time(NULL);
        for (int k = 0; k < 4; k++)       /* l'appareil oublie parfois de raccrocher */
            if (sdpc[k] >= 0 && now - sdpt[k] > 30) { close(sdpc[k]); sdpc[k] = -1; }
        maintain();
        zbt_unlock();
    }
}

/* ---- Client ------------------------------------------------------------- */
static int request(const char *cmd)
{
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    strcpy(a.sun_path, ZBT_SOCK);
    if (s < 0 || connect(s, (void *)&a, sizeof a)) {
        fprintf(stderr, "zbt : le service ne répond pas (zbt daemon)\n");
        return 1;
    }
    if (write(s, cmd, strlen(cmd)) < 0 || write(s, "\n", 1) < 0) return 1;
    char b[4096];
    ssize_t n;
    int err = 0;
    while ((n = read(s, b, sizeof b)) > 0) {
        if (!strncmp(b, "error", 5)) err = 1;
        fwrite(b, 1, n, stdout);
    }
    close(s);
    return err;
}

static int usage(void)
{
    puts("Usage : zbt COMMANDE\n"
         "  status              état du Bluetooth\n"
         "  devices             appareils (adresse, type, état, nom)\n"
         "  power on|off        allumer ou éteindre le Bluetooth\n"
         "  scan [on|off]       rechercher les appareils alentour (30 s)\n"
         "  connect ADRESSE     jumeler si besoin, puis connecter\n"
         "  disconnect ADRESSE  déconnecter\n"
         "  forget ADRESSE      oublier l'appareil\n"
         "  confirm yes|no      accepter ou refuser le code de jumelage\n"
         "  daemon              lancer le service");
    return 1;
}

int main(int argc, char **argv)
{
    if (argc < 2) return usage();
    if (!strcmp(argv[1], "daemon")) return daemon_main();
    if (!strcmp(argv[1], "-h") || !strcmp(argv[1], "--help") || !strcmp(argv[1], "aide")) return usage();
    char cmd[256] = "";
    for (int i = 1; i < argc; i++) {
        if (strlen(cmd) + strlen(argv[i]) + 2 > sizeof cmd) break;
        if (i > 1) strcat(cmd, " ");
        strcat(cmd, argv[i]);
    }
    return request(cmd);
}
