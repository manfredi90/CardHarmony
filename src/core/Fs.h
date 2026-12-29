// Minimal file access used by the portable core, so the same code runs on the
// Cardputer (SD card) and on a PC for testing.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ch {

class Reader {
public:
    virtual ~Reader() = default;
    virtual size_t read(uint8_t* buf, size_t len) = 0;
    virtual bool seek(uint32_t pos) = 0;
    virtual uint32_t pos() = 0;
    virtual uint32_t size() = 0;

    // Reads one line without the line terminator. Returns false at end of file.
    bool readLine(std::string& line) {
        line.clear();
        uint8_t c;
        bool any = false;
        while (read(&c, 1) == 1) {
            any = true;
            if (c == '\n') return true;
            if (c != '\r') line.push_back((char)c);
        }
        return any;
    }
    bool readU16(uint16_t& v) {
        uint8_t b[2];
        if (read(b, 2) != 2) return false;
        v = (uint16_t)(b[0] | (b[1] << 8));
        return true;
    }
    bool readU32(uint32_t& v) {
        uint8_t b[4];
        if (read(b, 4) != 4) return false;
        v = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
        return true;
    }
};

struct DirEntry {
    std::string name;
    bool isDir;
};

class Fs {
public:
    virtual ~Fs() = default;
    virtual std::unique_ptr<Reader> open(const std::string& path) = 0;
    virtual bool exists(const std::string& path) = 0;
    virtual bool list(const std::string& dir, std::vector<DirEntry>& out) = 0;
    virtual bool writeFile(const std::string& path, const std::string& data) = 0;
    virtual bool mkdirs(const std::string& path) = 0;
    virtual bool remove(const std::string& path) = 0;
};

}  // namespace ch
