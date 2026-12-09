#ifndef ZMUSIC_H
#define ZMUSIC_H

/* Racine du système de fichiers : "" sur l'iPod, "." dans le simulateur
 * (userspace/sim), qui tourne dans out/sim/. */
#ifndef IPOD_ROOT
#define IPOD_ROOT ""
#endif
#define ZMUSIC_SOCK    IPOD_ROOT "/run/zmusic.sock"
#define ZMUSIC_ROOT    IPOD_ROOT "/media/ipod/Musique"
#define ZMUSIC_DATA    IPOD_ROOT "/media/ipod/.ipod"
#define ZMUSIC_STATE   ZMUSIC_DATA "/zmusic.state"
/* Son vers un casque Bluetooth : le service zbt le prend ici quand un casque
 * est connecté (voir userspace/zbt) */
#define ZBT_AUDIO_SOCK IPOD_ROOT "/run/zbt-audio.sock"

struct track {
    char path[512];
    char title[160];
    char artist[128];
    char album[128];
    int trackno;
};

struct dec_info {
    int rate;
    int channels;
    unsigned long frames;      /* 0 si inconnu */
};

struct decoder;

int audio_format(const char *path);
struct decoder *dec_open(const char *path, struct dec_info *info);
long dec_read(struct decoder *d, short *buf, long frames, int channels);
int dec_seek(struct decoder *d, unsigned long frame, int channels);
void dec_close(struct decoder *d);
void read_tags(const char *path, struct track *t);

/* Sortie audio : pcm.c (ALSA) sur l'iPod, userspace/sim/pcm-sdl.c dans le
 * simulateur. pcm_init() est appelé une fois, au démarrage du service. */
struct pcm;
int pcm_init(void);
/* Ouvre la sortie audio en stéréo 16 bits ; *rate peut être ajusté. */
struct pcm *pcm_open(unsigned *rate);
int pcm_write(struct pcm *p, const short *buf, unsigned long frames);
void pcm_stop(struct pcm *p);
void pcm_close(struct pcm *p);

#endif
