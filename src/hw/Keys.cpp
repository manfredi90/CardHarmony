#include "Keys.h"
#include <M5Cardputer.h>
#include <algorithm>

namespace ch {

namespace {
const char* kLabels[56] = {
    "`", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "-", "=", "del",
    "tab", "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "[", "]", "\\",
    "fn", "shift", "a", "s", "d", "f", "g", "h", "j", "k", "l", ";", "'", "enter",
    "ctrl", "opt", "alt", "z", "x", "c", "v", "b", "n", "m", ",", ".", "/", "space"};
const char kChars[56] = {'`', '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', 0,
                         0,   'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\\',
                         0,   0,   'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', 0,
                         0,   0,   0,   'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', ' '};
const char kShift[56] = {'~', '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', 0,
                         0,   'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '|',
                         0,   0,   'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', 0,
                         0,   0,   0,   'Z', 'X', 'C', 'V', 'B', 'N', 'M', '<', '>', '?', ' '};
}  // namespace

void Keys::begin() { lastActivity_ = millis(); }

void Keys::scan(std::vector<uint8_t>& now) {
    now.clear();
    for (auto& p : M5Cardputer.Keyboard.keyList()) {
        if (p.y < 0 || p.y > 3 || p.x < 0 || p.x > 13) continue;
        now.push_back((uint8_t)(p.y * 14 + p.x));
    }
}

void Keys::pump() {
    // The keyboard chip hands over one event per update and keeps the others: read until
    // nothing changes, looking at every step, so that no press is missed.
    for (int i = 0; i < 12; i++) {
        M5Cardputer.update();
        std::vector<uint8_t> now;
        scan(now);
        if (!now.empty()) lastActivity_ = millis();
        if (now == down_) break;
        auto has = [](const std::vector<uint8_t>& v, uint8_t k) { return std::find(v.begin(), v.end(), k) != v.end(); };
        for (auto k : down_)
            if (!has(now, k) && k == current_) current_ = K_NONE;
        for (auto k : now) {
            if (k == K_FN || k == K_SHIFT || k == K_CTRL || k == K_OPT || k == K_ALT || has(down_, k)) continue;
            KeyEvent ev;
            ev.key = k;
            ev.fn = has(now, K_FN);
            ev.shift = has(now, K_SHIFT);
            ev.ch = ev.shift ? kShift[k] : kChars[k];
            if (waiting_.size() < 8) waiting_.push_back({ev, true});
        }
        for (auto& w : waiting_)
            if (!has(now, w.ev.key)) w.down = false;
        down_ = now;
    }
}

bool Keys::poll(KeyEvent& ev) {
    pump();
    if (waiting_.empty()) return false;
    ev = waiting_.front().ev;
    current_ = waiting_.front().down ? ev.key : (uint8_t)K_NONE;
    waiting_.erase(waiting_.begin());
    return true;
}

bool Keys::isHeld() {
    pump();
    return current_ != K_NONE;
}

const char* Keys::label(uint8_t key) { return key < 56 ? kLabels[key] : "?"; }

uint8_t Keys::fromLabel(const std::string& s) {
    for (uint8_t i = 0; i < 56; i++)
        if (s == kLabels[i]) return i;
    return K_NONE;
}

}  // namespace ch
