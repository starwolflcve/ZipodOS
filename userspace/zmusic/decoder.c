/*
 * Décodeurs audio de ZipodOS : MP3, FLAC, WAV, OGG Vorbis.
 * Tous produisent des échantillons 16 bits entrelacés.
 */
#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MINIMP3_IMPLEMENTATION
#include "../third_party/minimp3_ex.h"
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_OGG
#include "../third_party/dr_flac.h"
#define DR_WAV_IMPLEMENTATION
#include "../third_party/dr_wav.h"
#define STB_VORBIS_NO_PUSHDATA_API
#include "../third_party/stb_vorbis.c"

#include "zmusic.h"

enum { F_MP3, F_FLAC, F_WAV, F_OGG };

struct decoder {
    int kind;
    union {
        mp3dec_ex_t mp3;
        drflac *flac;
        drwav wav;
        stb_vorbis *ogg;
    } u;
};

int audio_format(const char *path)
{
    const char *e = strrchr(path, '.');
    if (!e) return -1;
    e++;
    if (!strcasecmp(e, "mp3")) return F_MP3;
    if (!strcasecmp(e, "flac")) return F_FLAC;
    if (!strcasecmp(e, "wav")) return F_WAV;
    if (!strcasecmp(e, "ogg") || !strcasecmp(e, "oga")) return F_OGG;
    return -1;
}

struct decoder *dec_open(const char *path, struct dec_info *info)
{
    struct decoder *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    d->kind = audio_format(path);
    memset(info, 0, sizeof *info);

    switch (d->kind) {
    case F_MP3:
        if (mp3dec_ex_open(&d->u.mp3, path, MP3D_SEEK_TO_SAMPLE) || !d->u.mp3.info.hz)
            goto fail;
        info->rate = d->u.mp3.info.hz;
        info->channels = d->u.mp3.info.channels;
        info->frames = d->u.mp3.samples / (info->channels ? info->channels : 1);
        break;
    case F_FLAC:
        if (!(d->u.flac = drflac_open_file(path, NULL))) goto fail;
        info->rate = d->u.flac->sampleRate;
        info->channels = d->u.flac->channels;
        info->frames = d->u.flac->totalPCMFrameCount;
        break;
    case F_WAV:
        if (!drwav_init_file(&d->u.wav, path, NULL)) goto fail;
        info->rate = d->u.wav.sampleRate;
        info->channels = d->u.wav.channels;
        info->frames = d->u.wav.totalPCMFrameCount;
        break;
    case F_OGG: {
        int err;
        if (!(d->u.ogg = stb_vorbis_open_filename(path, &err, NULL))) goto fail;
        stb_vorbis_info vi = stb_vorbis_get_info(d->u.ogg);
        info->rate = vi.sample_rate;
        info->channels = vi.channels;
        info->frames = stb_vorbis_stream_length_in_samples(d->u.ogg);
        break;
    }
    default:
        goto fail;
    }
    if (info->channels < 1 || info->rate < 1000) {
        dec_close(d);
        return NULL;
    }
    return d;
fail:
    free(d);
    return NULL;
}

/* Lit jusqu'à `frames` trames ; renvoie le nombre lu (0 = fin). */
long dec_read(struct decoder *d, short *buf, long frames, int channels)
{
    switch (d->kind) {
    case F_MP3:
        return mp3dec_ex_read(&d->u.mp3, buf, frames * channels) / channels;
    case F_FLAC:
        return drflac_read_pcm_frames_s16(d->u.flac, frames, buf);
    case F_WAV:
        return drwav_read_pcm_frames_s16(&d->u.wav, frames, buf);
    case F_OGG:
        return stb_vorbis_get_samples_short_interleaved(d->u.ogg, channels, buf,
                                                        frames * channels);
    }
    return 0;
}

int dec_seek(struct decoder *d, unsigned long frame, int channels)
{
    switch (d->kind) {
    case F_MP3:  return mp3dec_ex_seek(&d->u.mp3, (uint64_t)frame * channels) ? -1 : 0;
    case F_FLAC: return drflac_seek_to_pcm_frame(d->u.flac, frame) ? 0 : -1;
    case F_WAV:  return drwav_seek_to_pcm_frame(&d->u.wav, frame) ? 0 : -1;
    case F_OGG:  return stb_vorbis_seek(d->u.ogg, frame) ? 0 : -1;
    }
    return -1;
}

void dec_close(struct decoder *d)
{
    if (!d) return;
    switch (d->kind) {
    case F_MP3:  mp3dec_ex_close(&d->u.mp3); break;
    case F_FLAC: drflac_close(d->u.flac); break;
    case F_WAV:  drwav_uninit(&d->u.wav); break;
    case F_OGG:  stb_vorbis_close(d->u.ogg); break;
    }
    free(d);
}

/* ---- Étiquettes (titre, artiste, album, numéro de piste) ---------------- */

static void set_tag(struct track *t, const char *key, const char *val, size_t len)
{
    char *dst = NULL;
    size_t cap = 0;
    if (!strcasecmp(key, "TITLE"))       { dst = t->title;  cap = sizeof t->title; }
    else if (!strcasecmp(key, "ARTIST")) { dst = t->artist; cap = sizeof t->artist; }
    else if (!strcasecmp(key, "ALBUM"))  { dst = t->album;  cap = sizeof t->album; }
    else if (!strcasecmp(key, "TRACKNUMBER")) {
        t->trackno = atoi(val);
        return;
    }
    if (!dst || dst[0]) return;          /* première valeur seulement */
    if (len >= cap) len = cap - 1;
    memcpy(dst, val, len);
    dst[len] = 0;
    /* pas de tabulation ni de retour à la ligne : la liste est en TSV */
    for (char *p = dst; *p; p++)
        if (*p == '\t' || *p == '\n' || *p == '\r') *p = ' ';
}

/* Convertit un texte ID3 (latin-1, UTF-16 ou UTF-8) en UTF-8. */
static size_t id3_text(const unsigned char *s, size_t n, char *out, size_t cap)
{
    size_t o = 0;
    if (!n) return 0;
    int enc = s[0];
    s++; n--;
    if (enc == 0 || enc == 3) {
        for (size_t i = 0; i < n && s[i] && o + 3 < cap; i++) {
            unsigned c = s[i];
            if (enc == 3 || c < 0x80) out[o++] = c;
            else { out[o++] = 0xC0 | c >> 6; out[o++] = 0x80 | (c & 0x3F); }
        }
    } else {
        int be = (enc == 2);
        size_t i = 0;
        if (enc == 1 && n >= 2) {
            if (s[0] == 0xFE && s[1] == 0xFF) be = 1;
            i = 2;
        }
        for (; i + 1 < n && o + 4 < cap; i += 2) {
            unsigned c = be ? (s[i] << 8 | s[i + 1]) : (s[i + 1] << 8 | s[i]);
            if (!c) break;
            if (c >= 0xD800 && c < 0xDC00 && i + 3 < n) {   /* paire de substitution */
                unsigned c2 = be ? (s[i + 2] << 8 | s[i + 3]) : (s[i + 3] << 8 | s[i + 2]);
                c = 0x10000 + ((c - 0xD800) << 10) + (c2 - 0xDC00);
                i += 2;
            }
            if (c < 0x80) out[o++] = c;
            else if (c < 0x800) { out[o++] = 0xC0 | c >> 6; out[o++] = 0x80 | (c & 0x3F); }
            else if (c < 0x10000) {
                out[o++] = 0xE0 | c >> 12; out[o++] = 0x80 | ((c >> 6) & 0x3F);
                out[o++] = 0x80 | (c & 0x3F);
            } else {
                out[o++] = 0xF0 | c >> 18; out[o++] = 0x80 | ((c >> 12) & 0x3F);
                out[o++] = 0x80 | ((c >> 6) & 0x3F); out[o++] = 0x80 | (c & 0x3F);
            }
        }
    }
    while (o && out[o - 1] == ' ') o--;
    out[o] = 0;
    return o;
}

static void tags_id3(FILE *f, struct track *t)
{
    unsigned char h[10];
    if (fread(h, 1, 10, f) == 10 && !memcmp(h, "ID3", 3) && h[3] >= 3 && h[3] <= 4) {
        int ver = h[3];
        size_t size = (h[6] & 0x7F) << 21 | (h[7] & 0x7F) << 14 | (h[8] & 0x7F) << 7 | (h[9] & 0x7F);
        if (size > 4 << 20) size = 4 << 20;
        unsigned char *b = malloc(size);
        if (b && fread(b, 1, size, f) == size) {
            size_t p = 0;
            if (h[5] & 0x40 && size >= 4) {        /* en-tête étendu */
                size_t ext = ver == 4
                    ? ((b[0] & 0x7F) << 21 | (b[1] & 0x7F) << 14 | (b[2] & 0x7F) << 7 | (b[3] & 0x7F))
                    : (size_t)(b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3]) + 4;
                p = ext;
            }
            while (p + 10 <= size && b[p]) {
                const unsigned char *fr = b + p;
                size_t fs = ver == 4
                    ? ((fr[4] & 0x7F) << 21 | (fr[5] & 0x7F) << 14 | (fr[6] & 0x7F) << 7 | (fr[7] & 0x7F))
                    : (size_t)(fr[4] << 24 | fr[5] << 16 | fr[6] << 8 | fr[7]);
                if (p + 10 + fs > size) break;
                const char *key = NULL;
                if (!memcmp(fr, "TIT2", 4)) key = "TITLE";
                else if (!memcmp(fr, "TPE1", 4)) key = "ARTIST";
                else if (!memcmp(fr, "TALB", 4)) key = "ALBUM";
                else if (!memcmp(fr, "TRCK", 4)) key = "TRACKNUMBER";
                if (key) {
                    char txt[512];
                    size_t n = id3_text(fr + 10, fs, txt, sizeof txt);
                    set_tag(t, key, txt, n);
                }
                p += 10 + fs;
            }
        }
        free(b);
    }
    /* ID3v1 à la fin du fichier, si rien trouvé */
    if (!t->title[0] && fseek(f, -128, SEEK_END) == 0) {
        char v1[128];
        if (fread(v1, 1, 128, f) == 128 && !memcmp(v1, "TAG", 3)) {
            char tmp[64];
            size_t n;
            struct { int off; const char *key; } fl[] = { {3, "TITLE"}, {33, "ARTIST"}, {63, "ALBUM"} };
            for (int i = 0; i < 3; i++) {
                unsigned char z[31] = {0};
                memcpy(z + 1, v1 + fl[i].off, 30);
                n = id3_text(z, 31, tmp, sizeof tmp);
                if (n) set_tag(t, fl[i].key, tmp, n);
            }
            if (!v1[125] && v1[126]) t->trackno = (unsigned char)v1[126];
        }
    }
}

static void flac_meta(void *user, drflac_metadata *m)
{
    struct track *t = user;
    if (m->type != DRFLAC_METADATA_BLOCK_TYPE_VORBIS_COMMENT) return;
    drflac_vorbis_comment_iterator it;
    drflac_uint32 len;
    const char *c;
    drflac_init_vorbis_comment_iterator(&it, m->data.vorbis_comment.commentCount,
                                        m->data.vorbis_comment.pComments);
    while ((c = drflac_next_vorbis_comment(&it, &len))) {
        const char *eq = memchr(c, '=', len);
        if (!eq || eq - c > 31) continue;
        char key[32];
        memcpy(key, c, eq - c);
        key[eq - c] = 0;
        char val[256];
        size_t vl = len - (eq + 1 - c);
        if (vl >= sizeof val) vl = sizeof val - 1;
        memcpy(val, eq + 1, vl);
        val[vl] = 0;
        set_tag(t, key, val, vl);
    }
}

void read_tags(const char *path, struct track *t)
{
    switch (audio_format(path)) {
    case F_MP3: {
        FILE *f = fopen(path, "rb");
        if (f) { tags_id3(f, t); fclose(f); }
        break;
    }
    case F_FLAC: {
        drflac *fl = drflac_open_file_with_metadata(path, flac_meta, t, NULL);
        if (fl) drflac_close(fl);
        break;
    }
    case F_OGG: {
        int err;
        stb_vorbis *v = stb_vorbis_open_filename(path, &err, NULL);
        if (v) {
            stb_vorbis_comment c = stb_vorbis_get_comment(v);
            for (int i = 0; i < c.comment_list_length; i++) {
                char *s = c.comment_list[i], *eq = strchr(s, '=');
                if (!eq || eq - s > 31) continue;
                char key[32];
                memcpy(key, s, eq - s);
                key[eq - s] = 0;
                set_tag(t, key, eq + 1, strlen(eq + 1));
            }
            stb_vorbis_close(v);
        }
        break;
    }
    }
}
