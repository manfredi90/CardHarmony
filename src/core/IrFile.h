// Flipper Zero .ir files ("IR signals file", version 1).
#pragma once
#include <string>
#include <vector>
#include "Fs.h"
#include "IrSignal.h"

namespace ch {

class IrFile {
public:
    struct Entry {
        std::string name;
        uint32_t offset;  // position of the "name:" line
    };

    // Reads the list of commands (names and positions) without loading the signals.
    bool open(Fs& fs, const std::string& path);
    const std::string& path() const { return path_; }
    const std::vector<Entry>& entries() const { return entries_; }
    int find(const std::string& name) const;  // exact match, then case-insensitive; -1 if none

    // Loads one signal. `error` explains a failure (unsupported protocol, bad data).
    bool load(Fs& fs, int index, IrSignal& out, std::string* error = nullptr, bool alternate = false) const;

    // Writes a raw .ir file from named signals (only the once part is stored).
    static std::string serializeRaw(const std::vector<std::pair<std::string, IrSignal>>& signals,
                                    const std::string& comment);

private:
    std::string path_;
    std::vector<Entry> entries_;
};

}  // namespace ch
