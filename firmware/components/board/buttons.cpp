// Three keys to ground, debounced on a 10 ms timer.
#include "board/board.h"
#include "driver/gpio.h"
#include "esp_rom_sys.h"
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

void emit(Input in) {
    xQueueSend(s_queue, &in, 0);
}

void tick(void*) {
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
    esp_timer_handle_t timer;
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(timer, kTickMs * 1000));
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
