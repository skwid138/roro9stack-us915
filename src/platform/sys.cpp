#include "platform/sys.h"

#include <driver/temperature_sensor.h>
#include <soc/rtc.h>

namespace roro::sys {

float chipCelsius() {
    // As Arduino's temperatureRead(): the sensor set up once for -10 to 80 C, then left on.
    static temperature_sensor_handle_t sensor = nullptr;
    if (!sensor) {
        temperature_sensor_config_t config = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
        if (temperature_sensor_install(&config, &sensor) != ESP_OK) return 0;
        temperature_sensor_enable(sensor);
    }
    float c = 0;
    return temperature_sensor_get_celsius(sensor, &c) == ESP_OK ? c : 0;
}

bool setCpuMhz(uint32_t mhz) {
    // As Arduino's setCpuFrequencyMhz() for the S3: the CPU clock changes, APB stays at 80 MHz (so the
    // UARTs and timers keep their rates). Only `lora noise test` asks for it.
    rtc_cpu_freq_config_t config;
    if (!rtc_clk_cpu_freq_mhz_to_config(mhz, &config)) return false;
    rtc_clk_cpu_freq_set_config(&config);
    return true;
}

}  // namespace roro::sys
