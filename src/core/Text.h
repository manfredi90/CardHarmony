// Small text helpers.
#pragma once
#include <string>
#include <vector>

namespace ch {

inline std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) b--;
    return s.substr(a, b - a);
}

inline char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; }

inline bool equalsIgnoreCase(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++)
        if (lower(a[i]) != lower(b[i])) return false;
    return true;
}

inline bool containsIgnoreCase(const std::string& hay, const std::string& needle) {
    if (needle.empty()) return true;
    if (needle.size() > hay.size()) return false;
    for (size_t i = 0; i + needle.size() <= hay.size(); i++) {
        size_t j = 0;
        while (j < needle.size() && lower(hay[i + j]) == lower(needle[j])) j++;
        if (j == needle.size()) return true;
    }
    return false;
}

inline std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    size_t start = 0;
    for (size_t i = 0; i <= s.size(); i++) {
        if (i == s.size() || s[i] == sep) {
            out.push_back(s.substr(start, i - start));
            start = i + 1;
        }
    }
    return out;
}

// The display fonts are ASCII only: replace common accented letters (UTF-8).
inline std::string toAscii(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x80) { out.push_back((char)c); continue; }
        if (c == 0xC3 && i + 1 < s.size()) {
            unsigned char d = (unsigned char)s[++i];
            const char* map = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
            if (d >= 0x80 && d <= 0xBF) {
                char base = map[d - 0x80];
                out.push_back(base);
                if (d == 0xA0 || d == 0xA8 || d == 0xAC || d == 0xB2 || d == 0xB9 || d == 0x88) out.push_back('\'');
            }
            continue;
        }
        // skip other multi-byte sequences
        if (c >= 0xC0) {
            while (i + 1 < s.size() && (((unsigned char)s[i + 1]) & 0xC0) == 0x80) i++;
            out.push_back('?');
        }
    }
    return out;
}

// Makes a name safe as a file name (letters, digits, space, . _ -).
inline std::string safeFileName(const std::string& s) {
    std::string a = toAscii(s), out;
    for (char c : a) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' ||
                  c == '.' || c == '_' || c == '-';
        out.push_back(ok ? c : '_');
    }
    return trim(out);
}

}  // namespace ch
