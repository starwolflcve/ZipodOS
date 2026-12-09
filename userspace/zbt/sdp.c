/*
 * zbt : SDP, l'annuaire des services Bluetooth.
 *
 * Client : on demande à l'appareil ce qu'il sait faire (casque A2DP ?
 * appareil HID, et alors son descripteur de rapports ? identité USB ?).
 * Serveur : on annonce ce que l'iPod sait faire (source A2DP et cible AVRCP),
 * ce que certains casques vérifient avant d'accepter le son ou de renvoyer
 * leurs boutons.
 *
 * Les données SDP sont des « éléments » : un octet type/taille, puis la
 * valeur ; les séquences (DES) en contiennent d'autres.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "zbt.h"

enum { DE_NIL, DE_UINT, DE_INT, DE_UUID, DE_TEXT, DE_BOOL, DE_SEQ, DE_ALT, DE_URL };

/* Lit un élément : type, début et longueur de la valeur. NULL si tronqué. */
static const uint8_t *de_read(const uint8_t *p, const uint8_t *end, int *type,
                              const uint8_t **val, uint32_t *len)
{
    if (p >= end) return NULL;
    int t = p[0] >> 3, s = p[0] & 7;
    p++;
    uint32_t n;
    if (t == DE_NIL) n = 0;
    else if (s < 5) n = 1u << s;
    else {
        int k = 1 << (s - 5);              /* 1, 2 ou 4 octets de longueur */
        if (end - p < k) return NULL;
        n = 0;
        for (int i = 0; i < k; i++) n = n << 8 | p[i];
        p += k;
    }
    if ((uint32_t)(end - p) < n) return NULL;
    *type = t;
    *val = p;
    *len = n;
    return p + n;
}

static uint32_t de_uint(const uint8_t *v, uint32_t len)
{
    uint32_t x = 0;
    for (uint32_t i = 0; i < len && i < 4; i++) x = x << 8 | v[i];
    return x;
}

/* UUID 16 bits, ou 0 (UUID 128 bits sur la base Bluetooth ramenés à 16) */
static const uint8_t base_uuid[12] = { 0x00, 0x00, 0x10, 0x00, 0x80, 0x00,
                                       0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB };
static uint32_t de_uuid(const uint8_t *v, uint32_t len)
{
    if (len == 2 || len == 4) return de_uint(v, len);
    if (len == 16 && !memcmp(v + 4, base_uuid, 12)) return de_uint(v, 4);
    return 0;
}

/* ==== Client ============================================================= */
struct buf { uint8_t *p; size_t n, cap; };

static int buf_add(struct buf *b, const void *d, size_t n)
{
    if (b->n + n > b->cap) {
        size_t c = b->cap ? b->cap * 2 : 1024;
        while (c < b->n + n) c *= 2;
        uint8_t *q = realloc(b->p, c);
        if (!q) return -1;
        b->p = q;
        b->cap = c;
    }
    memcpy(b->p + b->n, d, n);
    b->n += n;
    return 0;
}

/* Demande « service + attributs » (avec la suite si la réponse est longue) ;
 * renvoie dans out la liste des enregistrements trouvés */
static int search_attr(int fd, uint16_t uuid, uint16_t first, uint16_t last, struct buf *out)
{
    static uint16_t tid;
    uint8_t cont[17] = { 0 };
    out->n = 0;
    for (int round = 0; round < 32; round++) {
        uint8_t q[64];
        int n = 5;
        q[0] = 0x06;
        tid++;
        q[1] = tid >> 8; q[2] = tid & 0xff;
        uint8_t pat[] = { 0x35, 0x03, 0x19, uuid >> 8, uuid & 0xff,
                          0x02, 0x00,                  /* au plus 512 octets à la fois */
                          0x35, 0x05, 0x0A, first >> 8, first & 0xff, last >> 8, last & 0xff };
        memcpy(q + n, pat, sizeof pat);
        n += sizeof pat;
        memcpy(q + n, cont, 1 + cont[0]);
        n += 1 + cont[0];
        q[3] = (uint8_t)((n - 5) >> 8);
        q[4] = (uint8_t)(n - 5);
        if (send(fd, q, n, 0) != n) return -1;
        uint8_t r[1024];
        int m = recv_timeout(fd, r, sizeof r, 5000);
        if (m < 7 || r[0] != 0x07) return -1;
        int cnt = r[5] << 8 | r[6];
        if (7 + cnt + 1 > m) return -1;
        if (buf_add(out, r + 7, cnt)) return -1;
        int cl = r[7 + cnt];
        if (cl > 16 || 7 + cnt + 1 + cl > m) return -1;
        if (!cl) return 0;
        memcpy(cont, r + 7 + cnt, 1 + cl);
    }
    return -1;
}

/* Parcourt les enregistrements : appelle fn(id, élément) pour chaque attribut */
typedef void (*attr_fn)(uint16_t id, int type, const uint8_t *v, uint32_t len, void *ctx);

static void each_attr(const struct buf *b, attr_fn fn, void *ctx)
{
    int t;
    const uint8_t *v, *p = b->p, *end = b->p + b->n;
    uint32_t len;
    if (!(p = de_read(p, end, &t, &v, &len)) || t != DE_SEQ) return;
    const uint8_t *rp = v, *rend = v + len;
    while (rp < rend) {                    /* enregistrements */
        const uint8_t *av;
        uint32_t alen;
        if (!(rp = de_read(rp, rend, &t, &av, &alen)) || t != DE_SEQ) return;
        const uint8_t *ap = av, *aend = av + alen;
        while (ap < aend) {                /* paires identifiant, valeur */
            const uint8_t *iv, *vv;
            uint32_t il, vl;
            int it, vt;
            if (!(ap = de_read(ap, aend, &it, &iv, &il)) || it != DE_UINT) return;
            const uint8_t *vstart = ap;
            if (!(ap = de_read(ap, aend, &vt, &vv, &vl))) return;
            (void)vstart;
            fn((uint16_t)de_uint(iv, il), vt, vv, vl, ctx);
        }
    }
}

static void hid_attr(uint16_t id, int type, const uint8_t *v, uint32_t len, void *ctx)
{
    struct sdp_info *in = ctx;
    in->hid = 1;
    if (id == 0x0202 && type == DE_UINT) in->subclass = (uint8_t)de_uint(v, len);
    else if (id == 0x0203 && type == DE_UINT) in->country = (uint8_t)de_uint(v, len);
    else if (id == 0x0206 && type == DE_SEQ) {
        /* DES { DES { uint8 0x22 (rapport), texte : le descripteur } } */
        int t;
        const uint8_t *iv, *p, *end = v + len;
        uint32_t il;
        for (p = v; p && p < end;) {
            if (!(p = de_read(p, end, &t, &iv, &il)) || t != DE_SEQ) break;
            const uint8_t *q = iv, *qe = iv + il, *kv, *dv;
            uint32_t kl, dl;
            int kt, dt;
            if (!(q = de_read(q, qe, &kt, &kv, &kl)) || !de_read(q, qe, &dt, &dv, &dl)) continue;
            if (kt == DE_UINT && de_uint(kv, kl) == 0x22 && dt == DE_TEXT && !in->hid_desc) {
                in->hid_desc = malloc(dl);
                if (in->hid_desc) { memcpy(in->hid_desc, dv, dl); in->hid_len = (int)dl; }
            }
        }
    }
}

static void pnp_attr(uint16_t id, int type, const uint8_t *v, uint32_t len, void *ctx)
{
    struct sdp_info *in = ctx;
    if (type != DE_UINT) return;
    if (id == 0x0201) in->vid = (uint16_t)de_uint(v, len);
    else if (id == 0x0202) in->pid = (uint16_t)de_uint(v, len);
    else if (id == 0x0203) in->ver = (uint16_t)de_uint(v, len);
}

static void any_attr(uint16_t id, int type, const uint8_t *v, uint32_t len, void *ctx)
{
    (void)id; (void)type; (void)v; (void)len;
    *(int *)ctx = 1;
}

/* Ce que l'appareil propose : casque (A2DP) et/ou HID. 0 si la question a
 * pu être posée. */
int sdp_query(const bdaddr *a, struct sdp_info *in)
{
    memset(in, 0, sizeof *in);
    int fd = l2_connect(a, PSM_SDP, SEC_LOW, 8000);
    if (fd < 0) return -1;
    struct buf b = { 0 };
    int ok = 0;
    if (search_attr(fd, 0x110B, 0x0001, 0x0001, &b) == 0) {        /* Audio Sink */
        ok = 1;
        each_attr(&b, any_attr, &in->audio_sink);
    }
    if (search_attr(fd, 0x1124, 0x0201, 0x0206, &b) == 0) {        /* HID */
        ok = 1;
        each_attr(&b, hid_attr, in);
    }
    if (in->hid && search_attr(fd, 0x1200, 0x0201, 0x0203, &b) == 0) /* Device ID */
        each_attr(&b, pnp_attr, in);
    free(b.p);
    close(fd);
    return ok ? 0 : -1;
}

/* ==== Serveur ============================================================ */
/* Enregistrements de l'iPod, attributs dans l'ordre croissant */
static const uint8_t rec_a2dp[] = {        /* source audio (A2DP 1.3) */
    0x09, 0x00, 0x00, 0x0A, 0x00, 0x01, 0x00, 0x01,             /* handle */
    0x09, 0x00, 0x01, 0x35, 0x03, 0x19, 0x11, 0x0A,             /* Audio Source */
    0x09, 0x00, 0x04, 0x35, 0x10,                               /* protocoles */
        0x35, 0x06, 0x19, 0x01, 0x00, 0x09, 0x00, 0x19,         /* L2CAP, PSM AVDTP */
        0x35, 0x06, 0x19, 0x00, 0x19, 0x09, 0x01, 0x03,         /* AVDTP 1.3 */
    0x09, 0x00, 0x05, 0x35, 0x03, 0x19, 0x10, 0x02,             /* annuaire public */
    0x09, 0x00, 0x09, 0x35, 0x08, 0x35, 0x06, 0x19, 0x11, 0x0D, 0x09, 0x01, 0x03,
    0x09, 0x03, 0x11, 0x09, 0x00, 0x01,                         /* lecteur */
};
static const uint8_t rec_avrcp[] = {       /* cible AVRCP 1.4 (boutons du casque) */
    0x09, 0x00, 0x00, 0x0A, 0x00, 0x01, 0x00, 0x02,
    0x09, 0x00, 0x01, 0x35, 0x03, 0x19, 0x11, 0x0C,             /* A/V Remote Control Target */
    0x09, 0x00, 0x04, 0x35, 0x10,
        0x35, 0x06, 0x19, 0x01, 0x00, 0x09, 0x00, 0x17,         /* L2CAP, PSM AVCTP */
        0x35, 0x06, 0x19, 0x00, 0x17, 0x09, 0x01, 0x03,         /* AVCTP 1.3 */
    0x09, 0x00, 0x05, 0x35, 0x03, 0x19, 0x10, 0x02,
    0x09, 0x00, 0x09, 0x35, 0x08, 0x35, 0x06, 0x19, 0x11, 0x0E, 0x09, 0x01, 0x04,
    0x09, 0x03, 0x11, 0x09, 0x00, 0x01,
};
static const struct record {
    uint32_t handle;
    const uint8_t *attrs;
    size_t len;
    uint16_t uuids[6];
} records[] = {
    { 0x00010001, rec_a2dp, sizeof rec_a2dp, { 0x110A, 0x0100, 0x0019, 0x1002, 0x110D } },
    { 0x00010002, rec_avrcp, sizeof rec_avrcp, { 0x110C, 0x0100, 0x0017, 0x1002, 0x110E } },
};
#define NREC (int)(sizeof records / sizeof records[0])

static int rec_has(const struct record *r, uint32_t u)
{
    for (int i = 0; i < 6 && r->uuids[i]; i++) if (r->uuids[i] == u) return 1;
    return 0;
}

/* Le motif de recherche (séquence d'UUID) : tous doivent être dans l'enregistrement */
static int rec_match(const struct record *r, const uint8_t *pat, uint32_t plen)
{
    int t, any = 0;
    const uint8_t *v, *p = pat, *end = pat + plen;
    uint32_t l;
    while (p < end) {
        if (!(p = de_read(p, end, &t, &v, &l))) return 0;
        if (t != DE_UUID || !rec_has(r, de_uuid(v, l))) return 0;
        any = 1;
    }
    return any;
}

/* Attributs demandés (identifiants ou plages) d'un enregistrement, en DES */
static int rec_attrs(const struct record *r, const uint8_t *ids, uint32_t ilen, struct buf *out)
{
    struct buf a = { 0 };
    const uint8_t *p = r->attrs, *end = r->attrs + r->len;
    while (p < end) {
        int t, ok = 0;
        const uint8_t *v, *vv, *q;
        uint32_t l, vl;
        const uint8_t *start = p;
        if (!(p = de_read(p, end, &t, &v, &l))) break;
        uint16_t id = (uint16_t)de_uint(v, l);
        if (!(p = de_read(p, end, &t, &vv, &vl))) break;
        for (q = ids; q && q < ids + ilen;) {
            const uint8_t *iv;
            uint32_t il;
            int it;
            if (!(q = de_read(q, ids + ilen, &it, &iv, &il))) break;
            uint32_t x = de_uint(iv, il);
            if (il == 2 ? x == id : (id >= (x >> 16) && id <= (x & 0xffff))) ok = 1;
        }
        if (ok) buf_add(&a, start, (size_t)(p - start));
    }
    uint8_t h[3] = { 0x36, (uint8_t)(a.n >> 8), (uint8_t)a.n };
    int r2 = buf_add(out, h, 3) || (a.n && buf_add(out, a.p, a.n));
    free(a.p);
    return r2;
}

static void sdp_error(int fd, const uint8_t *q, uint16_t code)
{
    uint8_t r[7] = { 0x01, q[1], q[2], 0x00, 0x02, (uint8_t)(code >> 8), (uint8_t)code };
    send(fd, r, sizeof r, 0);
}

/* Une requête reçue sur une connexion SDP entrante (non bloquant) */
void sdp_server(int fd)
{
    uint8_t q[512];
    int n = (int)recv(fd, q, sizeof q, MSG_DONTWAIT);
    if (n < 5) return;
    const uint8_t *p = q + 5, *end = q + n, *pat, *ids;
    uint32_t plen, ilen;
    int t;
    struct buf all = { 0 };
    uint8_t pdu = q[0];
    int maxc = 0x200;                      /* taille maximale de réponse demandée */

    if (pdu == 0x02) {                     /* recherche de services : les handles */
        if (!(p = de_read(p, end, &t, &pat, &plen)) || t != DE_SEQ || end - p < 3)
            return sdp_error(fd, q, 0x0003);
        uint8_t r[64];
        int cnt = 0, m = 9;
        for (int i = 0; i < NREC; i++) {
            if (!rec_match(&records[i], pat, plen)) continue;
            uint32_t h = records[i].handle;
            r[m++] = (uint8_t)(h >> 24); r[m++] = (uint8_t)(h >> 16);
            r[m++] = (uint8_t)(h >> 8); r[m++] = (uint8_t)h;
            cnt++;
        }
        r[0] = 0x03; r[1] = q[1]; r[2] = q[2];
        r[5] = 0; r[6] = (uint8_t)cnt; r[7] = 0; r[8] = (uint8_t)cnt;
        r[m++] = 0;                        /* pas de suite */
        r[3] = (uint8_t)((m - 5) >> 8); r[4] = (uint8_t)(m - 5);
        send(fd, r, m, 0);
        return;
    }
    if (pdu == 0x04) {                     /* attributs d'un handle */
        if (end - p < 6) return sdp_error(fd, q, 0x0003);
        uint32_t h = (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
        p += 4;
        int i;
        for (i = 0; i < NREC && records[i].handle != h; i++) {}
        if (i == NREC) return sdp_error(fd, q, 0x0002);
        maxc = p[0] << 8 | p[1];
        p += 2;
        if (!(p = de_read(p, end, &t, &ids, &ilen)) || t != DE_SEQ) return sdp_error(fd, q, 0x0003);
        rec_attrs(&records[i], ids, ilen, &all);
    } else if (pdu == 0x06) {              /* recherche + attributs */
        if (!(p = de_read(p, end, &t, &pat, &plen)) || t != DE_SEQ || end - p < 2)
            return sdp_error(fd, q, 0x0003);
        maxc = p[0] << 8 | p[1];
        p += 2;
        if (!(p = de_read(p, end, &t, &ids, &ilen)) || t != DE_SEQ) return sdp_error(fd, q, 0x0003);
        struct buf recs = { 0 };
        for (int i = 0; i < NREC; i++)
            if (rec_match(&records[i], pat, plen)) rec_attrs(&records[i], ids, ilen, &recs);
        uint8_t h[3] = { 0x36, (uint8_t)(recs.n >> 8), (uint8_t)recs.n };
        buf_add(&all, h, 3);
        if (recs.n) buf_add(&all, recs.p, recs.n);
        free(recs.p);
    } else {
        return sdp_error(fd, q, 0x0003);
    }

    /* découpage à la taille demandée ; la suite éventuelle est désignée par
     * sa position (état de continuation sur 2 octets) */
    if (maxc < 7 || maxc > 0x200) maxc = 0x200;
    int off = 0;
    if (p < end && p[0] == 2 && end - p >= 3) off = p[1] << 8 | p[2];
    if (off > (int)all.n) off = (int)all.n;
    int chunk = (int)all.n - off < maxc ? (int)all.n - off : maxc;
    uint8_t r[600];
    int m = 7;
    r[0] = pdu + 1; r[1] = q[1]; r[2] = q[2];
    r[5] = (uint8_t)(chunk >> 8); r[6] = (uint8_t)chunk;
    memcpy(r + m, all.p + off, chunk);
    m += chunk;
    if (off + chunk < (int)all.n) {
        r[m++] = 2;
        r[m++] = (uint8_t)((off + chunk) >> 8);
        r[m++] = (uint8_t)(off + chunk);
    } else {
        r[m++] = 0;
    }
    r[3] = (uint8_t)((m - 5) >> 8); r[4] = (uint8_t)(m - 5);
    send(fd, r, m, 0);
    free(all.p);
}
