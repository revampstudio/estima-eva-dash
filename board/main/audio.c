/* audio.c - the sound clips, from flash, through the board's MAX98357 I2S amplifier.
 * NOT TESTED ON HARDWARE.
 *
 * This is the board's side of firmware/logic/sound.h: sound_play(), sound_loop() and
 * sound_length_ms(). It behaves like the simulator's player (sim/sim_sound.c, sounds/README.md):
 *  - one voice for one-shot sounds (a new one cuts off the one still playing) and one for the
 *    repeating sound; when both sound at once they are added and limited to full scale;
 *  - the calls never block: they set a voice and wake the audio task, which does the I2S writes.
 *
 * The clips are sounds/<slot>.wav, linked into the app image by main/CMakeLists.txt, and played
 * as they are: 16-bit mono PCM at 22 050 Hz, sent to both I2S channels (the amplifier plays
 * left, right or their mean depending on a resistor we cannot see).
 *
 * The BOOT button and the bit clock share GPIO0 on V1.1+ boards (board_config.h). So:
 *  - while nothing plays the I2S channel is switched off and the pin is an input with a pull-up:
 *    the button reads normally, and with no bit clock the MAX98357 shuts itself down (no hiss);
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
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "audio";

#define AUDIO_RATE      22050u      /* sounds/README.md: every clip is 16-bit mono at this rate */
#define BLOCK_FRAMES    256         /* 11.6 ms per write */
#define DMA_BLOCKS      4           /* what the driver buffers: 46 ms, the longest a cut-off sound runs on */
#define SHARED_PIN      (I2S_GPIO_BCLK == BUTTON_GPIO)

/* the embedded files: _binary_<slot>_wav_start / _end for every slot in SOUND_SLOT_TABLE */
#define X(id, name, mode, len, when) \
    extern const uint8_t wav_##id##_start[] asm("_binary_" name "_wav_start"); \
    extern const uint8_t wav_##id##_end[]   asm("_binary_" name "_wav_end");
SOUND_SLOT_TABLE(X)
#undef X

typedef struct { const uint8_t *pcm; uint32_t frames; } clip_t;     /* pcm: little-endian int16, mono */
static clip_t s_clip[SOUND_SLOT_COUNT];

typedef struct { const clip_t *clip; uint32_t pos; } voice_t;
static voice_t s_once, s_rep;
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
            if (format != 1 || channels != 1 || bits != 16 || rate != AUDIO_RATE) {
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

/* ------------------------------------------------------------------ the bit-clock pin */

static void clock_release(void)
{
    i2s_channel_disable(s_tx);
    if (SHARED_PIN) {
        const gpio_config_t in = { .pin_bit_mask = 1ULL << BUTTON_GPIO, .mode = GPIO_MODE_INPUT,
                                   .pull_up_en = GPIO_PULLUP_ENABLE };
        gpio_config(&in);
    }
    s_clocking = false;
}

static bool clock_take(void)
{
    if (SHARED_PIN) {
        if (i2s_channel_reconfig_std_gpio(s_tx, &s_pins) != ESP_OK) return false;  /* the pin is the clock again */
        gpio_set_drive_capability(I2S_GPIO_BCLK, GPIO_DRIVE_CAP_0);                /* weakest: safe against the button */
        gpio_input_enable(I2S_GPIO_BCLK);                                          /* still readable (see below) */
    }
    if (i2s_channel_enable(s_tx) != ESP_OK) return false;
    s_clocking = true;
    return true;
}

bool audio_button_pressed(void)
{
    /* 24 looks at uneven intervals, 1 to 5 us apart, so they cannot keep step with the 705.6 kHz clock */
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

/* Fill one block (stereo, the same sample on both sides). Returns false if both voices are silent. */
static bool mix(int16_t *out)
{
    voice_t once, rep;
    portENTER_CRITICAL(&s_lock);
    once = s_once;
    rep = s_rep;
    /* claim this block now, so a sound_play() that arrives meanwhile is not overwritten below */
    if (s_once.clip) { s_once.pos += BLOCK_FRAMES; if (s_once.pos >= s_once.clip->frames) s_once.clip = NULL; }
    if (s_rep.clip) s_rep.pos = (s_rep.pos + BLOCK_FRAMES) % s_rep.clip->frames;
    portEXIT_CRITICAL(&s_lock);
    if (!once.clip && !rep.clip) return false;

    for (int i = 0; i < BLOCK_FRAMES; i++) {
        int v = 0;
        if (once.clip && once.pos < once.clip->frames) v += sample(once.clip, once.pos++);
        if (rep.clip) { v += sample(rep.clip, rep.pos); if (++rep.pos >= rep.clip->frames) rep.pos = 0; }
        v = v * AUDIO_VOLUME_PCT / 100;
        v = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
        out[2 * i] = out[2 * i + 1] = (int16_t)v;
    }
    return true;
}

static void audio_task(void *arg)
{
    static int16_t block[BLOCK_FRAMES * 2];
    int tail = 0;                       /* blocks of silence still owed so the driver's buffer plays out */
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
            if (!s_clocking && !clock_take()) {
                ESP_LOGE(TAG, "I2S would not start; no sound");
                vTaskDelay(pdMS_TO_TICKS(1000));
                continue;
            }
        }
        size_t done;
        i2s_channel_write(s_tx, block, sizeof block, &done, pdMS_TO_TICKS(500));
    }
}

/* ------------------------------------------------------------------ firmware/logic/sound.h */

static void set_voice(voice_t *v, const clip_t *c)
{
    portENTER_CRITICAL(&s_lock);
    v->clip = c;
    v->pos = 0;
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
    return c ? (uint32_t)((uint64_t)c->frames * 1000u / AUDIO_RATE) : 0;
}

void sound_play(sound_slot_t slot)
{
    const clip_t *c = clip_of(slot);
    ESP_LOGI(TAG, "once: %s", sound_slot_info(slot) ? sound_slot_info(slot)->name : "?");
    if (c) set_voice(&s_once, c);
}

void sound_loop(sound_slot_t slot)
{
    if (slot == SOUND_NONE) ESP_LOGI(TAG, "repeat stop");
    else ESP_LOGI(TAG, "repeat start: %s", sound_slot_info(slot)->name);
    set_voice(&s_rep, clip_of(slot));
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

    /* the button reads as a plain input until the first sound */
    const gpio_config_t in = { .pin_bit_mask = 1ULL << BUTTON_GPIO, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE };
    gpio_config(&in);

    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan.dma_desc_num = DMA_BLOCKS;
    chan.dma_frame_num = BLOCK_FRAMES;
    chan.auto_clear = true;             /* silence, not a stuck note, if the task is ever late */
    esp_err_t err = i2s_new_channel(&chan, &s_tx, NULL);
    if (err != ESP_OK) { ESP_LOGE(TAG, "i2s_new_channel: %s", esp_err_to_name(err)); return err; }

    const i2s_std_config_t std = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = s_pins,
    };
    err = i2s_channel_init_std_mode(s_tx, &std);
    if (err != ESP_OK) { ESP_LOGE(TAG, "i2s_channel_init_std_mode: %s", esp_err_to_name(err)); return err; }
    if (SHARED_PIN) gpio_config(&in);   /* that made GPIO0 an output; give it back until a sound plays */

    if (xTaskCreatePinnedToCore(audio_task, "audio", 4096, NULL, 6, &s_task, 0) != pdPASS) return ESP_ERR_NO_MEM;
    ESP_LOGI(TAG, "I2S amplifier on DOUT %d, LRCLK %d, BCLK %d%s", I2S_GPIO_DOUT, I2S_GPIO_LRCLK, I2S_GPIO_BCLK,
             SHARED_PIN ? " (shared with the BOOT button)" : "");
    return ESP_OK;
}
