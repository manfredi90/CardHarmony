#include "IrFile.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "Protocols.h"
#include "Text.h"

namespace ch {

namespace {

bool splitKey(const std::string& line, std::string& key, std::string& value) {
    size_t c = line.find(':');
    if (c == std::string::npos) return false;
    key = trim(line.substr(0, c));
    value = trim(line.substr(c + 1));
    return true;
}

// "07 00 00 00" -> 7 (little endian bytes)
uint32_t parseLeHex(const std::string& s) {
    uint32_t v = 0;
    int shift = 0;
    const char* p = s.c_str();
    while (*p && shift < 32) {
        while (*p == ' ') p++;
        if (!*p) break;
        char* end;
        unsigned long b = strtoul(p, &end, 16);
        if (end == p) break;
        v |= (uint32_t)(b & 0xFF) << shift;
        shift += 8;
        p = end;
    }
    return v;
}

void parseDurations(const std::string& text, std::vector<uint32_t>& out) {
    const char* p = text.c_str();
    while (*p) {
        char* end;
        long v = strtol(p, &end, 10);
        if (end == p) break;
        if (v > 0) out.push_back((uint32_t)v);
        p = end;
    }
}

}  // namespace

bool IrFile::open(Fs& fs, const std::string& path) {
    path_ = path;
    entries_.clear();
    auto r = fs.open(path);
    if (!r) return false;
    std::string line, key, value;
    uint32_t pos = r->pos();
    while (r->readLine(line)) {
        if (splitKey(line, key, value) && key == "name") entries_.push_back({value, pos});
        pos = r->pos();
    }
    return true;
}

int IrFile::find(const std::string& name) const {
    for (size_t i = 0; i < entries_.size(); i++)
        if (entries_[i].name == name) return (int)i;
    for (size_t i = 0; i < entries_.size(); i++)
        if (equalsIgnoreCase(entries_[i].name, name)) return (int)i;
    return -1;
}

bool IrFile::load(Fs& fs, int index, IrSignal& out, std::string* error, bool alternate) const {
    out.clear();
    if (index < 0 || index >= (int)entries_.size()) return false;
    auto r = fs.open(path_);
    if (!r || !r->seek(entries_[index].offset)) {
        if (error) *error = "unreadable file";
        return false;
    }
    std::string line, key, value, type, protocol;
    // CardHarmony's additions to raw signals: what a held key repeats, what follows its
    // release, and the version every second press sends (docs/setup.md)
    std::string data, repeat, tail, dataAlt, repeatAlt, tailAlt;
    bool hasRepeat = false;
    uint32_t address = 0, command = 0, freq = 38000;
    float duty = 0.33f;
    bool first = true;
    while (r->readLine(line)) {
        if (!splitKey(line, key, value)) continue;
        if (key == "name") {
            if (!first) break;
            first = false;
        } else if (key == "type") type = value;
        else if (key == "protocol") protocol = value;
        else if (key == "address") address = parseLeHex(value);
        else if (key == "command") command = parseLeHex(value);
        else if (key == "frequency") freq = (uint32_t)atol(value.c_str());
        else if (key == "duty_cycle") duty = (float)atof(value.c_str());
        else if (key == "data") data = value;
        else if (key == "repeat") { repeat = value; hasRepeat = true; }
        else if (key == "tail") tail = value;
        else if (key == "data_alt") dataAlt = value;
        else if (key == "repeat_alt") repeatAlt = value;
        else if (key == "tail_alt") tailAlt = value;
    }
    if (type == "parsed") {
        if (!encodeParsed(protocol, address, command, out)) {
            if (error) *error = "protocol " + protocol + " not supported";
            return false;
        }
        return true;
    }
    if (type == "raw") {
        bool alt = alternate && !dataAlt.empty();
        parseDurations(alt ? dataAlt : data, out.once);
        if (out.once.empty()) {
            if (error) *error = "no raw data";
            return false;
        }
        out.freqHz = freq;
        out.duty = duty > 0 && duty < 1 ? duty : 0.33f;
        if (hasRepeat) {
            parseDurations(alt ? repeatAlt : repeat, out.repeat);
            parseDurations(alt ? tailAlt : tail, out.tail);
            out.holds = !out.repeat.empty();
        } else {
            out.repeatGapUs = 40000;  // raw data rarely ends with its own gap
        }
        return true;
    }
    if (error) *error = "type " + type + " unknown";
    return false;
}

std::string IrFile::serializeRaw(const std::vector<std::pair<std::string, IrSignal>>& signals,
                                 const std::string& comment) {
    std::string s = "Filetype: IR signals file\nVersion: 1\n#\n# " + comment + "\n#\n";
    char buf[32];
    bool firstEntry = true;
    for (auto& ns : signals) {
        if (!firstEntry) s += "#\n";
        firstEntry = false;
        s += "name: " + ns.first + "\ntype: raw\n";
        snprintf(buf, sizeof(buf), "frequency: %u\n", (unsigned)ns.second.freqHz);
        s += buf;
        s += "duty_cycle: 0.330000\ndata:";
        auto& v = ns.second.once.empty() ? ns.second.repeat : ns.second.once;
        for (auto d : v) {
            snprintf(buf, sizeof(buf), " %u", (unsigned)d);
            s += buf;
        }
        s += "\n";
        if (!ns.second.once.empty() && !ns.second.repeat.empty()) {
            s += "repeat:";
            for (auto d : ns.second.repeat) {
                snprintf(buf, sizeof(buf), " %u", (unsigned)d);
                s += buf;
            }
            s += "\n";
        }
    }
    return s;
}

}  // namespace ch
