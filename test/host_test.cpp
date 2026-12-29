// Runs the portable core on a PC against an SD card image.
//   host_test <sd_root> setup            -> JSON of every device command's signal
//   host_test <sd_root> db <brand> <model> -> JSON of that model's commands
//   host_test <sd_root> codeset <id>     -> JSON of a codeset's commands
#include <cstdio>
#include <cstring>
#include "../src/core/Text.h"
#include "host_fs.h"
#include "../src/core/LogiDb.h"
#include "../src/core/Setup.h"

using namespace ch;

static void dumpSignal(const std::string& name, const IrSignal& s, bool& first) {
    printf("%s{\"name\":\"%s\",\"freq\":%u,\"once\":[", first ? "" : ",\n", name.c_str(), (unsigned)s.freqHz);
    for (size_t i = 0; i < s.once.size(); i++) printf("%s%u", i ? "," : "", (unsigned)s.once[i]);
    printf("],\"repeat\":[");
    for (size_t i = 0; i < s.repeat.size(); i++) printf("%s%u", i ? "," : "", (unsigned)s.repeat[i]);
    printf("],\"tail\":[");
    for (size_t i = 0; i < s.tail.size(); i++) printf("%s%u", i ? "," : "", (unsigned)s.tail[i]);
    printf("],\"holds\":%s}", s.holds ? "true" : "false");
    first = false;
}

static void dumpCodeset(Fs& fs, LogiDb& db, uint32_t cs) {
    std::vector<LogiDb::Command> cmds;
    if (!db.commands(fs, cs, cmds)) { fprintf(stderr, "codeset %u unreadable\n", cs); return; }
    printf("[");
    bool first = true;
    for (auto& c : cmds) {
        IrSignal s;
        if (!db.load(fs, c, s)) { fprintf(stderr, "load failed %s\n", c.name.c_str()); continue; }
        dumpSignal(c.name, s, first);
    }
    printf("]\n");
}

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    HostFs fs(argv[1]);
    std::string mode = argv[2];
    if (mode == "setup" || mode == "setup-alt") {
        const bool alternate = mode == "setup-alt";  // the version every second press sends
        Setup st;
        st.load(fs, "/CardHarmony");
        for (auto& w : st.warnings) fprintf(stderr, "WARN %s\n", w.c_str());
        fprintf(stderr, "devices %zu activities %zu\n", st.devices.size(), st.activities.size());
        for (auto& a : st.activities) {
            fprintf(stderr, "activity %s: on %zu off %zu keys %zu pages %zu\n", a.name.c_str(), a.on.size(),
                    a.off.size(), a.keys.size(), a.pages.size());
            for (auto& p : a.pages)
                for (auto& b : p.slot)
                    if (b.used()) {
                        fprintf(stderr, "   [%s]", b.label.c_str());
                        for (auto& s : b.seq)
                            if (s.isWait()) fprintf(stderr, " wait%u", (unsigned)s.waitMs);
                            else fprintf(stderr, " %s/%s", st.devices[s.device].name.c_str(), s.command.c_str());
                        fprintf(stderr, "\n");
                    }
        }
        printf("{");
        bool firstDev = true;
        int missing = 0;
        for (auto& d : st.devices) {
            printf("%s\"%s\":[", firstDev ? "" : ",\n", d.name.c_str());
            firstDev = false;
            bool first = true;
            for (size_t i = 0; i < d.ir.entries().size(); i++) {
                IrSignal s;
                std::string err;
                if (!d.ir.load(fs, (int)i, s, &err, alternate)) {
                    fprintf(stderr, "FAIL %s/%s: %s\n", d.name.c_str(), d.ir.entries()[i].name.c_str(), err.c_str());
                    continue;
                }
                dumpSignal(d.ir.entries()[i].name, s, first);
            }
            printf("]");
            // every command referenced by keys, pages and activities must exist
            for (auto& k : d.keys)
                if (d.ir.find(k.second) < 0) { fprintf(stderr, "MISSING key %s -> %s/%s\n", k.first.c_str(), d.name.c_str(), k.second.c_str()); missing++; }
            for (auto& p : d.pages)
                for (auto& b : p.slot)
                    for (auto& s : b.seq)
                        if (!s.isWait() && st.devices[s.device].ir.find(s.command) < 0) { fprintf(stderr, "MISSING page %s/%s\n", st.devices[s.device].name.c_str(), s.command.c_str()); missing++; }
        }
        for (auto& a : st.activities) {
            for (auto& s : a.inputs)
                if (!s.isWait() && st.devices[s.device].ir.find(s.command) < 0) { fprintf(stderr, "MISSING start %s\n", s.command.c_str()); missing++; }
            for (auto& k : a.keys)
                for (auto& s : k.second)
                    if (!s.isWait() && st.devices[s.device].ir.find(s.command) < 0) { fprintf(stderr, "MISSING act key %s\n", s.command.c_str()); missing++; }
            for (auto& p : a.pages)
                for (auto& b : p.slot)
                    for (auto& s : b.seq)
                        if (!s.isWait() && st.devices[s.device].ir.find(s.command) < 0) { fprintf(stderr, "MISSING act page %s\n", s.command.c_str()); missing++; }
        }
        printf("}\n");
        fprintf(stderr, "missing references: %d\n", missing);
        return 0;
    }
    LogiDb db("/CardHarmony/db");
    if (mode == "codeset" && argc > 3) {
        dumpCodeset(fs, db, (uint32_t)atoi(argv[3]));
        return 0;
    }
    if (mode == "db" && argc > 4) {
        std::vector<LogiDb::Brand> brands;
        db.brands(fs, argv[3], brands);
        for (auto& b : brands) {
            if (!equalsIgnoreCase(b.name, argv[3])) continue;
            std::vector<LogiDb::Model> models;
            db.models(fs, b, argv[4], models);
            for (auto& m : models) {
                fprintf(stderr, "%s %s type %d codeset %u power %s\n", b.name.c_str(), m.name.c_str(), m.type,
                        m.codeset, m.power.c_str());
                dumpCodeset(fs, db, m.codeset);
                return 0;
            }
        }
        fprintf(stderr, "not found\n");
        return 1;
    }
    return 2;
}
