#include "Protocols.h"

namespace ch {

namespace {

// Builds a duration list, merging consecutive marks or spaces.
struct Builder {
    std::vector<uint32_t>& v;
    explicit Builder(std::vector<uint32_t>& out) : v(out) {}
    bool lastIsMark() const { return v.size() % 2 == 1; }
    void mark(uint32_t us) {
        if (lastIsMark()) v.back() += us; else v.push_back(us);
    }
    void space(uint32_t us) {
        if (v.empty()) return;  // a signal never starts with a space
        if (!lastIsMark()) v.back() += us; else v.push_back(us);
    }
    uint32_t total() const {
        uint32_t t = 0;
        for (auto d : v) t += d;
        return t;
    }
    // Pads the frame with silence so that it lasts `periodUs` in total.
    void padTo(uint32_t periodUs, uint32_t minGapUs) {
        uint32_t t = total();
        space(t + minGapUs < periodUs ? periodUs - t : minGapUs);
    }
};

void pulseDistance(Builder& b, uint64_t bits, int n, uint32_t markUs, uint32_t zeroUs, uint32_t oneUs) {
    for (int i = 0; i < n; i++) {
        b.mark(markUs);
        b.space(((bits >> i) & 1) ? oneUs : zeroUs);
    }
}

uint8_t rcToggle = 0;

void necFrame(std::vector<uint32_t>& f, uint64_t bits, int n) {
    Builder b(f);
    b.mark(9000);
    b.space(4500);
    pulseDistance(b, bits, n, 560, 560, 1690);
    b.mark(560);
    b.padTo(108000, 20000);
}

void necRepeat(std::vector<uint32_t>& f) {
    Builder b(f);
    b.mark(9000);
    b.space(2250);
    b.mark(560);
    b.padTo(108000, 20000);
}

// Manchester coding: `firstHalfMarkForOne` is false for RC5 (a 1 is space then mark)
// and true for RC6 (a 1 is mark then space).
void manchester(Builder& b, bool bit, uint32_t halfUs, bool firstHalfMarkForOne) {
    bool markFirst = firstHalfMarkForOne ? bit : !bit;
    if (markFirst) { b.mark(halfUs); b.space(halfUs); }
    else { b.space(halfUs); b.mark(halfUs); }
}

}  // namespace

bool isSupportedProtocol(const std::string& p) {
    return p == "NEC" || p == "NECext" || p == "NEC42" || p == "NEC42ext" || p == "Samsung32" ||
           p == "SIRC" || p == "SIRC15" || p == "SIRC20" || p == "RC5" || p == "RC5X" || p == "RC6";
}

bool encodeParsed(const std::string& p, uint32_t a, uint32_t c, IrSignal& out) {
    out.clear();
    if (p == "NEC" || p == "NECext") {
        uint64_t bits;
        if (p == "NEC") {
            bits = (a & 0xFF) | ((~a & 0xFF) << 8) | ((c & 0xFF) << 16) | ((uint64_t)(~c & 0xFF) << 24);
        } else {
            bits = (a & 0xFFFF) | ((uint64_t)(c & 0xFFFF) << 16);
        }
        out.freqHz = 38000;
        necFrame(out.once, bits, 32);
        necRepeat(out.repeat);
        return true;
    }
    if (p == "NEC42" || p == "NEC42ext") {
        uint64_t bits;
        if (p == "NEC42") {
            uint64_t ad = a & 0x1FFF, cm = c & 0xFF;
            bits = ad | ((~ad & 0x1FFF) << 13) | (cm << 26) | ((~cm & 0xFF) << 34);
        } else {
            bits = (uint64_t)(a & 0x3FFFFFF) | ((uint64_t)(c & 0xFFFF) << 26);
        }
        out.freqHz = 38000;
        necFrame(out.once, bits, 42);
        necRepeat(out.repeat);
        return true;
    }
    if (p == "Samsung32") {
        uint64_t bits = (a & 0xFF) | ((a & 0xFF) << 8) | ((c & 0xFF) << 16) | ((uint64_t)(~c & 0xFF) << 24);
        out.freqHz = 38000;
        Builder b(out.once);
        b.mark(4500);
        b.space(4500);
        pulseDistance(b, bits, 32, 560, 560, 1690);
        b.mark(560);
        b.padTo(108000, 20000);
        out.repeat = out.once;
        return true;
    }
    if (p == "SIRC" || p == "SIRC15" || p == "SIRC20") {
        int addrBits = p == "SIRC" ? 5 : (p == "SIRC15" ? 8 : 13);
        std::vector<uint32_t> frame;
        Builder b(frame);
        b.mark(2400);
        for (int i = 0; i < 7; i++) { b.space(600); b.mark(((c >> i) & 1) ? 1200 : 600); }
        for (int i = 0; i < addrBits; i++) { b.space(600); b.mark(((a >> i) & 1) ? 1200 : 600); }
        b.padTo(45000, 10000);
        out.freqHz = 40000;
        for (int k = 0; k < 3; k++) out.once.insert(out.once.end(), frame.begin(), frame.end());
        out.repeat = frame;
        return true;
    }
    if (p == "RC5" || p == "RC5X") {
        const uint32_t h = 889;
        rcToggle ^= 1;
        bool field = !(c & 0x40);  // RC5X commands 64..127 clear the second start bit
        bool bits[14];
        bits[0] = true;
        bits[1] = field;
        bits[2] = rcToggle;
        for (int i = 0; i < 5; i++) bits[3 + i] = (a >> (4 - i)) & 1;
        for (int i = 0; i < 6; i++) bits[8 + i] = (c >> (5 - i)) & 1;
        std::vector<uint32_t> frame;
        Builder b(frame);
        for (int i = 0; i < 14; i++) manchester(b, bits[i], h, false);
        b.padTo(113778, 20000);
        out.freqHz = 36000;
        out.once = frame;
        out.repeat = frame;  // RC5 repeats the same frame, toggle unchanged
        return true;
    }
    if (p == "RC6") {
        const uint32_t t = 444;
        rcToggle ^= 1;
        std::vector<uint32_t> frame;
        Builder b(frame);
        b.mark(6 * t);
        b.space(2 * t);
        manchester(b, true, t, true);                 // start bit
        for (int i = 0; i < 3; i++) manchester(b, false, t, true);  // mode 0
        manchester(b, rcToggle, 2 * t, true);         // trailer bit, double length
        for (int i = 7; i >= 0; i--) manchester(b, (a >> i) & 1, t, true);
        for (int i = 7; i >= 0; i--) manchester(b, (c >> i) & 1, t, true);
        b.padTo(106667, 20000);
        out.freqHz = 36000;
        out.once = frame;
        out.repeat = frame;
        return true;
    }
    return false;
}

}  // namespace ch
