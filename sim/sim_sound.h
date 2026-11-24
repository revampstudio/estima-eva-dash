/* sim_sound.h - the simulator's sound player (sim_sound.c). It provides sound_play() and sound_loop()
 * for firmware/logic/sound.h; this header is only what the headless video recorder needs on top. */
#ifndef SIM_SOUND_H
#define SIM_SOUND_H

#include <stdint.h>

#define SIM_SOUND_RATE 22050            /* the device format: 16-bit mono, 22.05 kHz */

/* Offline: open no audio device; the caller pulls the mixed samples itself with sim_sound_render().
 * Same clips, same two voices, same mixing as the live simulator. Call before the first sound. */
void sim_sound_offline(void);
void sim_sound_render(int16_t *out, int samples);

/* Called on every sound event: mode 0 = once, 1 = repeat start, 2 = repeat stop (slot is then "").
 * has_file is 0 when the slot's clip is missing and it stays silent. */
void sim_sound_on_event(void (*cb)(const char *slot, int mode, int has_file));

#endif
