// An infrared signal ready to be played: carrier and durations in microseconds.
#pragma once
#include <cstdint>
#include <vector>

namespace ch {

struct IrSignal {
    uint32_t freqHz = 38000;     // 0 = no carrier
    float duty = 0.33f;
    // Durations in microseconds, alternating mark, space, mark... starting with a mark.
    // An odd count is fine: a trailing gap is added by the player.
    // An even count ends with the silence that belongs to the code.
    std::vector<uint32_t> once;    // what a press sends
    std::vector<uint32_t> repeat;  // what is sent again and again while the key is held
    std::vector<uint32_t> tail;    // what is sent when the key comes up, however long it was held
    bool holds = true;             // false: a held key sends nothing more than a press
    uint32_t repeatGapUs = 0;      // extra silence after each repeat, when the frame lacks it

    bool valid() const { return !once.empty() || !repeat.empty(); }
    void clear() { *this = IrSignal(); }
};

}  // namespace ch
