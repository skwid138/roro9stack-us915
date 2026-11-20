#include "platform/rgb_led.h"

#include <driver/rmt_encoder.h>
#include <driver/rmt_tx.h>

namespace roro {

namespace {
rmt_channel_handle_t channel = nullptr;
rmt_encoder_handle_t encoder = nullptr;
int channelPin = -1;

bool setUp(int pin) {
    if (channel && channelPin == pin) return true;
    if (channel) return false;  // one LED
    rmt_tx_channel_config_t c = {};
    c.gpio_num = static_cast<gpio_num_t>(pin);
    c.clk_src = RMT_CLK_SRC_DEFAULT;
    c.resolution_hz = 10000000;  // 0.1 us a tick, as Arduino's
    c.mem_block_symbols = 48;
    c.trans_queue_depth = 1;
    rmt_copy_encoder_config_t e = {};
    if (rmt_new_tx_channel(&c, &channel) != ESP_OK) return false;
    if (rmt_new_copy_encoder(&e, &encoder) != ESP_OK || rmt_enable(channel) != ESP_OK) {
        rmt_del_channel(channel);
        channel = nullptr;
        return false;
    }
    channelPin = pin;
    return true;
}
}  // namespace

void rgbLed(int pin, uint8_t red, uint8_t green, uint8_t blue) {
    if (!setUp(pin)) return;
    // 24 bits, green, red, blue, the most significant first: a 1 is high 0.8 us then low 0.4 us, a 0 the
    // other way round (Arduino's timings).
    rmt_symbol_word_t symbols[24];
    const uint8_t bytes[3] = {green, red, blue};
    for (int i = 0; i < 24; i++) {
        bool one = bytes[i / 8] & (0x80 >> (i % 8));
        symbols[i].level0 = 1;
        symbols[i].duration0 = one ? 8 : 4;
        symbols[i].level1 = 0;
        symbols[i].duration1 = one ? 4 : 8;
    }
    rmt_transmit_config_t t = {};
    if (rmt_transmit(channel, encoder, symbols, sizeof symbols, &t) == ESP_OK) rmt_tx_wait_all_done(channel, 10);
}

}  // namespace roro
