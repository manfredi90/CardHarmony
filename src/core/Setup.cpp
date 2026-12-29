#include "Setup.h"
#include <ArduinoJson.h>
#include <algorithm>
#include "Text.h"

namespace ch {

namespace {

// Adapts our Reader to ArduinoJson's stream interface.
struct JsonReader {
    Reader& r;
    int read() {
        uint8_t c;
        return r.read(&c, 1) == 1 ? c : -1;
    }
    size_t readBytes(char* buf, size_t n) { return r.read((uint8_t*)buf, n); }
};

int posIndex(const char* p) {
    std::string s = p ? p : "";
    if (s == "UL") return 0;
    if (s == "UR") return 1;
    if (s == "LL") return 2;
    if (s == "LR") return 3;
    return -1;
}

}  // namespace

// Waits alone do nothing: a sequence without commands counts as empty, so whoever has a
// sequence can rely on a command being in it.
static void dropIdle(std::vector<Step>& seq) {
    for (auto& st : seq)
        if (!st.isWait()) return;
    seq.clear();
}

int Setup::findDevice(const std::string& name) const {
    for (size_t i = 0; i < devices.size(); i++)
        if (devices[i].name == name) return (int)i;
    for (size_t i = 0; i < devices.size(); i++)
        if (equalsIgnoreCase(devices[i].name, name)) return (int)i;
    return -1;
}

bool Setup::parseStep(const std::string& ref, int defaultDevice, Step& out, const std::string& where) {
    size_t slash = ref.find('/');
    int dev = defaultDevice;
    std::string cmd = ref;
    if (slash != std::string::npos) {
        int d = findDevice(ref.substr(0, slash));
        if (d >= 0) {
            dev = d;
            cmd = ref.substr(slash + 1);
        }
    }
    if (dev < 0) {
        warnings.push_back(where + ": device not found in '" + ref + "'");
        return false;
    }
    out.device = dev;
    out.command = cmd;
    return true;
}

// A step is "Device/Command", or {"wait_ms": 3000}.
template <typename Json>
void Setup::addStep(const Json& v, int defaultDevice, std::vector<Step>& seq, const std::string& where) {
    Step st;
    if (v.template is<JsonObject>()) {
        uint32_t ms = v["wait_ms"] | 0u;
        if (ms == 0) {
            warnings.push_back(where + ": unknown step in a sequence");
            return;
        }
        st.waitMs = std::min<uint32_t>(ms, 600000);
        seq.push_back(st);
        return;
    }
    if (parseStep(v.template as<std::string>(), defaultDevice, st, where)) seq.push_back(st);
}

bool Setup::load(Fs& fs, const std::string& root) {
    devices.clear();
    activities.clear();
    warnings.clear();
    persistentCount_ = 0;

    JsonDocument doc;
    bool haveSetup = false;
    if (auto r = fs.open(root + "/setup.json")) {
        JsonReader jr{*r};
        DeserializationError err = deserializeJson(doc, jr);
        if (err) warnings.push_back(std::string("setup.json: ") + err.c_str());
        else haveSetup = true;
    }

    if (haveSetup) {
        // Devices first, so that activities can refer to them by name.
        for (JsonObject jd : doc["devices"].as<JsonArray>()) {
            Device d;
            d.name = jd["name"] | "";
            if (d.name.empty()) continue;
            d.irPath = root + "/" + std::string(jd["ir"] | "");
            d.fromSetup = true;
            d.keyDelayMs = jd["key_delay_ms"] | 300;
            d.powerOnDelayMs = jd["power_on_delay_ms"] | 1000;
            JsonObject p = jd["power"];
            std::string type = p["type"] | "none";
            if (type == "toggle") {
                d.power = PowerType::Toggle;
                d.powerToggle = p["toggle"] | "PowerToggle";
            } else if (type == "discrete") {
                d.power = PowerType::Discrete;
                d.powerOn = p["on"] | "PowerOn";
                d.powerOff = p["off"] | "PowerOff";
            }
            for (JsonPair kv : jd["keys"].as<JsonObject>())
                d.keys.push_back({kv.key().c_str(), kv.value().as<const char*>() ? kv.value().as<const char*>() : ""});
            devices.push_back(std::move(d));
        }
    }

    // Every .ir file in /ir that the setup does not use becomes a simple device.
    std::vector<DirEntry> files;
    if (fs.list(root + "/ir", files)) {
        std::sort(files.begin(), files.end(), [](const DirEntry& a, const DirEntry& b) { return a.name < b.name; });
        for (auto& f : files) {
            if (f.isDir || f.name.size() < 4) continue;
            std::string ext = f.name.substr(f.name.size() - 3);
            if (!equalsIgnoreCase(ext, ".ir")) continue;
            std::string path = root + "/ir/" + f.name;
            bool used = false;
            for (auto& d : devices)
                if (d.irPath == path) used = true;
            if (used) continue;
            Device d;
            d.name = f.name.substr(0, f.name.size() - 3);
            d.irPath = path;
            devices.push_back(std::move(d));
        }
    }

    for (auto& d : devices) {
        d.irOk = d.ir.open(fs, d.irPath);
        if (!d.irOk) warnings.push_back(d.name + ": file " + d.irPath + " not found");
    }

    if (haveSetup) {
        // Device pages need every device known, since a button can drive another device.
        size_t di = 0;
        for (JsonObject jd : doc["devices"].as<JsonArray>()) {
            std::string name = jd["name"] | "";
            if (name.empty()) continue;
            int self = findDevice(name);
            for (JsonArray jp : jd["pages"].as<JsonArray>()) {
                Page page;
                for (JsonObject jb : jp) {
                    int pos = posIndex(jb["pos"]);
                    if (pos < 0) continue;
                    page.slot[pos].label = jb["label"] | "";
                    for (JsonVariant s : jb["seq"].as<JsonArray>()) addStep(s, self, page.slot[pos].seq, name);
                    dropIdle(page.slot[pos].seq);
                }
                devices[self].pages.push_back(page);
            }
            di++;
        }
        for (JsonObject ja : doc["activities"].as<JsonArray>()) {
            Activity a;
            a.name = ja["name"] | "";
            if (a.name.empty()) continue;
            for (JsonVariant v : ja["on"].as<JsonArray>()) {
                int d = findDevice(v.as<std::string>());
                if (d >= 0) a.on.push_back(d);
                else warnings.push_back(a.name + ": device " + v.as<std::string>() + " not found");
            }
            for (JsonVariant v : ja["off"].as<JsonArray>()) {
                int d = findDevice(v.as<std::string>());
                if (d >= 0) a.off.push_back(d);
            }
            for (JsonVariant v : ja["inputs"].as<JsonArray>()) addStep(v, -1, a.inputs, a.name);
            dropIdle(a.inputs);
            for (JsonPair kv : ja["keys"].as<JsonObject>()) {
                std::vector<Step> seq;
                if (kv.value().is<JsonArray>())
                    for (JsonVariant s : kv.value().as<JsonArray>()) addStep(s, -1, seq, a.name);
                else
                    addStep(kv.value(), -1, seq, a.name);
                dropIdle(seq);
                if (!seq.empty()) a.keys.push_back({kv.key().c_str(), seq});
            }
            for (JsonArray jp : ja["pages"].as<JsonArray>()) {
                Page page;
                for (JsonObject jb : jp) {
                    int pos = posIndex(jb["pos"]);
                    if (pos < 0) continue;
                    page.slot[pos].label = jb["label"] | "";
                    for (JsonVariant s : jb["seq"].as<JsonArray>()) addStep(s, -1, page.slot[pos].seq, a.name);
                    dropIdle(page.slot[pos].seq);
                }
                a.pages.push_back(page);
            }
            activities.push_back(std::move(a));
        }
    }
    persistentCount_ = devices.size();
    return haveSetup || !devices.empty();
}

int Setup::addTransientDevice(Fs& fs, const std::string& name, const std::string& irPath) {
    Device d;
    d.name = name;
    d.irPath = irPath;
    d.irOk = d.ir.open(fs, irPath);
    devices.push_back(std::move(d));
    return (int)devices.size() - 1;
}

void Setup::removeTransientDevices() {
    if (devices.size() > persistentCount_) devices.resize(persistentCount_);
}

std::vector<std::string> commandCandidatesForKey(const std::string& key) {
    static const struct {
        const char* key;
        const char* names;
    } table[] = {
        {"Number0", "0"}, {"Number1", "1"}, {"Number2", "2"}, {"Number3", "3"}, {"Number4", "4"},
        {"Number5", "5"}, {"Number6", "6"}, {"Number7", "7"}, {"Number8", "8"}, {"Number9", "9"},
        {"VolumeUp", "VolumeUp,Vol+,Vol_up,VOL+"}, {"VolumeDown", "VolumeDown,Vol-,Vol_dn,VOL-"},
        {"VolumeMute", "Mute,MuteToggle"}, {"ChannelUp", "ChannelUp,Ch+,Ch_next,CH+"},
        {"ChannelDown", "ChannelDown,Ch-,Ch_prev,CH-"}, {"PrevChannel", "ChannelPrev,PrevChannel,Last"},
        {"DirectionUp", "DirectionUp,Up,CursorUp"}, {"DirectionDown", "DirectionDown,Down,CursorDown"},
        {"DirectionLeft", "DirectionLeft,Left,CursorLeft"}, {"DirectionRight", "DirectionRight,Right,CursorRight"},
        {"Select", "Select,OK,Ok,Enter"}, {"Menu", "Menu,Setup"}, {"Exit", "Exit,Back,Return"},
        {"Info", "Info,Display"}, {"Guide", "Guide,EPG"}, {"Play", "Play"}, {"Pause", "Pause"},
        {"Stop", "Stop"}, {"Rewind", "Rewind,Rew"}, {"FastForward", "FastForward,FF,Ffwd"},
        {"SkipBack", "SkipBack,PreviousTrack,Prev"}, {"SkipForward", "SkipForward,NextTrack,Next"},
        {"Record", "Record,Rec"}, {"Red", "Red"}, {"Green", "Green"}, {"Yellow", "Yellow"}, {"Blue", "Blue"},
        {"Enter", "Enter,NumberEnter"}, {"Power", "PowerToggle,Power,PowerOn"},
    };
    for (auto& t : table)
        if (key == t.key) return split(t.names, ',');
    return {key};
}

}  // namespace ch
