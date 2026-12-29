#include "LogiDb.h"
#include <cstdlib>
#include "Text.h"

namespace ch {

namespace {
const uint16_t kMaxCommands = 1000;
const uint32_t kMaxDurations = 8192;
}  // namespace

bool LogiDb::available(Fs& fs) const {
    return fs.exists(dir_ + "/brands.txt") && fs.exists(dir_ + "/models.txt") && fs.exists(dir_ + "/codesets.idx") && fs.exists(dir_ + "/codesets.bin");
}

bool LogiDb::brands(Fs& fs, const std::string& filter, std::vector<Brand>& out, size_t limit) const {
    out.clear();
    auto r = fs.open(dir_ + "/brands.txt");
    if (!r) return false;
    std::string line;
    while (r->readLine(line)) {
        auto f = split(line, '\t');
        if (f.size() < 4) continue;
        if (!containsIgnoreCase(f[0], filter)) continue;
        out.push_back({f[0], (uint32_t)strtoul(f[1].c_str(), nullptr, 10),
                       (uint32_t)strtoul(f[2].c_str(), nullptr, 10), (uint32_t)strtoul(f[3].c_str(), nullptr, 10)});
        if (out.size() >= limit) break;
    }
    return true;
}

bool LogiDb::models(Fs& fs, const Brand& brand, const std::string& filter, std::vector<Model>& out,
                    size_t limit) const {
    out.clear();
    auto r = fs.open(dir_ + "/models.txt");
    if (!r || !r->seek(brand.offset)) return false;
    const uint32_t end = brand.offset + brand.length;
    std::string line;
    while (r->pos() < end && r->readLine(line)) {
        auto f = split(line, '\t');
        if (f.size() < 3) continue;
        if (!containsIgnoreCase(f[0], filter)) continue;
        out.push_back({f[0], atoi(f[1].c_str()), (uint32_t)strtoul(f[2].c_str(), nullptr, 10),
                       f.size() > 3 ? f[3] : std::string()});
        if (out.size() >= limit) break;
    }
    return true;
}

bool LogiDb::commands(Fs& fs, uint32_t codeset, std::vector<Command>& out) const {
    out.clear();
    auto idx = fs.open(dir_ + "/codesets.idx");
    if (!idx || !idx->seek(codeset * 4)) return false;
    uint32_t off;
    if (!idx->readU32(off)) return false;
    auto r = fs.open(dir_ + "/codesets.bin");
    if (!r) return false;
    // A damaged file must give an error, never a crash: everything read is checked
    // against the limits of the real database (at most 388 commands, 2444 durations).
    const uint32_t size = r->size();
    if (off + 2 > size || !r->seek(off)) return false;
    uint16_t n;
    if (!r->readU16(n) || n == 0 || n > kMaxCommands) return false;
    for (uint16_t i = 0; i < n; i++) {
        uint32_t start = r->pos();
        uint8_t len;
        if (r->read(&len, 1) != 1) return false;
        std::string name(len, '\0');
        if (len && r->read((uint8_t*)&name[0], len) != len) return false;
        uint16_t freq;
        uint8_t nd;
        if (!r->readU16(freq) || r->read(&nd, 1) != 1 || nd == 0 || freq == 0) return false;
        uint32_t skip = 2u * nd;
        if (!r->seek(r->pos() + skip)) return false;
        uint16_t nOnce, nRep;
        if (!r->readU16(nOnce) || !r->readU16(nRep)) return false;
        uint32_t total = nOnce + nRep;
        if (total == 0 || total > kMaxDurations) return false;
        uint32_t bytes = nd <= 16 ? (total + 1) / 2 : total;
        if (r->pos() + bytes > size || !r->seek(r->pos() + bytes)) return false;
        out.push_back({name, start});
    }
    return true;
}

bool LogiDb::load(Fs& fs, const Command& cmd, IrSignal& out) const {
    out.clear();
    auto r = fs.open(dir_ + "/codesets.bin");
    if (!r || !r->seek(cmd.offset)) return false;
    uint8_t len;
    if (r->read(&len, 1) != 1 || !r->seek(r->pos() + len)) return false;
    uint16_t freqWord;
    uint8_t nd;
    if (!r->readU16(freqWord) || r->read(&nd, 1) != 1 || nd == 0 || freqWord == 0) return false;
    std::vector<uint16_t> durs(nd);
    for (auto& d : durs)
        if (!r->readU16(d)) return false;
    uint16_t nOnce, nRep;
    if (!r->readU16(nOnce) || !r->readU16(nRep)) return false;
    uint32_t total = nOnce + nRep;
    if (total == 0 || total > kMaxDurations) return false;
    std::vector<uint8_t> raw(nd <= 16 ? (total + 1) / 2 : total);
    if (!raw.empty() && r->read(raw.data(), raw.size()) != raw.size()) return false;
    const double unitUs = freqWord * 0.241246;  // one carrier cycle, as Pronto defines it
    out.freqHz = (uint32_t)(1e6 / unitUs + 0.5);
    for (uint32_t i = 0; i < total; i++) {
        uint8_t ix = nd <= 16 ? ((i % 2 == 0) ? (raw[i / 2] >> 4) : (raw[i / 2] & 0x0F)) : raw[i];
        if (ix >= nd) return false;
        uint32_t us = (uint32_t)(durs[ix] * unitUs + 0.5);
        if (i < nOnce) out.once.push_back(us);
        else out.repeat.push_back(us);
    }
    return out.valid();
}

const char* LogiDb::typeName(int t) {
    switch (t) {
        case 1: return "TV";
        case 2: return "VCR";
        case 3: return "CD";
        case 4: return "DVD";
        default: return "";
    }
}

}  // namespace ch
