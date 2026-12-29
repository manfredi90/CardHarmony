// Fs implementation on the Cardputer's microSD card.
#pragma once
#include <FS.h>
#include <SD.h>
#include <SPI.h>
#include <algorithm>
#include <cstring>
#include "../core/Fs.h"
#include "../core/Text.h"

namespace ch {

// Buffered, because the core reads text files one byte at a time.
class SdReader : public Reader {
public:
    explicit SdReader(File f) : f_(f) {}
    ~SdReader() override { f_.close(); }
    size_t read(uint8_t* buf, size_t len) override {
        size_t done = 0;
        while (done < len) {
            if (at_ >= have_) {
                start_ += have_;
                at_ = 0;
                have_ = f_.read(buf_, sizeof(buf_));
                if (have_ == 0) break;
            }
            size_t n = std::min(len - done, have_ - at_);
            memcpy(buf + done, buf_ + at_, n);
            at_ += n;
            done += n;
        }
        return done;
    }
    bool seek(uint32_t pos) override {
        if (pos >= start_ && pos < start_ + have_) {
            at_ = pos - start_;
            return true;
        }
        if (!f_.seek(pos)) return false;
        start_ = pos;
        at_ = have_ = 0;
        return true;
    }
    uint32_t pos() override { return start_ + at_; }
    uint32_t size() override { return f_.size(); }

private:
    File f_;
    uint8_t buf_[512];
    uint32_t start_ = 0;  // file position of buf_[0]
    size_t at_ = 0, have_ = 0;
};

class SdFs : public Fs {
public:
    std::unique_ptr<Reader> open(const std::string& path) override {
        File f = SD.open(path.c_str(), FILE_READ);
        if (!f || f.isDirectory()) return nullptr;
        return std::unique_ptr<Reader>(new SdReader(f));
    }
    bool exists(const std::string& path) override { return SD.exists(path.c_str()); }
    bool list(const std::string& dir, std::vector<DirEntry>& out) override {
        out.clear();
        File d = SD.open(dir.c_str());
        if (!d || !d.isDirectory()) return false;
        while (true) {
            File e = d.openNextFile();
            if (!e) break;
            std::string n = e.name();
            size_t slash = n.rfind('/');
            if (slash != std::string::npos) n = n.substr(slash + 1);
            if (!n.empty() && n[0] != '.') out.push_back({n, e.isDirectory()});
            e.close();
        }
        d.close();
        return true;
    }
    bool writeFile(const std::string& path, const std::string& data) override {
        File f = SD.open(path.c_str(), FILE_WRITE);
        if (!f) return false;
        size_t w = f.write((const uint8_t*)data.data(), data.size());
        f.close();
        return w == data.size();
    }
    bool remove(const std::string& path) override { return SD.remove(path.c_str()); }
    bool mkdirs(const std::string& path) override {
        std::string p;
        for (auto& part : split(path, '/')) {
            if (part.empty()) continue;
            p += "/" + part;
            if (!SD.exists(p.c_str())) SD.mkdir(p.c_str());
        }
        return SD.exists(path.c_str());
    }
};

// Lets the card doze off. The SD library stops the clock right after its last command, and a
// card may wait for the rest at full power, for hours: about 25 mA. Close any transfer it still
// thinks is open, then give it the clocks the SD specification asks for with the card deselected.
// The card stays mounted: the next read just works.
inline void restCard(int cs) {
    const uint8_t stop[] = {0xFF, 0x4C, 0, 0, 0, 0, 0x61, 0xFF};  // CMD12, stop transmission
    SPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
    digitalWrite(cs, LOW);
    for (uint8_t b : stop) SPI.transfer(b);
    uint32_t t = millis();
    while (SPI.transfer(0xFF) != 0xFF && millis() - t < 300) {}
    digitalWrite(cs, HIGH);
    for (int i = 0; i < 16; i++) SPI.transfer(0xFF);
    SPI.endTransaction();
}

}  // namespace ch
