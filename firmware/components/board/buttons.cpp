// Three keys to ground, debounced on a 10 ms timer.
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

constexpr int kTickMs = 10;
constexpr int kDebounceTicks = 3;       // 30 ms
constexpr int kLongTicks = 50;          // 0.5 s
constexpr int kPowerTicks = 300;        // 3 s
constexpr int kRepeatDelayTicks = 60;   // side keys repeat after 0.6 s...
constexpr int kRepeatEveryTicks = 25;   // ...every 0.25 s

struct Button {
    gpio_num_t pin;
    Input shortPress;
    bool isOk;
    bool down = false;
    uint8_t changeTicks = 0;
    uint16_t heldTicks = 0;
    bool longSent = false;
    bool powerSent = false;
};

Button s_buttons[] = {
    {gpio_num_t(CONFIG_PR_BTN_PIN_LEFT), Input::Left, false},
    {gpio_num_t(CONFIG_PR_BTN_PIN_OK), Input::Ok, true},
    {gpio_num_t(CONFIG_PR_BTN_PIN_RIGHT), Input::Right, false},
};
QueueHandle_t s_queue = nullptr;
esp_timer_handle_t s_timer = nullptr;
volatile bool s_polling = false;   // the 10 ms timer is running
int s_quietTicks = 0;              // ticks with every key up and steady

// With every key up nothing polls: a timer firing a hundred times a second
// would never let the chip sleep. A key going down raises this interrupt (and
// wakes the chip if it was asleep), which starts the polling again.
void IRAM_ATTR onKeyDown(void*) {
    for (const Button& b : s_buttons) gpio_intr_disable(b.pin);  // level-triggered: it would fire again at once
    if (!s_polling) {
        s_polling = true;
        esp_timer_start_periodic(s_timer, kTickMs * 1000);
    }
}

void emit(Input in) {
    xQueueSend(s_queue, &in, 0);
}

void tick(void*) {
    bool busy = false;
    for (const Button& b : s_buttons) busy |= b.down || b.changeTicks != 0 || gpio_get_level(b.pin) == 0;
    s_quietTicks = busy ? 0 : s_quietTicks + 1;
    if (s_quietTicks > 5) {  // all quiet: stop polling and wait for the next key
        s_quietTicks = 0;
        s_polling = false;
        esp_timer_stop(s_timer);
        for (const Button& b : s_buttons) gpio_intr_enable(b.pin);
        return;
    }
    for (Button& b : s_buttons) {
        const bool raw = gpio_get_level(b.pin) == 0;
        if (raw != b.down) {
            if (++b.changeTicks >= kDebounceTicks) {
                b.down = raw;
                b.changeTicks = 0;
                if (b.down) {
                    b.heldTicks = 0;
                    b.longSent = b.powerSent = false;
                    if (!b.isOk) emit(b.shortPress);  // side keys act on press
                } else if (b.isOk && !b.longSent) {
                    emit(Input::Ok);  // OK acts on release, unless it was a long press
                }
            }
            continue;
        }
        b.changeTicks = 0;
        if (!b.down) continue;
        if (b.heldTicks < 0xFFFF) ++b.heldTicks;
        if (b.isOk) {
            if (!b.longSent && b.heldTicks >= kLongTicks) {
                b.longSent = true;
                emit(Input::OkLong);
            }
            if (!b.powerSent && b.heldTicks >= kPowerTicks) {
                b.powerSent = true;
                emit(Input::PowerHold);
            }
        } else if (b.heldTicks != 0xFFFF && b.heldTicks >= kRepeatDelayTicks &&
                   (b.heldTicks - kRepeatDelayTicks) % kRepeatEveryTicks == 0) {
            emit(b.shortPress);
        }
    }
}

}  // namespace

void buttonsInit() {
    s_queue = xQueueCreate(16, sizeof(Input));
    gpio_config_t io = {};
    io.mode = GPIO_MODE_INPUT;
    io.pull_up_en = GPIO_PULLUP_ENABLE;
    for (const Button& b : s_buttons) io.pin_bit_mask |= 1ULL << b.pin;
    gpio_config(&io);
    // A key already held at start-up (the one that woke the device) must not act on release.
    for (Button& b : s_buttons) {
        b.down = gpio_get_level(b.pin) == 0;
        b.longSent = b.powerSent = true;
        b.heldTicks = 0xFFFF;
    }

    esp_timer_create_args_t args = {};
    args.callback = tick;
    args.name = "buttons";
    ESP_ERROR_CHECK(esp_timer_create(&args, &s_timer));
    s_polling = true;  // from the start: a key held at power-on has to be seen released
    ESP_ERROR_CHECK(esp_timer_start_periodic(s_timer, kTickMs * 1000));

    // A low level on a key line interrupts, and wakes the chip from light sleep.
    gpio_install_isr_service(0);
    for (const Button& b : s_buttons) {
        gpio_set_intr_type(b.pin, GPIO_INTR_LOW_LEVEL);
        gpio_wakeup_enable(b.pin, GPIO_INTR_LOW_LEVEL);
        gpio_isr_handler_add(b.pin, onKeyDown, nullptr);
        gpio_intr_disable(b.pin);  // tick() enables them when it stops polling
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
    return index >= 0 && index < 3 ? int(s_buttons[index].pin) : -1;
}

bool buttonRawDown(int index) {
    return index >= 0 && index < 3 && gpio_get_level(s_buttons[index].pin) == 0;
}

int buttonLineState(int index) {
    if (index < 0 || index >= 3) return 0;
    const gpio_num_t pin = s_buttons[index].pin;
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
