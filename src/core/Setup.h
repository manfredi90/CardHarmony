// The user's setup: devices and activities, read from /CardHarmony/setup.json
// plus every .ir file in /CardHarmony/ir that the setup does not mention.
#pragma once
#include <string>
#include <utility>
#include <vector>
#include "Fs.h"
#include "IrFile.h"

namespace ch {

enum class Pos { UL = 0, UR = 1, LL = 2, LR = 3 };

struct Step {
    int device = -1;      // index into Setup::devices, -1 for a wait
    std::string command;  // command name in that device's .ir file
    uint32_t waitMs = 0;  // a wait instead of a command
    bool isWait() const { return device < 0; }
};

struct Button {
    std::string label;
    std::vector<Step> seq;
    bool used() const { return !seq.empty(); }
    // what the button shows: its label, or the first command it sends
    std::string title() const {
        if (!label.empty()) return label;
        for (auto& st : seq)
            if (!st.isWait()) return st.command;
        return "";
    }
};

struct Page {
    Button slot[4];
};

enum class PowerType { None, Toggle, Discrete };

struct Device {
    std::string name;
    std::string irPath;
    IrFile ir;
    bool alternate = false;  // flips at every send, as a remote's toggle bit does
    bool irOk = false;
    bool fromSetup = false;
    uint32_t keyDelayMs = 300;
    uint32_t powerOnDelayMs = 1000;
    PowerType power = PowerType::None;
    std::string powerOn, powerOff, powerToggle;
    std::vector<std::pair<std::string, std::string>> keys;  // key name -> command
    std::vector<Page> pages;
};

struct Activity {
    std::string name;
    std::vector<int> on, off;
    std::vector<Step> inputs;  // sent after the devices are on
    std::vector<std::pair<std::string, std::vector<Step>>> keys;
    std::vector<Page> pages;
};

class Setup {
public:
    std::vector<Device> devices;
    std::vector<Activity> activities;
    std::vector<std::string> warnings;

    // root is "/CardHarmony" on the SD card
    bool load(Fs& fs, const std::string& root);
    int findDevice(const std::string& name) const;

    // Adds an extra device for an .ir file outside the setup (file browser, database).
    int addTransientDevice(Fs& fs, const std::string& name, const std::string& irPath);
    void removeTransientDevices();

private:
    size_t persistentCount_ = 0;
    bool parseStep(const std::string& ref, int defaultDevice, Step& out, const std::string& where);
    template <typename Json>  // ArduinoJson stays out of this header
    void addStep(const Json& v, int defaultDevice, std::vector<Step>& seq, const std::string& where);
};

// Key names follow Logitech's button names (VolumeUp, Number1, DirectionUp...).
// For a device without its own key map, the command for a key is found by name.
std::vector<std::string> commandCandidatesForKey(const std::string& key);

}  // namespace ch
