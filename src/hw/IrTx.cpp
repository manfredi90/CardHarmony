#include "IrTx.h"
#include <Arduino.h>
#include <algorithm>
#include "esp32-hal-rmt.h"
#include "esp_timer.h"

namespace ch {

bool IrTx::begin(int pin) {
    pin_ = pin;
    // one tick = 1 microsecond
    if (!rmtInit(pin, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, 1000000)) return false;
    rmtSetEOT(pin, LOW);
    return true;
}

bool IrTx::sendOnce(const IrSignal& s) {
    if (!s.once.empty()) return play(s.once, s.freqHz, s.duty, 0);
    return play(s.repeat, s.freqHz, s.duty, s.repeatGapUs);
}

bool IrTx::sendRepeat(const IrSignal& s) {
    if (!s.holds) return false;
    if (!s.repeat.empty()) return play(s.repeat, s.freqHz, s.duty, 0);
    readyAt_ = std::max(readyAt_, esp_timer_get_time()) + s.repeatGapUs;
    return play(s.once, s.freqHz, s.duty, 0);
}

void IrTx::sendTail(const IrSignal& s) {
    if (!s.tail.empty()) play(s.tail, s.freqHz, s.duty, 0);
}

uint32_t IrTx::busyMs() const {
    int64_t left = readyAt_ - esp_timer_get_time();
    return left > 0 ? (uint32_t)((left + 999) / 1000) : 0;
}

bool IrTx::play(const std::vector<uint32_t>& d, uint32_t freqHz, float duty, uint32_t extraGapUs) {
    if (pin_ < 0 || d.empty()) return false;
    if (freqHz != carrier_ || duty != duty_) {
        rmtSetCarrier(pin_, freqHz > 0, false, freqHz > 0 ? freqHz : 38000, duty);
        carrier_ = freqHz;
        duty_ = duty;
    }
    // Split every duration into chunks of at most 32767 ticks, the RMT limit.
    std::vector<rmt_data_t> sym;
    sym.reserve(d.size() / 2 + 8);
    bool half = false;
    auto push = [&](uint32_t level, uint32_t us) {
        while (us > 0) {
            uint32_t chunk = us > 32767 ? 32767 : us;
            us -= chunk;
            if (!half) {
                rmt_data_t x;
                x.val = 0;
                x.level0 = level;
                x.duration0 = chunk;
                sym.push_back(x);
                half = true;
            } else {
                sym.back().level1 = level;
                sym.back().duration1 = chunk;
                half = false;
            }
        }
    };
    // The closing silence is left to readyAt_, so the keyboard and the screen go on meanwhile.
    const bool closed = d.size() % 2 == 0;
    const size_t n = closed ? d.size() - 1 : d.size();
    for (size_t i = 0; i < n; i++) push(i % 2 == 0 ? 1 : 0, d[i]);
    if (half) {
        sym.back().level1 = 0;
        sym.back().duration1 = 1;
    }
    int64_t left = readyAt_ - esp_timer_get_time();
    if (left > 3000) delay((uint32_t)(left / 1000) - 1);
    left = readyAt_ - esp_timer_get_time();
    if (left > 0) delayMicroseconds((uint32_t)left);
    bool ok = rmtWrite(pin_, sym.data(), sym.size(), 2000);
    readyAt_ = esp_timer_get_time() + (closed ? d.back() : 1000) + extraGapUs;
    return ok;
}

}  // namespace ch
