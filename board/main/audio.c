/* audio.c - the sound clips, from flash, through the board's MAX98357 I2S amplifier.
 * NOT TESTED ON HARDWARE.
 *
 * This is the board's side of firmware/logic/sound.h: sound_play(), sound_loop() and
 * sound_length_ms(). It behaves like the simulator's player (sim/sim_sound.c, sounds/README.md):
 *  - one voice for one-shot sounds (a new one cuts off the one still playing) and one for the
 *    repeating sound; when both sound at once they are added and limited to full scale;
 *  - the calls never block: they leave a request and wake the audio task, which does the I2S writes.
 *
 * The clips are sounds/<slot>.wav, linked into the app image by main/CMakeLists.txt: 16-bit mono
 * PCM at 22 050 Hz. They are sent at 44 100 Hz (each sample plus the midpoint to the next),
 * because the MAX98357 data sheet lists 22.05 kHz among the rates it does NOT support. The same
 * sample goes to both I2S channels; the board's resistor R24 selects their mean.
 *
 * Silence between sounds (board_config.h has the wiring and the sources):
 *  - the amplifier's shutdown pin is not on a GPIO, so what quiets it is its standby mode: it
 *    switches its output stage off when the bit clock stops. So the clocks run only while there
 *    is something to play, and stop together (the data sheet warns against LRCLK stopping first);
 *  - at rest DIN and LRCLK are driven low and the bit clock pin is held high by the board's 10 k
 *    resistor: no input of the amplifier floats. audio_quiet_early() does this first thing in
 *    app_main, and the bootloader hook (bootloader_components/quiet_amp) earlier still;
 *  - a start: clocks on, 12 ms of zeros while the amplifier wakes (7.5 ms at most), then the clip.
 *    A stop: 58 ms of zeros so the driver's buffer plays out, then clocks off;
 *  - every start, cut-off and end of a sound is faded over 5 ms, so no step reaches the speaker.
 *
 * The BOOT button and the bit clock share GPIO0 on V1.1+ boards. So:
 *  - while nothing plays the pin is an input with a pull-up and the button reads normally;
 *  - while a clip plays the pin is the clock, driven at the weakest setting (about 5 mA), so that
 *    pressing the button, which shorts the pin to ground, does no harm. It garbles the sound for
 *    as long as it is held;
 *  - audio_button_pressed() samples the pin many times: a running clock reads low about half the
 *    time, a pressed button every time.
 * If the amplifier is missing (some V1.0 boards) nothing here can tell: I2S has no feedback. The
 * firmware runs the same and stays silent.
 */
#include "platform.h"
#include "board_config.h"
#include "sound.h"

#include <string.h>

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "esp_rom_gpio.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "soc/gpio_sig_map.h"

static const char *TAG = "audio";

#define CLIP_RATE       22050u      /* sounds/README.md: every clip is 16-bit mono at this rate */
#define OUT_RATE        (2u * CLIP_RATE)    /* 44.1 kHz on the wire: a rate the MAX98357 supports */
#define BLOCK_FRAMES    256         /* clip samples per write: 11.6 ms */
#define DMA_BLOCKS      4           /* what the driver buffers: 46 ms, the longest a cut-off sound runs on */
#define FADE_FRAMES     110         /* 5 ms: fade in, fade out and cut-off */
#define GAIN_ONE        32768
#define GAIN_STEP       (GAIN_ONE / FADE_FRAMES)
#define SHARED_PIN      (I2S_GPIO_BCLK == BUTTON_GPIO)

/* the embedded files: _binary_<slot>_wav_start / _end for every slot in SOUND_SLOT_TABLE */
#define X(id, name, mode, len, when) \
    extern const uint8_t wav_##id##_start[] asm("_binary_" name "_wav_start"); \
    extern const uint8_t wav_##id##_end[]   asm("_binary_" name "_wav_end");
SOUND_SLOT_TABLE(X)
#undef X

typedef struct { const uint8_t *pcm; uint32_t frames; } clip_t;     /* pcm: little-endian int16, mono */
static clip_t s_clip[SOUND_SLOT_COUNT];

/* The voices belong to the audio task. ONCE and REP are the two of sound.h; when one is replaced
 * or stopped while it sounds, it moves to its "leaving" place and fades out there. */
enum { V_ONCE, V_REP, V_ONCE_LEAVING, V_REP_LEAVING, V_COUNT };
typedef struct { const clip_t *clip; uint32_t pos; int gain; } voice_t;
static voice_t s_voice[V_COUNT];

/* what sound_play() / sound_loop() asked for since the last block */
typedef struct { const clip_t *clip; bool set; } request_t;
static request_t s_req[2];
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;

static i2s_chan_handle_t s_tx;
static TaskHandle_t s_task;
static volatile bool s_clocking;        /* the I2S channel is on and owns the bit-clock pin */

static const i2s_std_gpio_config_t s_pins = {
    .mclk = I2S_GPIO_UNUSED,            /* the MAX98357 needs no master clock */
    .bclk = I2S_GPIO_BCLK,
    .ws = I2S_GPIO_LRCLK,
    .dout = I2S_GPIO_DOUT,
    .din = I2S_GPIO_UNUSED,
};

/* ------------------------------------------------------------------ the WAV files */

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

/* Find the samples in a RIFF/WAVE file. Only what sounds/README.md asks for is accepted. */
static bool wav_open(const uint8_t *f, size_t size, const char *name, clip_t *out)
{
    bool fmt_ok = false;
    if (size < 12 || memcmp(f, "RIFF", 4) != 0 || memcmp(f + 8, "WAVE", 4) != 0) {
        ESP_LOGW(TAG, "%s.wav: not a WAV file, this sound stays silent", name);
        return false;
    }
    for (size_t at = 12; at + 8 <= size;) {
        uint32_t len = le32(f + at + 4);
        const uint8_t *body = f + at + 8;
        if (len > size - at - 8) len = (uint32_t)(size - at - 8);
        if (memcmp(f + at, "fmt ", 4) == 0 && len >= 16) {
            uint16_t format = le16(body), channels = le16(body + 2), bits = le16(body + 14);
            uint32_t rate = le32(body + 4);
            if (format != 1 || channels != 1 || bits != 16 || rate != CLIP_RATE) {
                ESP_LOGW(TAG, "%s.wav is %u Hz, %u channel(s), %u bit, format %u; it must be 22050 Hz mono 16-bit PCM "
                         "(sounds/README.md has the ffmpeg line). This sound stays silent.",
                         name, (unsigned)rate, channels, bits, format);
                return false;
            }
            fmt_ok = true;
        } else if (memcmp(f + at, "data", 4) == 0) {
            if (!fmt_ok || len < 2) break;
            out->pcm = body;
            out->frames = len / 2;
            return true;
        }
        at += 8 + (size_t)len + (len & 1u);
    }
    ESP_LOGW(TAG, "%s.wav: no sound data found, this sound stays silent", name);
    return false;
}

/* ------------------------------------------------------------------ the amplifier's pins */

/* The resting state: nothing floats, nothing toggles. Safe to call at any time the clocks are off,
 * and before audio_init(). */
void audio_quiet_early(void)
{
    const gpio_config_t low = { .pin_bit_mask = 1ULL << I2S_GPIO_DOUT | 1ULL << I2S_GPIO_LRCLK
#if AMP_SD_GPIO >= 0
                                | 1ULL << AMP_SD_GPIO
#endif
#if !SHARED_PIN
                                | 1ULL << I2S_GPIO_BCLK
#endif
                                , .mode = GPIO_MODE_OUTPUT };
    const int pins[] = { I2S_GPIO_DOUT, I2S_GPIO_LRCLK, AMP_SD_GPIO, SHARED_PIN ? -1 : I2S_GPIO_BCLK };
    for (size_t i = 0; i < sizeof pins / sizeof pins[0]; i++) if (pins[i] >= 0) gpio_set_level(pins[i], 0);
    gpio_config(&low);
    for (size_t i = 0; i < sizeof pins / sizeof pins[0]; i++)       /* plain GPIO, not the I2S signal */
        if (pins[i] >= 0) esp_rom_gpio_connect_out_signal(pins[i], SIG_GPIO_OUT_IDX, false, false);
#if SHARED_PIN
    /* GPIO0 is the button: never driven at rest. The board's 10 k resistor R2 holds it high. */
    const gpio_config_t in = { .pin_bit_mask = 1ULL << BUTTON_GPIO, .mode = GPIO_MODE_INPUT,
                               .pull_up_en = GPIO_PULLUP_ENABLE };
    gpio_config(&in);
#endif
}

static void clock_release(void)
{
    i2s_channel_disable(s_tx);          /* bit clock and LRCLK stop together: the amplifier goes to standby */
    audio_quiet_early();
    s_clocking = false;
}

static bool clock_take(void)
{
    if (i2s_channel_reconfig_std_gpio(s_tx, &s_pins) != ESP_OK) return false;      /* the pins are I2S again */
    if (SHARED_PIN) {
        gpio_set_drive_capability(I2S_GPIO_BCLK, GPIO_DRIVE_CAP_0);                /* weakest: safe against the button */
        gpio_input_enable(I2S_GPIO_BCLK);                                          /* still readable (see below) */
    }
    if (i2s_channel_enable(s_tx) != ESP_OK) { audio_quiet_early(); return false; }
#if AMP_SD_GPIO >= 0
    gpio_set_level(AMP_SD_GPIO, 1);     /* out of shutdown; the zeros that follow cover its wake-up */
#endif
    s_clocking = true;
    return true;
}

bool audio_button_pressed(void)
{
    /* 24 looks at uneven intervals, 1 to 5 us apart, so they cannot keep step with the 1.4 MHz clock */
    for (int i = 0; i < 24; i++) {
        if (gpio_get_level(BUTTON_GPIO)) return false;
        esp_rom_delay_us(1u + (uint32_t)(i * 7 % 5));
    }
    return true;
}

/* ------------------------------------------------------------------ mixing and playing */

static inline int sample(const clip_t *c, uint32_t i)
{
    return (int16_t)(c->pcm[2 * i] | c->pcm[2 * i + 1] << 8);
}

/* Fill one block: BLOCK_FRAMES clip samples become 2 * BLOCK_FRAMES stereo frames at 44.1 kHz.
 * Returns false if nothing sounds. */
static bool mix(int16_t *out)
{
    static int prev;                    /* the last sample sent, for the midpoints */
    request_t req[2];
    portENTER_CRITICAL(&s_lock);
    req[0] = s_req[0]; req[1] = s_req[1];
    s_req[0].set = s_req[1].set = false;
    portEXIT_CRITICAL(&s_lock);
    for (int k = 0; k < 2; k++) {
        if (!req[k].set) continue;
        if (s_voice[k].clip) s_voice[2 + k] = s_voice[k];           /* the old one fades out */
        s_voice[k] = (voice_t){ .clip = req[k].clip };              /* the new one fades in from 0 */
    }
    bool any = false;
    for (int j = 0; j < V_COUNT; j++) any |= s_voice[j].clip != NULL;
    if (!any) { prev = 0; return false; }

    for (int i = 0; i < BLOCK_FRAMES; i++) {
        int v = 0;
        for (int j = 0; j < V_COUNT; j++) {
            voice_t *vc = &s_voice[j];
            if (!vc->clip) continue;
            if (j >= V_ONCE_LEAVING) {
                vc->gain -= GAIN_STEP;
                if (vc->gain <= 0) { vc->clip = NULL; continue; }
            } else {
                vc->gain += GAIN_STEP;
                if (vc->gain > GAIN_ONE) vc->gain = GAIN_ONE;
                if (j == V_ONCE) {                                  /* fade the last 5 ms of a one-shot */
                    uint32_t left = vc->clip->frames - vc->pos;
                    if (left < FADE_FRAMES && vc->gain > (int)left * GAIN_STEP) vc->gain = (int)left * GAIN_STEP;
                }
            }
            v += sample(vc->clip, vc->pos) * vc->gain / GAIN_ONE;
            if (++vc->pos >= vc->clip->frames) {
                if (j == V_REP || j == V_REP_LEAVING) vc->pos = 0;
                else vc->clip = NULL;
            }
        }
        v = sound_master_gain(v);                                  /* SOUND_MASTER_GAIN_PCT, sound.h */
        v = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
        int mid = (prev + v) / 2;
        out[4 * i] = out[4 * i + 1] = (int16_t)mid;
        out[4 * i + 2] = out[4 * i + 3] = (int16_t)v;
        prev = v;
    }
    return true;
}

static void audio_task(void *arg)
{
    static int16_t block[BLOCK_FRAMES * 4], zeros[BLOCK_FRAMES * 4];
    int tail = 0;                       /* blocks of silence still owed so the driver's buffer plays out */
    size_t done;
    (void)arg;
    for (;;) {
        bool sounding = mix(block);
        if (!sounding) {
            if (!s_clocking || tail == 0) {
                if (s_clocking) clock_release();
                ulTaskNotifyTake(pdTRUE, portMAX_DELAY);    /* sleep until sound_play() / sound_loop() */
                continue;
            }
            memset(block, 0, sizeof block);
            tail--;
        } else {
            tail = DMA_BLOCKS + 1;
            if (!s_clocking) {
                if (!clock_take()) {
                    ESP_LOGE(TAG, "I2S would not start; no sound");
                    memset(s_voice, 0, sizeof s_voice);
                    vTaskDelay(pdMS_TO_TICKS(1000));
                    continue;
                }
                /* 11.6 ms of zeros first: the amplifier takes up to 7.5 ms to wake from standby */
                i2s_channel_write(s_tx, zeros, sizeof zeros, &done, pdMS_TO_TICKS(500));
            }
        }
        i2s_channel_write(s_tx, block, sizeof block, &done, pdMS_TO_TICKS(500));
    }
}

/* ------------------------------------------------------------------ firmware/logic/sound.h */

static void request(int which, const clip_t *c)
{
    portENTER_CRITICAL(&s_lock);
    s_req[which] = (request_t){ .clip = c, .set = true };
    portEXIT_CRITICAL(&s_lock);
    if (s_task) xTaskNotifyGive(s_task);
}

static const clip_t *clip_of(sound_slot_t slot)
{
    return slot >= 0 && slot < SOUND_SLOT_COUNT && s_clip[slot].pcm ? &s_clip[slot] : NULL;
}

uint32_t sound_length_ms(sound_slot_t slot)
{
    const clip_t *c = clip_of(slot);
    return c ? (uint32_t)((uint64_t)c->frames * 1000u / CLIP_RATE) : 0;
}

void sound_play(sound_slot_t slot)
{
    const clip_t *c = clip_of(slot);
    ESP_LOGI(TAG, "once: %s", sound_slot_info(slot) ? sound_slot_info(slot)->name : "?");
    if (c) request(V_ONCE, c);
}

void sound_loop(sound_slot_t slot)
{
    if (slot == SOUND_NONE) ESP_LOGI(TAG, "repeat stop");
    else ESP_LOGI(TAG, "repeat start: %s", sound_slot_info(slot)->name);
    request(V_REP, clip_of(slot));
}

/* ------------------------------------------------------------------ start-up */

esp_err_t audio_init(void)
{
    uint32_t bytes = 0;
    int n = 0;
#define X(id, name, mode, len, when) \
    if (wav_open(wav_##id##_start, (size_t)(wav_##id##_end - wav_##id##_start), name, &s_clip[SOUND_##id])) { \
        n++; bytes += s_clip[SOUND_##id].frames * 2; }
    SOUND_SLOT_TABLE(X)
#undef X
    ESP_LOGI(TAG, "%d of %d sound clips ready, %u kB in flash", n, (int)SOUND_SLOT_COUNT, (unsigned)(bytes / 1024));

    audio_quiet_early();                /* again, in case app_main was changed */

    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan.dma_desc_num = DMA_BLOCKS;
    chan.dma_frame_num = BLOCK_FRAMES * 2;
    chan.auto_clear = true;             /* silence, not a stuck note, if the task is ever late */
    esp_err_t err = i2s_new_channel(&chan, &s_tx, NULL);
    if (err != ESP_OK) { ESP_LOGE(TAG, "i2s_new_channel: %s", esp_err_to_name(err)); return err; }

    const i2s_std_config_t std = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(OUT_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = s_pins,
    };
    err = i2s_channel_init_std_mode(s_tx, &std);
    if (err != ESP_OK) { ESP_LOGE(TAG, "i2s_channel_init_std_mode: %s", esp_err_to_name(err)); return err; }
    audio_quiet_early();                /* that made the pins I2S outputs; back to rest until a sound plays */

    if (xTaskCreatePinnedToCore(audio_task, "audio", 4096, NULL, 6, &s_task, 0) != pdPASS) return ESP_ERR_NO_MEM;
    ESP_LOGI(TAG, "I2S amplifier on DOUT %d, LRCLK %d, BCLK %d%s", I2S_GPIO_DOUT, I2S_GPIO_LRCLK, I2S_GPIO_BCLK,
             SHARED_PIN ? " (shared with the BOOT button)" : "");
    return ESP_OK;
}
