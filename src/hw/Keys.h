// Cardputer keyboard: physical keys as stable codes, press events and held keys.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace ch {

// A key is identified by its position: row * 14 + column (row 0 is the top row).
enum : uint8_t {
    K_ESC = 0, K_1 = 1, K_0 = 10, K_MINUS = 11, K_EQUAL = 12, K_DEL = 13,
    K_TAB = 14, K_Q = 15, K_W = 16, K_E = 17, K_R = 18, K_T = 19, K_Y = 20, K_U = 21, K_I = 22, K_O = 23,
    K_P = 24, K_LBRACKET = 25, K_RBRACKET = 26, K_BACKSLASH = 27,
    K_FN = 28, K_SHIFT = 29, K_A = 30, K_S = 31, K_D = 32, K_F = 33, K_G = 34, K_H = 35, K_J = 36, K_K = 37,
    K_L = 38, K_SEMICOLON = 39, K_QUOTE = 40, K_ENTER = 41,
    K_CTRL = 42, K_OPT = 43, K_ALT = 44, K_Z = 45, K_X = 46, K_C = 47, K_V = 48, K_B = 49, K_N = 50,
    K_M = 51, K_COMMA = 52, K_DOT = 53, K_SLASH = 54, K_SPACE = 55,
    K_NONE = 255
};

struct KeyEvent {
    uint8_t key = K_NONE;
    bool fn = false;
    bool shift = false;
    char ch = 0;  // printable character (with shift), 0 if none
};

class Keys {
public:
    void begin();
    // Call often. Returns true and fills `ev` with the next key press. Presses made while
    // a code was going out wait their turn, as on a Harmony.
    bool poll(KeyEvent& ev);
    // Whether the key of the last press returned by poll() has been down ever since.
    bool isHeld();
    static const char* label(uint8_t key);  // short printable name, e.g. "q", "enter"
    static uint8_t fromLabel(const std::string& s);
    uint32_t lastActivityMs() const { return lastActivity_; }

private:
    struct Waiting {
        KeyEvent ev;
        bool down;  // not released yet
    };
    std::vector<uint8_t> down_;
    std::vector<Waiting> waiting_;
    uint8_t current_ = K_NONE;
    uint32_t lastActivity_ = 0;
    void pump();
    void scan(std::vector<uint8_t>& now);
};

}  // namespace ch
