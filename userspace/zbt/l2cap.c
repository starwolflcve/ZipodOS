/*
 * zbt : canaux L2CAP (connexions orientées, comme des sockets TCP).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "bt.h"
#include "zbt.h"

static int l2_socket(int sec)
{
    int fd = socket(AF_BLUETOOTH, SOCK_SEQPACKET | SOCK_CLOEXEC, BTPROTO_L2CAP);
    if (fd < 0) return -1;
    struct bt_security s = { .level = (uint8_t)sec };
    setsockopt(fd, SOL_BLUETOOTH, BT_SECURITY, &s, sizeof s);
    return fd;
}

static void l2_addr(struct sockaddr_l2 *a, const bdaddr *ba, int psm)
{
    memset(a, 0, sizeof *a);
    a->l2_family = AF_BLUETOOTH;
    a->l2_psm = (uint16_t)psm;             /* ARM et x86 : petit-boutiste */
    if (ba) memcpy(a->l2_bdaddr, ba->b, 6);
    a->l2_bdaddr_type = BDADDR_BREDR;
}

/* Écoute d'un service (PSM), pour les connexions venant des appareils */
int l2_listen(int psm, int sec)
{
    int fd = l2_socket(sec);
    if (fd < 0) return -1;
    struct sockaddr_l2 a;
    l2_addr(&a, NULL, psm);
    if (bind(fd, (void *)&a, sizeof a) || listen(fd, 4)) {
        close(fd);
        return -1;
    }
    return fd;
}

int l2_accept(int lfd, bdaddr *from)
{
    struct sockaddr_l2 a;
    socklen_t n = sizeof a;
    int fd = accept4(lfd, (void *)&a, &n, SOCK_CLOEXEC);
    if (fd >= 0 && from) memcpy(from->b, a.l2_bdaddr, 6);
    return fd;
}

/* Connexion à un service de l'appareil, en au plus timeout_ms */
int l2_connect(const bdaddr *ba, int psm, int sec, int timeout_ms)
{
    int fd = l2_socket(sec);
    if (fd < 0) return -1;
    struct sockaddr_l2 a;
    l2_addr(&a, NULL, 0);
    bind(fd, (void *)&a, sizeof a);
    l2_addr(&a, ba, psm);
    int fl = fcntl(fd, F_GETFL);
    fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    if (connect(fd, (void *)&a, sizeof a) && errno != EINPROGRESS) goto fail;
    struct pollfd p = { .fd = fd, .events = POLLOUT };
    if (poll(&p, 1, timeout_ms) != 1) { errno = ETIMEDOUT; goto fail; }
    int err = 0;
    socklen_t n = sizeof err;
    getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &n);
    if (err) { errno = err; goto fail; }
    fcntl(fd, F_SETFL, fl);
    return fd;
fail:
    close(fd);
    return -1;
}

/* Taille maximale d'un paquet vers l'appareil */
int l2_omtu(int fd)
{
    struct l2cap_options o;
    socklen_t n = sizeof o;
    if (getsockopt(fd, SOL_L2CAP, L2CAP_OPTIONS, &o, &n) == 0 && o.omtu) return o.omtu;
    return 672;                            /* valeur par défaut de L2CAP */
}

int recv_timeout(int fd, void *buf, size_t n, int ms)
{
    struct pollfd p = { .fd = fd, .events = POLLIN };
    int r = poll(&p, 1, ms);
    if (r <= 0) { if (!r) errno = ETIMEDOUT; return -1; }
    return (int)recv(fd, buf, n, 0);
}
