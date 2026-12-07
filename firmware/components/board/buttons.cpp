// Three keys to ground, read on a 10 ms timer. What their lines mean (taps,
// holds, the two side keys together) is worked out by pr::KeyReader.
#include "board/board.h"

#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_rom_sys.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "freertos/queue.h"
#include "sdkconfig.h"

namespace board {

namespace {

constexpr int kTickMs = pr::KeyReader::kTickMs;

// Left, OK, right: the order pr::KeyReader takes them in. In RAM: the
// interrupt reads them.
DRAM_ATTR const gpio_num_t kPins[3] = {
    gpio_num_t(CONFIG_PR_BTN_PIN_LEFT),
    gpio_num_t(CONFIG_PR_BTN_PIN_OK),
    gpio_num_t(CONFIG_PR_BTN_PIN_RIGHT),
};

pr::KeyReader s_keys;
QueueHandle_t s_queue = nullptr;
esp_timer_handle_t s_timer = nullptr;
volatile bool s_polling = false;   // the 10 ms timer is running
int s_quietTicks = 0;              // ticks with every key up and steady

// With every key up nothing polls: a timer firing a hundred times a second
// would never let the chip sleep. A key going down raises this interrupt (and
// wakes the chip if it was asleep), which starts the polling again.
void IRAM_ATTR onKeyDown(void*) {
    for (const gpio_num_t pin : kPins) gpio_intr_disable(pin);  // level-triggered: it would fire again at once
    if (!s_polling) {
        s_polling = true;
        esp_timer_start_periodic(s_timer, kTickMs * 1000);
    }
}

void emit(Input in) {
    xQueueSend(s_queue, &in, 0);
}

void tick(void*) {
    bool raw[3];
    bool busy = !s_keys.idle();
    for (int i = 0; i < 3; ++i) {
        raw[i] = gpio_get_level(kPins[i]) == 0;
        busy |= raw[i];
    }
    s_quietTicks = busy ? 0 : s_quietTicks + 1;
    if (s_quietTicks > 5) {  // all quiet: stop polling and wait for the next key
        s_quietTicks = 0;
        s_polling = false;
        esp_timer_stop(s_timer);
        for (const gpio_num_t pin : kPins) gpio_intr_enable(pin);
        return;
    }
    Input said[pr::KeyReader::kMaxEvents];
    const int n = s_keys.tick(raw[0], raw[1], raw[2], said);
    for (int i = 0; i < n; ++i) emit(said[i]);
}

}  // namespace

void buttonsInit() {
    s_queue = xQueueCreate(16, sizeof(Input));
    gpio_config_t io = {};
    io.mode = GPIO_MODE_INPUT;
    io.pull_up_en = GPIO_PULLUP_ENABLE;
    for (const gpio_num_t pin : kPins) io.pin_bit_mask |= 1ULL << pin;
    gpio_config(&io);
    // A key already held at start-up (the one that woke the device) must not act on release.
    s_keys.begin(gpio_get_level(kPins[0]) == 0, gpio_get_level(kPins[1]) == 0, gpio_get_level(kPins[2]) == 0);

    esp_timer_create_args_t args = {};
    args.callback = tick;
    args.name = "buttons";
    ESP_ERROR_CHECK(esp_timer_create(&args, &s_timer));
    s_polling = true;  // from the start: a key held at power-on has to be seen released
    ESP_ERROR_CHECK(esp_timer_start_periodic(s_timer, kTickMs * 1000));

    // A low level on a key line interrupts, and wakes the chip from light sleep.
    gpio_install_isr_service(0);
    for (const gpio_num_t pin : kPins) {
        gpio_set_intr_type(pin, GPIO_INTR_LOW_LEVEL);
        gpio_wakeup_enable(pin, GPIO_INTR_LOW_LEVEL);
        gpio_isr_handler_add(pin, onKeyDown, nullptr);
        gpio_intr_disable(pin);  // tick() enables them when it stops polling
    }
    esp_sleep_enable_gpio_wakeup();
}

bool buttonsRead(Input& out, TickType_t wait) {
    return s_queue && xQueueReceive(s_queue, &out, wait) == pdTRUE;
}

void buttonsInject(Input in) {
    if (s_queue) emit(in);
}

int buttonPin(int index) {
    return index >= 0 && index < 3 ? int(kPins[index]) : -1;
}

bool buttonRawDown(int index) {
    return index >= 0 && index < 3 && gpio_get_level(kPins[index]) == 0;
}

int buttonLineState(int index) {
    if (index < 0 || index >= 3) return 0;
    const gpio_num_t pin = kPins[index];
    // A free line follows the weak resistor inside the chip, up or down; a
    // line that something holds does not. Two milliseconds are too short for
    // the debouncing to take it for a key.
    gpio_set_pull_mode(pin, GPIO_PULLDOWN_ONLY);
    esp_rom_delay_us(2000);
    const int low = gpio_get_level(pin);
    gpio_set_pull_mode(pin, GPIO_PULLUP_ONLY);
    esp_rom_delay_us(2000);
    const int high = gpio_get_level(pin);
    if (low == 0 && high == 1) return 0;  // free
    return high == 0 ? -1 : 1;            // held low (pressed, or shorted to ground) / held high
}

}  // namespace board
