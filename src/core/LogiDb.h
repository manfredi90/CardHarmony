// Reader for the database built by tools/build_db.py from the Logitech Harmony IR archive.
#pragma once
#include <string>
#include <vector>
#include "Fs.h"
#include "IrSignal.h"

namespace ch {

class LogiDb {
public:
    struct Brand {
        std::string name;
        uint32_t count;
        uint32_t offset;  // where the brand's models start in models.txt
        uint32_t length;  // and how many bytes they take
    };
    struct Model {
        std::string name;
        int type;
        uint32_t codeset;
        std::string power;  // "d:PowerOn,PowerOff", "t:PowerToggle" or empty
    };
    struct Command {
        std::string name;
        uint32_t offset;  // position in codesets.bin
    };

    explicit LogiDb(const std::string& dir) : dir_(dir) {}
    bool available(Fs& fs) const;

    // Brands whose name contains `filter` (case-insensitive), at most `limit`.
    bool brands(Fs& fs, const std::string& filter, std::vector<Brand>& out, size_t limit = 400) const;
    bool models(Fs& fs, const Brand& brand, const std::string& filter, std::vector<Model>& out,
                size_t limit = 400) const;
    bool commands(Fs& fs, uint32_t codeset, std::vector<Command>& out) const;
    bool load(Fs& fs, const Command& cmd, IrSignal& out) const;

    static const char* typeName(int type);

private:
    std::string dir_;
};

}  // namespace ch
