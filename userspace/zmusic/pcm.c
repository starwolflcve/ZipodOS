/*
 * Sortie audio via l'API PCM du noyau (ioctl ALSA), sans alsa-lib.
 * Stéréo, 16 bits signés little-endian, accès entrelacé.
 */
#define _DEFAULT_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#include <sound/asound.h>

#include "zmusic.h"

#define PERIOD_FRAMES 1024
#define PERIODS       4

struct pcm {
    int fd;
    unsigned long buffer_frames;
};

static struct snd_mask *mask(struct snd_pcm_hw_params *p, int n)
{
    return &p->masks[n - SNDRV_PCM_HW_PARAM_FIRST_MASK];
}

static struct snd_interval *interval(struct snd_pcm_hw_params *p, int n)
{
    return &p->intervals[n - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
}

static void set_mask(struct snd_pcm_hw_params *p, int n, unsigned bit)
{
    struct snd_mask *m = mask(p, n);
    memset(m, 0, sizeof *m);
    m->bits[bit >> 5] |= 1u << (bit & 31);
}

static void set_int(struct snd_pcm_hw_params *p, int n, unsigned v)
{
    struct snd_interval *i = interval(p, n);
    i->min = i->max = v;
    i->integer = 1;
}

static void set_min(struct snd_pcm_hw_params *p, int n, unsigned v)
{
    interval(p, n)->min = v;
}

static void hw_init(struct snd_pcm_hw_params *p)
{
    memset(p, 0, sizeof *p);
    for (int n = SNDRV_PCM_HW_PARAM_FIRST_MASK; n <= SNDRV_PCM_HW_PARAM_LAST_MASK; n++)
        memset(mask(p, n), 0xff, sizeof(struct snd_mask));
    for (int n = SNDRV_PCM_HW_PARAM_FIRST_INTERVAL; n <= SNDRV_PCM_HW_PARAM_LAST_INTERVAL; n++) {
        interval(p, n)->min = 0;
        interval(p, n)->max = UINT_MAX;
    }
    p->rmask = ~0u;
    p->info = ~0u;
}

static void hw_base(struct snd_pcm_hw_params *p)
{
    hw_init(p);
    set_mask(p, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED);
    set_mask(p, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S16_LE);
    set_mask(p, SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
    set_int(p, SNDRV_PCM_HW_PARAM_CHANNELS, 2);
    set_int(p, SNDRV_PCM_HW_PARAM_SAMPLE_BITS, 16);
    set_int(p, SNDRV_PCM_HW_PARAM_FRAME_BITS, 32);
}

int pcm_init(void)
{
    return 0;                       /* rien à préparer : le noyau gère la carte */
}

struct pcm *pcm_open(unsigned *rate)
{
    int fd = open("/dev/snd/pcmC0D0p", O_RDWR | O_CLOEXEC);
    if (fd < 0) return NULL;

    struct snd_pcm_hw_params hw;
    /* fréquence demandée si la carte l'accepte, sinon 48 kHz puis 44,1 kHz */
    unsigned tries[] = { *rate, 48000, 44100 };
    int ok = 0;
    for (unsigned i = 0; i < 3 && !ok; i++) {
        hw_base(&hw);
        set_int(&hw, SNDRV_PCM_HW_PARAM_RATE, tries[i]);
        if (ioctl(fd, SNDRV_PCM_IOCTL_HW_REFINE, &hw) == 0) {
            *rate = tries[i];
            ok = 1;
        }
    }
    if (!ok) goto fail;

    hw_base(&hw);
    set_int(&hw, SNDRV_PCM_HW_PARAM_RATE, *rate);
    set_min(&hw, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, PERIOD_FRAMES);
    set_int(&hw, SNDRV_PCM_HW_PARAM_PERIODS, PERIODS);
    if (ioctl(fd, SNDRV_PCM_IOCTL_HW_PARAMS, &hw) < 0) {
        /* dernière chance : laisser le noyau choisir la taille des tampons */
        hw_base(&hw);
        set_int(&hw, SNDRV_PCM_HW_PARAM_RATE, *rate);
        if (ioctl(fd, SNDRV_PCM_IOCTL_HW_PARAMS, &hw) < 0) goto fail;
    }
    unsigned long period = interval(&hw, SNDRV_PCM_HW_PARAM_PERIOD_SIZE)->min;
    unsigned long buffer = interval(&hw, SNDRV_PCM_HW_PARAM_BUFFER_SIZE)->min;

    struct snd_pcm_sw_params sw;
    memset(&sw, 0, sizeof sw);
    sw.tstamp_mode = SNDRV_PCM_TSTAMP_NONE;
    sw.period_step = 1;
    sw.avail_min = period;
    sw.start_threshold = period;
    sw.stop_threshold = buffer;
    sw.boundary = buffer;
    while (sw.boundary * 2 <= LONG_MAX - buffer)
        sw.boundary *= 2;
    if (ioctl(fd, SNDRV_PCM_IOCTL_SW_PARAMS, &sw) < 0) goto fail;
    if (ioctl(fd, SNDRV_PCM_IOCTL_PREPARE) < 0) goto fail;

    struct pcm *p = malloc(sizeof *p);
    if (!p) goto fail;
    p->fd = fd;
    p->buffer_frames = buffer;
    return p;
fail:
    close(fd);
    return NULL;
}

int pcm_write(struct pcm *p, const short *buf, unsigned long frames)
{
    while (frames) {
        struct snd_xferi x = { .buf = (void *)buf, .frames = frames };
        if (ioctl(p->fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x) < 0) {
            if (errno == EPIPE || errno == ESTRPIPE) {      /* sous-alimentation */
                ioctl(p->fd, SNDRV_PCM_IOCTL_PREPARE);
                continue;
            }
            if (errno == EINTR) continue;
            return -1;
        }
        buf += x.result * 2;
        frames -= x.result;
    }
    return 0;
}

/* Coupe immédiatement le son en attente (pause, changement de morceau). */
void pcm_stop(struct pcm *p)
{
    ioctl(p->fd, SNDRV_PCM_IOCTL_DROP);
    ioctl(p->fd, SNDRV_PCM_IOCTL_PREPARE);
}

void pcm_close(struct pcm *p)
{
    if (!p) return;
    ioctl(p->fd, SNDRV_PCM_IOCTL_DRAIN);
    close(p->fd);
    free(p);
}
