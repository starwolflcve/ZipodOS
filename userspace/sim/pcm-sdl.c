/*
 * zmusic dans le simulateur : sortie audio par SDL3 (Core Audio sur macOS),
 * à la place de pcm.c (ALSA). Même interface : stéréo, 16 bits signés.
 *
 * pcm_write() bloque tant qu'il reste plus de 0,1 s de son en attente, comme
 * l'écriture sur une carte son : le temps affiché suit ce qu'on entend.
 */
#include <SDL3/SDL.h>
#include <stdlib.h>

#include "zmusic.h"

#define MAX_QUEUED_MS 100

struct pcm {
    SDL_AudioStream *stream;
    int max_queued;                 /* octets */
};

int pcm_init(void)
{
    /* SDL intercepte sinon SIGTERM et SIGINT (pour en faire un événement
     * « quitter » que zmusic ne lit pas) : le service ne s'arrêterait plus. */
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    /* SDL demande d'initialiser l'audio depuis le fil principal */
    return SDL_Init(SDL_INIT_AUDIO) ? 0 : -1;
}

struct pcm *pcm_open(unsigned *rate)
{
    /* SDL convertit vers la fréquence de la carte : *rate reste inchangé */
    SDL_AudioSpec spec = { .format = SDL_AUDIO_S16LE, .channels = 2, .freq = (int)*rate };
    SDL_AudioStream *s = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (!s) return NULL;
    struct pcm *p = malloc(sizeof *p);
    if (!p) { SDL_DestroyAudioStream(s); return NULL; }
    p->stream = s;
    p->max_queued = (int)(*rate * 4 * MAX_QUEUED_MS / 1000);
    SDL_ResumeAudioStreamDevice(s);         /* le flux s'ouvre en pause */
    return p;
}

int pcm_write(struct pcm *p, const short *buf, unsigned long frames)
{
    if (!SDL_PutAudioStreamData(p->stream, buf, (int)(frames * 4))) return -1;
    while (SDL_GetAudioStreamQueued(p->stream) > p->max_queued)
        SDL_Delay(5);
    return 0;
}

/* Coupe immédiatement le son en attente (pause, changement de morceau). */
void pcm_stop(struct pcm *p)
{
    SDL_ClearAudioStream(p->stream);
}

void pcm_close(struct pcm *p)
{
    if (!p) return;
    for (int i = 0; i < 100 && SDL_GetAudioStreamQueued(p->stream) > 0; i++)
        SDL_Delay(5);                       /* laisser finir le son (0,5 s au plus) */
    SDL_DestroyAudioStream(p->stream);
    free(p);
}
