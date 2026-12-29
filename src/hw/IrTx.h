// Infrared transmitter on the Cardputer's IR LED, driven by the ESP32-S3 RMT peripheral.
#pragma once
#include <vector>
#include "../core/IrSignal.h"

namespace ch {

class IrTx {
public:
    bool begin(int pin);
    // Plays the press part of a signal (or the repeat part, if the signal has no press part).
    bool sendOnce(const IrSignal& s);
    // Plays the part sent while a key is held (the press part again, if there is none).
    // Returns false for a signal that does not repeat.
    bool sendRepeat(const IrSignal& s);
    // Plays the part sent when the key comes up, if there is one.
    void sendTail(const IrSignal& s);
    // The silence a code ends with is not waited for: these milliseconds of it are left,
    // and the next code waits for them by itself.
    uint32_t busyMs() const;

private:
    bool play(const std::vector<uint32_t>& durations, uint32_t freqHz, float duty, uint32_t extraGapUs);
    int pin_ = -1;
    uint32_t carrier_ = 0;
    float duty_ = 0;
    int64_t readyAt_ = 0;  // microseconds since boot
};

}  // namespace ch
