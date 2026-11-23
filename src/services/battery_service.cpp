#include "battery_service.h"

#include <esp_adc/adc_cali.h>
#include <esp_adc/adc_cali_scheme.h>
#include <esp_adc/adc_oneshot.h>

#include "platform/pins.h"

namespace roro {

namespace {
// The battery's millivolts at its pin, as Arduino's analogReadMilliVolts() read them: ESP-IDF's
// one-shot ADC at 12 dB, the curve-fitting calibration in the chip's eFuses.
int readMillivolts(int pin) {
    static adc_oneshot_unit_handle_t unit = nullptr;
    static adc_cali_handle_t cali = nullptr;
    static adc_channel_t channel;
    if (!unit) {
        adc_unit_t id;
        if (adc_oneshot_io_to_channel(pin, &id, &channel) != ESP_OK) return 0;
        adc_oneshot_unit_init_cfg_t u = {};
        u.unit_id = id;
        if (adc_oneshot_new_unit(&u, &unit) != ESP_OK) return 0;
        adc_oneshot_chan_cfg_t c = {};
        c.atten = ADC_ATTEN_DB_12;
        c.bitwidth = ADC_BITWIDTH_DEFAULT;
        adc_oneshot_config_channel(unit, channel, &c);
        adc_cali_curve_fitting_config_t f = {};
        f.unit_id = id;
        f.chan = channel;
        f.atten = ADC_ATTEN_DB_12;
        f.bitwidth = ADC_BITWIDTH_DEFAULT;
        adc_cali_create_scheme_curve_fitting(&f, &cali);
    }
    int raw = 0, mv = 0;
    if (adc_oneshot_read(unit, channel, &raw) != ESP_OK) return 0;
    return cali && adc_cali_raw_to_voltage(cali, raw, &mv) == ESP_OK ? mv : 0;
}
}  // namespace

void BatteryService::tick(uint32_t) {
    lastRaw_ = readMillivolts(pins::kBatteryAdc) * 2;  // through a 1:2 divider
    estimator_.addSample(lastRaw_);
    int percent = estimator_.percent();
    if (percent != reportedPercent_) {
        reportedPercent_ = percent;
        bus_.publish(Event::withValues(EventType::BatteryChanged, percent, estimator_.millivolts()));
    }
}

}  // namespace roro
