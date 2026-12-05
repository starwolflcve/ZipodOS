#ifndef ZMUSIC_H
#define ZMUSIC_H

#define ZMUSIC_SOCK    "/run/zmusic.sock"
#define ZMUSIC_ROOT    "/media/zipod/Musique"
#define ZMUSIC_STATE   "/media/zipod/.zipod/zmusic.state"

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

struct pcm;
/* Ouvre la sortie audio en stéréo 16 bits ; *rate peut être ajusté. */
struct pcm *pcm_open(unsigned *rate);
int pcm_write(struct pcm *p, const short *buf, unsigned long frames);
void pcm_stop(struct pcm *p);
void pcm_close(struct pcm *p);

#endif
