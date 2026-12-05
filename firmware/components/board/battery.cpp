// Battery voltage through a resistor divider on an ADC1 pin.
#include "board/board.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "sdkconfig.h"

namespace board {

namespace {

constexpr char TAG[] = "battery";
adc_oneshot_unit_handle_t s_adc = nullptr;
adc_cali_handle_t s_cali = nullptr;
adc_channel_t s_channel = ADC_CHANNEL_0;
int s_filteredMv = 0;

// Open-circuit voltage of a single LiPo cell against remaining charge.
struct Point {
    int mv, pct;
};
const Point kCurve[] = {{4150, 100}, {4050, 90}, {3950, 80}, {3870, 70}, {3810, 60}, {3760, 50},
                        {3720, 40},  {3690, 30}, {3650, 20}, {3580, 10}, {3450, 5},  {3300, 0}};

}  // namespace

void batteryInit() {
    if (CONFIG_PR_BATTERY_PIN < 0) return;
    adc_unit_t unit;
    if (adc_oneshot_io_to_channel(CONFIG_PR_BATTERY_PIN, &unit, &s_channel) != ESP_OK || unit != ADC_UNIT_1) {
        ESP_LOGW(TAG, "GPIO %d is not an ADC1 input: battery reading disabled", CONFIG_PR_BATTERY_PIN);
        return;
    }
    adc_oneshot_unit_init_cfg_t init = {};
    init.unit_id = ADC_UNIT_1;
    if (adc_oneshot_new_unit(&init, &s_adc) != ESP_OK) return;
    adc_oneshot_chan_cfg_t ch = {};
    ch.atten = ADC_ATTEN_DB_12;
    ch.bitwidth = ADC_BITWIDTH_DEFAULT;
    adc_oneshot_config_channel(s_adc, s_channel, &ch);

    adc_cali_curve_fitting_config_t cali = {};
    cali.unit_id = ADC_UNIT_1;
    cali.chan = s_channel;
    cali.atten = ADC_ATTEN_DB_12;
    cali.bitwidth = ADC_BITWIDTH_DEFAULT;
    if (adc_cali_create_scheme_curve_fitting(&cali, &s_cali) != ESP_OK) s_cali = nullptr;
}

int batteryMillivolts() {
    if (!s_adc) return -1;
    int sum = 0, n = 0;
    for (int i = 0; i < 8; ++i) {
        int raw = 0, mv = 0;
        if (adc_oneshot_read(s_adc, s_channel, &raw) != ESP_OK) continue;
        if (s_cali && adc_cali_raw_to_voltage(s_cali, raw, &mv) == ESP_OK) sum += mv;
        else sum += raw * 3100 / 4095;
        ++n;
    }
    if (!n) return -1;
    const int mv = (sum / n) * CONFIG_PR_BATTERY_DIVIDER_X100 / 100;
    // Smooth out the dips caused by radio bursts.
    s_filteredMv = s_filteredMv ? (s_filteredMv * 7 + mv) / 8 : mv;
    return s_filteredMv;
}

int batteryPercent() {
    const int mv = batteryMillivolts();
    if (mv < 0) return -1;
    if (mv < 2500) return -1;  // nothing connected to the divider
    if (mv >= kCurve[0].mv) return 100;
    for (size_t i = 1; i < sizeof(kCurve) / sizeof(kCurve[0]); ++i) {
        if (mv >= kCurve[i].mv) {
            const Point& hi = kCurve[i - 1];
            const Point& lo = kCurve[i];
            return lo.pct + (mv - lo.mv) * (hi.pct - lo.pct) / (hi.mv - lo.mv);
        }
    }
    return 0;
}

}  // namespace board
