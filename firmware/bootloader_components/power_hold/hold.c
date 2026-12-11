// The power switch, first part: the hold pin goes high before anything else.
//
// On the battery the 3.3 V regulator runs only while its enable line is up.
// The middle key raises it, and for as long as the key is down that is all
// that keeps the chip alive: the pin that takes over (hardware/wiring.md) has
// to be high before the finger is gone. The firmware gets to it only once the
// chip has started, memory test and all; this is the first thing the
// bootloader does.
//
// The pin is then held: a restart, a crash or a sleep leave it as it is. The
// firmware lets it go to switch off (components/board/power.cpp).
#include "hal/gpio_ll.h"
#include "hal/rtc_io_ll.h"
#include "sdkconfig.h"
#include "soc/gpio_struct.h"
#include "soc/rtc_io_periph.h"

// Tells the linker to keep this file: see CMakeLists.txt.
void bootloader_hooks_include(void) {
}

// Called before the bootloader has set anything up: registers only.
void bootloader_before_init(void) {
#if CONFIG_PR_PWR_PIN_HOLD >= 0
    const int pin = CONFIG_PR_PWR_PIN_HOLD;
    gpio_ll_set_level(&GPIO, pin, 1);  // the level first: the pin never drives low
    gpio_ll_func_sel(&GPIO, pin, PIN_FUNC_GPIO);
    gpio_ll_matrix_out_default(&GPIO, pin);
    gpio_ll_output_enable(&GPIO, pin);
    rtcio_ll_force_hold_enable(rtc_io_num_map[pin]);
#endif
}
