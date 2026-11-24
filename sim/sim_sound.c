/* sim_sound.c - the simulator's side of firmware/logic/sound.h: sound_play() and sound_loop().
 *
 * Mac: plays sounds/<slot>.wav through SDL audio if the file is there; otherwise stays silent
 *      and says so once per slot. No audio files are kept in the repo (see sounds/README.md).
 * Web: tells the page which slot fired (it shows the name, and plays a file the user picked).
 * Either way one line is printed per sound, so the terminal / page log shows what would play.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../firmware/logic/sound.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>

EM_JS(void, web_sound, (const char *name, int mode), {
    if (Module.onSound) Module.onSound(UTF8ToString(name), mode);
});

void sound_play(sound_slot_t slot)
{
    printf("SOUND once: %s\n", sound_slot_info(slot)->name);
    web_sound(sound_slot_info(slot)->name, 0);
}

void sound_loop(sound_slot_t slot)
{
    if (slot == SOUND_NONE) { printf("SOUND repeat stop\n"); web_sound("", 2); return; }
    printf("SOUND repeat start: %s\n", sound_slot_info(slot)->name);
    web_sound(sound_slot_info(slot)->name, 1);
}

#else
#include <SDL2/SDL.h>

#define RATE 22050                      /* the device format: 16-bit mono, 22.05 kHz */

typedef struct { Sint16 *pcm; Uint32 frames; bool tried; } clip_t;
static clip_t s_clip[SOUND_SLOT_COUNT];
static SDL_AudioDeviceID s_dev;
static bool s_dev_tried;
/* two voices, read by the audio thread: one one-shot, one repeating */
static struct { const clip_t *clip; Uint32 pos; } s_once, s_rep;

static void mix(void *user, Uint8 *stream, int len)
{
    (void)user;
    Sint16 *out = (Sint16 *)stream;
    int n = len / 2;
    for (int i = 0; i < n; i++) {
        int v = 0;
        if (s_once.clip) {
            v += s_once.clip->pcm[s_once.pos++];
            if (s_once.pos >= s_once.clip->frames) s_once.clip = NULL;
        }
        if (s_rep.clip) {
            v += s_rep.clip->pcm[s_rep.pos++];
            if (s_rep.pos >= s_rep.clip->frames) s_rep.pos = 0;
        }
        out[i] = (Sint16)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
}

/* load sounds/<slot>.wav (any WAV SDL can read; converted to the device format). NULL if absent. */
static const clip_t *clip(sound_slot_t slot)
{
    clip_t *c = &s_clip[slot];
    if (c->tried) return c->pcm ? c : NULL;
    c->tried = true;

    const char *dir = getenv("DASH_SOUNDS");
    char path[512];
    snprintf(path, sizeof path, "%s/%s", dir ? dir : "sounds", sound_slot_info(slot)->file);
    SDL_AudioSpec spec;
    Uint8 *buf;
    Uint32 len;
    if (!SDL_WasInit(SDL_INIT_AUDIO)) SDL_InitSubSystem(SDL_INIT_AUDIO);
    if (!SDL_LoadWAV(path, &spec, &buf, &len)) {
        printf("        (no file %s: this sound stays silent)\n", path);
        return NULL;
    }
    SDL_AudioCVT cvt;
    if (SDL_BuildAudioCVT(&cvt, spec.format, spec.channels, spec.freq, AUDIO_S16SYS, 1, RATE) < 0) {
        printf("        (%s: cannot convert: %s)\n", path, SDL_GetError());
        SDL_FreeWAV(buf);
        return NULL;
    }
    cvt.len = (int)len;
    cvt.buf = malloc((size_t)len * (size_t)cvt.len_mult);
    memcpy(cvt.buf, buf, len);
    SDL_FreeWAV(buf);
    if (cvt.needed) SDL_ConvertAudio(&cvt);
    c->pcm = (Sint16 *)cvt.buf;
    c->frames = (Uint32)((cvt.needed ? cvt.len_cvt : (int)len) / 2);
    if (c->frames == 0) { free(c->pcm); c->pcm = NULL; return NULL; }

    if (!s_dev && !s_dev_tried) {
        SDL_AudioSpec want = { 0 };
        s_dev_tried = true;
        want.freq = RATE; want.format = AUDIO_S16SYS; want.channels = 1; want.samples = 1024; want.callback = mix;
        s_dev = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
        if (s_dev) SDL_PauseAudioDevice(s_dev, 0);
        else printf("        (no audio output: %s)\n", SDL_GetError());
    }
    return c;
}

void sound_play(sound_slot_t slot)
{
    printf("SOUND once: %s\n", sound_slot_info(slot)->name);
    const clip_t *c = clip(slot);
    if (!c || !s_dev) return;
    SDL_LockAudioDevice(s_dev);
    s_once.clip = c; s_once.pos = 0;
    SDL_UnlockAudioDevice(s_dev);
}

void sound_loop(sound_slot_t slot)
{
    const clip_t *c = NULL;
    if (slot == SOUND_NONE) printf("SOUND repeat stop\n");
    else { printf("SOUND repeat start: %s\n", sound_slot_info(slot)->name); c = clip(slot); }
    if (!s_dev) return;
    SDL_LockAudioDevice(s_dev);
    s_rep.clip = c; s_rep.pos = 0;
    SDL_UnlockAudioDevice(s_dev);
}
#endif
