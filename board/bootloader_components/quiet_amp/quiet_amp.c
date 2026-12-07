/* quiet_amp.c - put the speaker amplifier's data inputs at rest as early as software can.
 * NOT TESTED ON HARDWARE.
 *
 * The MAX98357's DIN and LRCLK pins hang on GPIO17 and GPIO18 with no resistor to hold them, so
 * from reset until something drives them they float. This hook runs at the start of the
 * second-stage bootloader, before it reads the partition table or loads the app, and drives both
 * low. The pins keep that state into the app (audio_quiet_early() in main/audio.c repeats it).
 *
 * The bit clock pin is left alone here: on V1.1+ boards it is GPIO0, the BOOT button, which the
 * board already holds high with a 10 k resistor. Nothing runs earlier than this except the chip's
 * ROM, which cannot be changed.
 */
#include "board_config.h"
#include "esp_rom_gpio.h"
#include "hal/gpio_ll.h"
#include "soc/gpio_sig_map.h"

void bootloader_hooks_include(void) {}      /* named in CMakeLists.txt so this file is linked in */

static void drive_low(int gpio)
{
    if (gpio < 0) return;
    esp_rom_gpio_pad_select_gpio((uint32_t)gpio);
    gpio_ll_set_level(&GPIO, (uint32_t)gpio, 0);
    esp_rom_gpio_connect_out_signal((uint32_t)gpio, SIG_GPIO_OUT_IDX, false, false);
    gpio_ll_output_enable(&GPIO, (uint32_t)gpio);
}

void bootloader_before_init(void)
{
    drive_low(AMP_SD_GPIO);                 /* -1 unless the board was modified: then the amplifier stays off */
    drive_low(I2S_GPIO_DOUT);
    drive_low(I2S_GPIO_LRCLK);
#if I2S_GPIO_BCLK != BUTTON_GPIO
    drive_low(I2S_GPIO_BCLK);               /* a V1.0 board: the clock has its own pin */
#endif
}
