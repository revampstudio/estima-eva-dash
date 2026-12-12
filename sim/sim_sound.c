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

EM_JS(int, web_sound_length, (const char *name), {
    return Module.soundLength ? Module.soundLength(UTF8ToString(name)) : 0;
});

uint32_t sound_length_ms(sound_slot_t slot)
{
    return (uint32_t)web_sound_length(sound_slot_info(slot)->name);
}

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
#include "sim_sound.h"

#define RATE SIM_SOUND_RATE

typedef struct { Sint16 *pcm; Uint32 frames; bool tried; } clip_t;
static clip_t s_clip[SOUND_SLOT_COUNT];
static SDL_AudioDeviceID s_dev;
static bool s_dev_tried, s_offline;
static void (*s_on_event)(const char *slot, int mode, int has_file);
/* two voices: one one-shot (a new one replaces the one playing), one repeating */
static struct { const clip_t *clip; Uint32 pos; } s_once, s_rep;

/* THE mixer: the live audio callback and the offline recorder both get their samples here */
static void mix(Sint16 *out, int n)
{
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
        v = sound_master_gain(v);                                            /* SOUND_MASTER_GAIN_PCT, sound.h */
        out[i] = (Sint16)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);     /* both voices at once: clamp */
    }
}

static void device_cb(void *user, Uint8 *stream, int len)
{
    (void)user;
    mix((Sint16 *)stream, len / 2);
}

void sim_sound_offline(void) { s_offline = true; }
void sim_sound_render(int16_t *out, int samples) { mix(out, samples); }
void sim_sound_on_event(void (*cb)(const char *slot, int mode, int has_file)) { s_on_event = cb; }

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
    if (!s_offline && !SDL_WasInit(SDL_INIT_AUDIO)) SDL_InitSubSystem(SDL_INIT_AUDIO);
    if (!SDL_LoadWAV(path, &spec, &buf, &len)) {
        fprintf(s_offline ? stderr : stdout, "        (no file %s: this sound stays silent)\n", path);
        return NULL;
    }
    SDL_AudioCVT cvt;
    if (SDL_BuildAudioCVT(&cvt, spec.format, spec.channels, spec.freq, AUDIO_S16SYS, 1, RATE) < 0) {
        fprintf(s_offline ? stderr : stdout, "        (%s: cannot convert: %s)\n", path, SDL_GetError());
        SDL_FreeWAV(buf);
        return NULL;
    }
    cvt.len = (int)len;
    cvt.buf = malloc((size_t)len * (size_t)(cvt.needed ? cvt.len_mult : 1));
    memcpy(cvt.buf, buf, len);
    SDL_FreeWAV(buf);
    if (cvt.needed) SDL_ConvertAudio(&cvt);
    c->pcm = (Sint16 *)cvt.buf;
    c->frames = (Uint32)((cvt.needed ? cvt.len_cvt : (int)len) / 2);
    if (c->frames == 0) { free(c->pcm); c->pcm = NULL; return NULL; }

    if (!s_offline && !s_dev && !s_dev_tried) {
        SDL_AudioSpec want = { 0 };
        s_dev_tried = true;
        want.freq = RATE; want.format = AUDIO_S16SYS; want.channels = 1; want.samples = 1024; want.callback = device_cb;
        s_dev = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
        if (s_dev) SDL_PauseAudioDevice(s_dev, 0);
        else printf("        (no audio output: %s)\n", SDL_GetError());
    }
    return c;
}

/* hand a clip (or NULL) to a voice; the audio thread reads the voices, so lock when there is one */
static void set_voice(bool repeating, const clip_t *c)
{
    if (!s_dev && !s_offline) return;
    if (s_dev) SDL_LockAudioDevice(s_dev);
    if (repeating) { s_rep.clip = c; s_rep.pos = 0; }
    else           { s_once.clip = c; s_once.pos = 0; }
    if (s_dev) SDL_UnlockAudioDevice(s_dev);
}

uint32_t sound_length_ms(sound_slot_t slot)
{
    const clip_t *c = clip(slot);
    return c ? (uint32_t)((uint64_t)c->frames * 1000u / RATE) : 0;
}

void sound_play(sound_slot_t slot)
{
    if (!s_offline) printf("SOUND once: %s\n", sound_slot_info(slot)->name);
    const clip_t *c = clip(slot);
    if (s_on_event) s_on_event(sound_slot_info(slot)->name, 0, c != NULL);
    if (c) set_voice(false, c);
}

void sound_loop(sound_slot_t slot)
{
    const clip_t *c = NULL;
    if (slot == SOUND_NONE) { if (!s_offline) printf("SOUND repeat stop\n"); }
    else { if (!s_offline) printf("SOUND repeat start: %s\n", sound_slot_info(slot)->name); c = clip(slot); }
    if (s_on_event) s_on_event(slot == SOUND_NONE ? "" : sound_slot_info(slot)->name, slot == SOUND_NONE ? 2 : 1, c != NULL);
    set_voice(true, c);
}
#endif
