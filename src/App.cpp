#include "App.h"
#include "hw/Nap.h"
#include <SD.h>
#include <algorithm>
#include <SPI.h>
#include "core/Text.h"
#include "version.h"

namespace ch {

namespace {

// Cardputer ADV / Cardputer pins
const int PIN_IR = 44;
const int PIN_LED = 21;  // the StampS3's RGB LED
// On the StampS3A the LED is powered by the backlight line (G38). Below full brightness that
// line is a PWM signal and the LED keeps losing its supply, so the awake screen is always at 100%.
const uint8_t BRIGHT_ON = 255, BRIGHT_DIM = 30;
const uint32_t LED_MIN_MS = 100;  // long enough to be seen after a short code
const int PIN_SD_SCK = 40, PIN_SD_MISO = 39, PIN_SD_MOSI = 14, PIN_SD_CS = 12;
const char* ROOT = "/CardHarmony";

const int W = 240, H = 135;
const int HEADER_H = 18;

uint16_t C_BG, C_PANEL, C_ACCENT, C_TEXT, C_DIM, C_WARN, C_OFF;

// Arrow marks inside texts, drawn as small triangles (the fonts have no arrows).
const char A_UP = '\x01', A_DOWN = '\x02', A_LEFT = '\x03', A_RIGHT = '\x04';

// Default keymap: Cardputer key -> Logitech key name. Overridable in /CardHarmony/keymap.txt.
// Its order is also the order of the main commands in the command list.
const struct {
    const char* key;
    const char* name;
} kDefaultKeymap[] = {
    {"1", "Number1"}, {"2", "Number2"}, {"3", "Number3"}, {"4", "Number4"}, {"5", "Number5"},
    {"6", "Number6"}, {"7", "Number7"}, {"8", "Number8"}, {"9", "Number9"}, {"0", "Number0"},
    {"'", "Enter"},
    {";", "DirectionUp"}, {".", "DirectionDown"}, {",", "DirectionLeft"}, {"/", "DirectionRight"},
    {"enter", "Select"}, {"del", "Exit"}, {"o", "Menu"}, {"u", "Guide"}, {"i", "Info"},
    {"=", "VolumeUp"}, {"-", "VolumeDown"}, {"m", "VolumeMute"},
    {"]", "ChannelUp"}, {"[", "ChannelDown"}, {"l", "PrevChannel"},
    {"r", "Red"}, {"g", "Green"}, {"y", "Yellow"}, {"b", "Blue"},
    {"space", "Play"}, {"p", "Pause"}, {"c", "Stop"}, {"x", "Rewind"}, {"v", "FastForward"},
    {"z", "SkipBack"}, {"n", "SkipForward"}, {"k", "Record"},
};

// The four keys around the screen buttons: W E over A S, as they sit on the keyboard.
const uint8_t kSoftKeys[4] = {K_W, K_E, K_A, K_S};

const int ROW_POWER = -10;  // the "Device states" row of an activity's list

const int kDimChoices[] = {10, 20, 30, 60, 0};
const int kOffChoices[] = {30, 60, 120, 300, 0};

// "PowerToggle" -> "Power Toggle", "Av1Rgbs" -> "Av1 Rgbs"
std::string humanize(const std::string& in) {
    std::string s = toAscii(in), out;
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        if (i > 0 && c >= 'A' && c <= 'Z') {
            // split "PowerToggle" and "Av1Rgbs", but keep "YPbPr" whole
            char p = s[i - 1];
            bool lowerRun = i > 1 && p >= 'a' && p <= 'z' && s[i - 2] >= 'a' && s[i - 2] <= 'z';
            bool digit = p >= '0' && p <= '9';
            if (lowerRun || digit) out.push_back(' ');
        }
        out.push_back(c);
    }
    return out;
}

// A remote key's name as people say it.
std::string keyTitle(const std::string& k) {
    static const struct {
        const char* key;
        const char* title;
    } t[] = {
        {"DirectionUp", "Up"}, {"DirectionDown", "Down"}, {"DirectionLeft", "Left"},
        {"DirectionRight", "Right"}, {"UpArrow", "Arrow up"}, {"DownArrow", "Arrow down"},
        {"Select", "OK"}, {"VolumeUp", "Volume +"}, {"VolumeDown", "Volume -"}, {"VolumeMute", "Mute"},
        {"ChannelUp", "Channel +"}, {"ChannelDown", "Channel -"}, {"PrevChannel", "Previous channel"},
        {"Red", "Red"}, {"Green", "Green"}, {"Yellow", "Yellow"}, {"Blue", "Blue"},
        {"Rewind", "Rewind"}, {"FastForward", "Fast forward"}, {"SkipBack", "Skip back"},
        {"SkipForward", "Skip forward"}, {"Record", "Record"}, {"Enter", "Enter"},
    };
    if (k.size() == 7 && k.compare(0, 6, "Number") == 0) return k.substr(6);
    for (auto& e : t)
        if (k == e.key) return e.title;
    return humanize(k);
}

// A Cardputer key as it is printed on the keyboard.
std::string keyLabel(uint8_t k) {
    switch (k) {
        case K_ESC: return "esc";
        case K_DEL: return "del";
        case K_TAB: return "tab";
        case K_ENTER: return "ok";
        case K_SPACE: return "space";
        case K_SEMICOLON: return std::string(1, A_UP);
        case K_DOT: return std::string(1, A_DOWN);
        case K_COMMA: return std::string(1, A_LEFT);
        case K_SLASH: return std::string(1, A_RIGHT);
        default: break;
    }
    std::string s = Keys::label(k);
    if (s.size() == 1 && s[0] >= 'a' && s[0] <= 'z') s[0] = (char)(s[0] - 'a' + 'A');
    return s;
}

template <size_t N>
int nextChoice(const int (&choices)[N], int value) {
    for (size_t i = 0; i < N; i++)
        if (choices[i] == value) return choices[(i + 1) % N];
    return choices[0];
}

std::string seconds(int s) {
    if (s == 0) return "never";
    if (s < 60) return std::to_string(s) + " s";
    return std::to_string(s / 60) + " min";
}

}  // namespace

// ---------------------------------------------------------------- setup

void App::begin() {
    auto cfg = M5.config();
    cfg.internal_imu = false;  // never used: left off, it draws nothing
    M5Cardputer.begin(cfg, true);
    // Landscape with the keyboard below. Newer M5GFX releases build part of that turn into
    // the panel's own offset, so ask for whatever is left rather than a fixed rotation.
    {
        int offset = M5Cardputer.Display.getPanel()->config().offset_rotation & 3;
        M5Cardputer.Display.setRotation((1 - offset) & 3);
    }
    M5Cardputer.Display.setBrightness(BRIGHT_ON);
    canvas_.setColorDepth(16);
    canvas_.createSprite(W, H);
    C_BG = canvas_.color565(14, 17, 22);
    C_PANEL = canvas_.color565(34, 40, 49);
    C_ACCENT = canvas_.color565(0, 168, 158);
    C_TEXT = canvas_.color565(232, 234, 237);
    C_DIM = canvas_.color565(128, 136, 146);
    C_WARN = canvas_.color565(240, 162, 40);
    C_OFF = canvas_.color565(24, 28, 34);

    keys_.begin();
    ir_.begin(PIN_IR);
    rgbLedWrite(PIN_LED, 0, 0, 0);
    prefs_.begin("cardharmony", false);
    loadSettings();

    progress("CardHarmony", "Reading the SD card...");
    SPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
    sdOk_ = SD.begin(PIN_SD_CS, SPI, 20000000);
    if (!sdOk_) sdOk_ = SD.begin(PIN_SD_CS, SPI, 4000000);  // slower cards
    loadAll();
    if (set_.startInActivity && currentActivity_ >= 0)
        openRemote(true, currentActivity_, Screen::Activities, false);  // as the Harmony: back where you were
    else
        showHome();
}

void App::loadAll() {
    setup_ = Setup();
    dbDev_ = DbDevice();
    if (sdOk_) {
        progress("CardHarmony", "Reading the setup...");
        setup_.load(fs_, ROOT);
        dbOk_ = db_.available(fs_);
    }
    loadKeymap();
    currentActivity_ = prefs_.getInt("act", -1);
    if (currentActivity_ >= (int)setup_.activities.size()) currentActivity_ = -1;
}

void App::loadKeymap() {
    for (auto& k : keymap_) k.clear();
    for (auto& m : kDefaultKeymap) {
        uint8_t k = Keys::fromLabel(m.key);
        if (k < 56) keymap_[k] = m.name;
    }
    if (!sdOk_) return;
    auto r = fs_.open(std::string(ROOT) + "/keymap.txt");
    if (!r) return;
    std::string line;
    while (r->readLine(line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        size_t eq = line.rfind('=');
        if (eq == std::string::npos || eq == 0) continue;
        uint8_t k = Keys::fromLabel(trim(line.substr(0, eq)));
        if (k < 56) keymap_[k] = trim(line.substr(eq + 1));
    }
}

void App::loadSettings() {
    set_.dimSec = prefs_.getInt("dim", 20);
    set_.offSec = prefs_.getInt("off", 60);
    set_.bigText = prefs_.getBool("big", false);
    set_.led = prefs_.getBool("led", true);
    set_.startInActivity = prefs_.getBool("start", false);
}

void App::saveSettings() {
    prefs_.putInt("dim", set_.dimSec);
    prefs_.putInt("off", set_.offSec);
    prefs_.putBool("big", set_.bigText);
    prefs_.putBool("led", set_.led);
    prefs_.putBool("start", set_.startInActivity);
}

std::string App::stateKey(int dev) {
    // NVS keys are at most 15 characters: hash the device name
    uint32_t h = 2166136261u;
    for (char c : setup_.devices[dev].name) h = (h ^ (uint8_t)c) * 16777619u;
    char buf[12];
    snprintf(buf, sizeof(buf), "p%08x", (unsigned)h);
    return buf;
}

bool App::isOn(int dev) { return prefs_.getBool(stateKey(dev).c_str(), false); }
void App::setOn(int dev, bool on) { prefs_.putBool(stateKey(dev).c_str(), on); }

// ---------------------------------------------------------------- commands

int App::cmdCount(int dev) {
    if (dev < 0) return 0;
    if (dev == dbDev_.device) return (int)dbDev_.cmds.size();
    return (int)setup_.devices[dev].ir.entries().size();
}

std::string App::cmdName(int dev, int i) {
    if (dev == dbDev_.device) return dbDev_.cmds[i].name;
    return setup_.devices[dev].ir.entries()[i].name;
}

int App::findCmd(int dev, const std::string& name) {
    if (dev < 0) return -1;
    if (dev == dbDev_.device) {
        for (size_t i = 0; i < dbDev_.cmds.size(); i++)
            if (dbDev_.cmds[i].name == name) return (int)i;
        for (size_t i = 0; i < dbDev_.cmds.size(); i++)
            if (equalsIgnoreCase(dbDev_.cmds[i].name, name)) return (int)i;
        return -1;
    }
    return setup_.devices[dev].ir.find(name);
}

bool App::loadCmd(int dev, int i, IrSignal& s, std::string* err) {
    if (dev == dbDev_.device) {
        bool ok = db_.load(fs_, dbDev_.cmds[i], s);
        if (!ok && err) *err = "unreadable code";
        return ok;
    }
    // One bit per device, flipped at every send: a code with two versions alternates them,
    // so the device can tell a second press from a held key.
    Device& d = setup_.devices[dev];
    bool ok = d.ir.load(fs_, i, s, err, d.alternate);
    d.alternate = !d.alternate;
    return ok;
}

void App::ledOn() {
    if (!set_.led) return;
    rgbLedWrite(PIN_LED, 0, 90, 110);
    ledOffAt_ = 0;
}

void App::ledDone() {
    if (!set_.led) return;
    ledOffAt_ = millis() + LED_MIN_MS;
}

bool App::sendStep(const Step& st, bool showFeedback) {
    if (st.device < 0 || st.device >= (int)setup_.devices.size()) return false;
    const std::string& dname = setup_.devices[st.device].name;
    int i = findCmd(st.device, st.command);
    if (i < 0) {
        toast("Missing " + dname + "/" + st.command);
        return false;
    }
    IrSignal s;
    std::string err;
    if (!loadCmd(st.device, i, s, &err)) {
        toast(st.command + ": " + err);
        return false;
    }
    ledOn();
    bool ok = ir_.sendOnce(s);
    ledDone();
    if (showFeedback) toast("> " + dname + ": " + humanize(st.command), 1200);
    return ok;
}

void App::ledUpdate() {
    if (ledOffAt_ && millis() > ledOffAt_) {
        ledOffAt_ = 0;
        rgbLedWrite(PIN_LED, 0, 0, 0);
    }
}

// Waits without freezing: the LED goes off in time and, where allowed, esc cuts it short.
// Returns false when esc was pressed.
bool App::pause(uint32_t ms, bool escStops) {
    uint32_t t0 = millis();
    for (;;) {
        uint32_t gone = millis() - t0;
        if (gone >= ms) return true;
        ledUpdate();
        KeyEvent ev;
        if (escStops && keys_.poll(ev) && ev.key == K_ESC) return false;
        delay(std::min<uint32_t>(10, ms - gone));
    }
}

// Commands and waits in order. Between two commands goes the device's own delay; a wait
// takes its place. With a title it runs as part of an activity's start, on the progress
// screen. readyAt: per device, the time before which it takes no command (0: none), or
// empty. Returns false when esc stopped it.
bool App::runSteps(const std::vector<Step>& seq, const std::string& title, const std::vector<uint32_t>& readyAt) {
    uint32_t gap = 0;  // still to be waited after the last command and its closing silence
    auto say = [&](const std::string& text, uint32_t ms) {
        if (title.empty()) toast(text, ms);
        else progress(title, text);
    };
    for (auto& st : seq) {
        if (st.isWait()) {
            uint32_t ms = std::max(gap, st.waitMs);
            gap = 0;
            if (ms >= 1000) say("Waiting " + std::to_string((ms + 500) / 1000) + " s  (esc stops)", ms);
            if (!pause(ir_.busyMs() + ms, true)) return false;
            continue;
        }
        if (gap && !pause(ir_.busyMs() + gap, true)) return false;
        if (!readyAt.empty() && readyAt[st.device]) {
            int32_t left = (int32_t)(readyAt[st.device] - millis());
            if (left >= 1000) say("Waiting " + toAscii(setup_.devices[st.device].name) + "  (esc stops)", left);
            if (left > 0 && !pause(left, true)) return false;
        }
        const Device& dev = setup_.devices[st.device];
        if (title.empty()) {
            sendStep(st);
            draw();
        } else {
            progress(title, toAscii(dev.name) + ": " + humanize(st.command));
            sendStep(st, false);
        }
        gap = dev.keyDelayMs;
    }
    // the start of an activity ends with the last device ready for a key
    return title.empty() || pause(ir_.busyMs() + gap, true);
}

void App::sendSequence(const std::vector<Step>& seq) {
    if (!runSteps(seq, {})) toast("Sequence stopped");
}

void App::sendHeld(const std::vector<Step>& seq) {
    if (seq.size() != 1) {
        sendSequence(seq);
        return;
    }
    const Step& st = seq[0];
    int i = findCmd(st.device, st.command);
    if (i < 0) {
        toast("Missing " + setup_.devices[st.device].name + "/" + st.command);
        return;
    }
    IrSignal s;
    std::string err;
    if (!loadCmd(st.device, i, s, &err)) {
        toast(st.command + ": " + err);
        return;
    }
    ledOn();
    ir_.sendOnce(s);
    toast("> " + setup_.devices[st.device].name + ": " + humanize(st.command), 1200);
    draw();
    // As a Harmony does: when a block is over, its silence included, the held one follows at
    // once if the key is still down, again and again; then the tail.
    for (;;) {
        while (ir_.busyMs() > 2 && keys_.isHeld()) delay(2);
        if (!keys_.isHeld() || !ir_.sendRepeat(s)) break;
    }
    ir_.sendTail(s);
    ledDone();
}

bool App::sendPower(int dev, bool on) {
    Device& d = setup_.devices[dev];
    Step st;
    st.device = dev;
    if (d.power == PowerType::Toggle) st.command = d.powerToggle;
    else if (d.power == PowerType::Discrete) st.command = on ? d.powerOn : d.powerOff;
    else return false;
    return sendStep(st, false);
}

// ---------------------------------------------------------------- activities

void App::startActivity(int a) {
    if (a == currentActivity_) {
        openRemote(true, a, Screen::Activities, false);
        return;
    }
    Activity& act = setup_.activities[a];
    const std::string title = "Starting " + toAscii(act.name);
    std::vector<uint32_t> readyAt(setup_.devices.size(), 0);
    for (int d : act.on) {
        Device& dev = setup_.devices[d];
        if (dev.power == PowerType::None || isOn(d)) continue;
        progress(title, "Turning on " + toAscii(dev.name));
        sendPower(d, true);
        setOn(d, true);
        readyAt[d] = millis() + ir_.busyMs() + dev.powerOnDelayMs;
        pause(ir_.busyMs() + 300, false);
    }
    for (int d : act.off) {
        Device& dev = setup_.devices[d];
        if (dev.power == PowerType::None || !isOn(d)) continue;
        progress(title, "Turning off " + toAscii(dev.name));
        sendPower(d, false);
        setOn(d, false);
        pause(ir_.busyMs() + 300, false);
    }
    bool whole = runSteps(act.inputs, title, readyAt);
    currentActivity_ = a;
    prefs_.putInt("act", a);
    openRemote(true, a, Screen::Activities, false);
    if (!whole) toast("Start stopped");
}

void App::allOff() {
    for (size_t d = 0; d < setup_.devices.size(); d++) {
        if (setup_.devices[d].power == PowerType::None || !isOn((int)d)) continue;
        progress("All off", "Turning off " + toAscii(setup_.devices[d].name));
        sendPower((int)d, false);
        setOn((int)d, false);
        pause(ir_.busyMs() + 300, false);
    }
    currentActivity_ = -1;
    prefs_.putInt("act", -1);
    showHome();
    toast("Everything is off");
}

// ---------------------------------------------------------------- screens

void App::showHome() {
    screen_ = Screen::Home;
    setup_.removeTransientDevices();
    dbDev_ = DbDevice();
    items_.clear();
    std::string running = currentActivity_ >= 0 ? toAscii(setup_.activities[currentActivity_].name) : "";
    if (running.size() > 14) running = running.substr(0, 13) + ".";
    items_.push_back({"Activities", running.empty() ? std::to_string(setup_.activities.size()) : running, -6});
    items_.push_back({"Devices", std::to_string(setup_.devices.size()), -1});
    items_.push_back({"Logitech database", dbOk_ ? "" : "missing", -2});
    items_.push_back({"IR files on the SD", "", -3});
    items_.push_back({"All off", "", -4});
    items_.push_back({"Settings", setup_.warnings.empty() ? "" : "!", -5});
    if (sel_ >= (int)items_.size()) sel_ = 0;
    filter_.clear();
    draw();
}

void App::showActivities() {
    screen_ = Screen::Activities;
    filter_.clear();
    setup_.removeTransientDevices();
    dbDev_ = DbDevice();
    items_.clear();
    for (size_t a = 0; a < setup_.activities.size(); a++) {
        std::string num = a < 9 ? std::to_string(a + 1) + "  " : "   ";
        items_.push_back({num + toAscii(setup_.activities[a].name), (int)a == currentActivity_ ? "running" : "", (int)a});
    }
    sel_ = std::max(0, std::min(currentActivity_, (int)items_.size() - 1));
    draw();
}

void App::showDevices() {
    screen_ = Screen::Devices;
    filter_.clear();
    setup_.removeTransientDevices();
    dbDev_ = DbDevice();
    items_.clear();
    for (size_t d = 0; d < setup_.devices.size(); d++) {
        const Device& dev = setup_.devices[d];
        items_.push_back({toAscii(dev.name), dev.irOk ? "" : "file?", (int)d});
    }
    sel_ = 0;
    draw();
}

void App::showBrands() {
    screen_ = Screen::Brands;
    if (!dbOk_) {
        toast("No database: see the README");
        showHome();
        return;
    }
    db_.brands(fs_, filter_, brands_, 300);
    items_.clear();
    for (size_t i = 0; i < brands_.size(); i++)
        items_.push_back({toAscii(brands_[i].name), std::to_string(brands_[i].count), (int)i});
    if (sel_ >= (int)items_.size()) sel_ = 0;
    draw();
}

void App::showModels() {
    screen_ = Screen::Models;
    progress("Database", "Reading models...");
    db_.models(fs_, brands_[brandSel_], filter_, models_, 300);
    items_.clear();
    for (size_t i = 0; i < models_.size(); i++)
        items_.push_back({toAscii(models_[i].name), LogiDb::typeName(models_[i].type), (int)i});
    if (sel_ >= (int)items_.size()) sel_ = 0;
    draw();
}

void App::showFiles() {
    screen_ = Screen::Files;
    std::vector<DirEntry> entries;
    fs_.list(filesDir_, entries);
    std::sort(entries.begin(), entries.end(), [](const DirEntry& a, const DirEntry& b) {
        if (a.isDir != b.isDir) return a.isDir;
        std::string x = a.name, y = b.name;
        for (auto& c : x) c = lower(c);
        for (auto& c : y) c = lower(c);
        return x < y;
    });
    items_.clear();
    if (filesDir_ != "/") items_.push_back({"..", "", -1});
    for (auto& e : entries) {
        bool ir = e.name.size() > 3 && equalsIgnoreCase(e.name.substr(e.name.size() - 3), ".ir");
        if (!e.isDir && !ir) continue;
        if (!containsIgnoreCase(e.name, filter_)) continue;
        items_.push_back({e.isDir ? "[" + e.name + "]" : e.name, "", e.isDir ? 1 : 2, e.name});
    }
    if (sel_ >= (int)items_.size()) sel_ = 0;
    draw();
}

void App::showSettings() {
    screen_ = Screen::Settings;
    filter_.clear();
    items_.clear();
    items_.push_back({"Text", set_.bigText ? "large" : "normal", 1});
    items_.push_back({"Screen dims", seconds(set_.dimSec), 2});
    items_.push_back({"Screen off", seconds(set_.offSec), 3});
    items_.push_back({"LED when sending", set_.led ? "yes" : "no", 4});
    items_.push_back({"Start in", set_.startInActivity ? "last activity" : "home", 5});
    items_.push_back({"Version", CH_VERSION, 0});
    items_.push_back({"SD card", sdOk_ ? "ok" : "missing", 0});
    items_.push_back({"Database", dbOk_ ? "ok" : "missing", 0});
    items_.push_back({"Devices", std::to_string(setup_.devices.size()), 0});
    items_.push_back({"Activities", std::to_string(setup_.activities.size()), 0});
    for (auto& w : setup_.warnings) items_.push_back({"! " + toAscii(w), "", 0});
    if (sel_ >= (int)items_.size()) sel_ = 0;
    draw();
}

void App::showPower() {
    screen_ = Screen::Power;
    Activity& a = setup_.activities[remote_.index];
    items_.clear();
    for (int d : a.on)
        if (setup_.devices[d].power != PowerType::None)
            items_.push_back({toAscii(setup_.devices[d].name), isOn(d) ? "on" : "off", d * 2 + 1});
    for (int d : a.off)
        if (setup_.devices[d].power != PowerType::None)
            items_.push_back({toAscii(setup_.devices[d].name), isOn(d) ? "on" : "off", d * 2});
    sel_ = 0;
    draw();
}

void App::openRemote(bool activity, int index, Screen back, bool transient) {
    screen_ = Screen::Remote;
    remote_ = RemoteCtx();
    remote_.activity = activity;
    remote_.index = index;
    remote_.back = back;
    remote_.transient = transient;
    if (!activity && setup_.devices[index].pages.empty()) {
        // A device without pages of its own (a .ir file, a database model): as MyHarmony did,
        // the screen buttons get the commands no key sends; the keys keep the rest.
        std::vector<std::string> onKeys;
        for (auto& k : keymap_) {
            if (k.empty()) continue;
            auto seq = resolveKey(k);
            if (seq.size() == 1) onKeys.push_back(seq[0].command);
        }
        // power commands first, as in the list, then the others in the file's order
        const Device& d = setup_.devices[index];
        std::vector<std::string> order;
        for (const std::string& pw : {d.powerToggle, d.powerOn, d.powerOff, std::string("Power"), std::string("PowerToggle"),
                                      std::string("PowerOn"), std::string("PowerOff")}) {
            int i = pw.empty() ? -1 : findCmd(index, pw);
            if (i >= 0 && std::find(order.begin(), order.end(), cmdName(index, i)) == order.end())
                order.push_back(cmdName(index, i));
        }
        for (int i = 0, n = cmdCount(index); i < n; i++)
            if (std::find(order.begin(), order.end(), cmdName(index, i)) == order.end()) order.push_back(cmdName(index, i));
        Page p;
        int used = 0;
        for (const std::string& name : order) {
            if (std::find(onKeys.begin(), onKeys.end(), name) != onKeys.end()) continue;
            p.slot[used].label = name;
            p.slot[used].seq.push_back({index, name});
            if (++used == 4) {
                remote_.autoPages.push_back(p);
                p = Page();
                used = 0;
            }
        }
        if (used) remote_.autoPages.push_back(p);
    }
    // the screen buttons first, the list when there are none
    remote_.listMode = remotePages().empty();
    backToRemote();
}

void App::backToRemote() {
    screen_ = Screen::Remote;
    if (remote_.listMode) buildRemoteList();
    draw();
}

// Every command of the device (or everything the activity does): what the keys send
// first, in the keymap's order, then the rest.
void App::buildRemoteList() {
    items_.clear();
    listSeqs_.clear();
    auto add = [&](const std::string& text, const std::string& right, const std::vector<Step>& seq) {
        items_.push_back({text, right, (int)listSeqs_.size()});
        listSeqs_.push_back(seq);
    };
    std::vector<std::string> keyNames;
    for (auto& m : kDefaultKeymap) keyNames.push_back(m.name);
    for (auto& k : keymap_)
        if (!k.empty() && std::find(keyNames.begin(), keyNames.end(), k) == keyNames.end()) keyNames.push_back(k);

    if (remote_.activity) {
        // only for activities that switch devices on or off
        const Activity& a = setup_.activities[remote_.index];
        bool power = false;
        for (int d : a.on) power |= setup_.devices[d].power != PowerType::None;
        for (int d : a.off) power |= setup_.devices[d].power != PowerType::None;
        if (power) items_.push_back({"Device states...", "", ROW_POWER});
        const auto& pages = remotePages();
        for (size_t p = 0; p < pages.size(); p++)
            for (int k = 0; k < 4; k++) {
                const Button& b = pages[p].slot[k];
                if (!b.used()) continue;
                std::string right = keyLabel(kSoftKeys[k]);
                if (pages.size() > 1) right = "p" + std::to_string(p + 1) + " " + right;
                add(humanize(b.title()), right, b.seq);
            }
        for (auto& name : keyNames) {
            auto seq = resolveKey(name);
            if (seq.empty()) continue;
            std::string text = keyTitle(name);
            if (seq.size() > 1) text += ": sequence";
            else text += " > " + toAscii(setup_.devices[seq[0].device].name);
            add(text, keyFor(name), seq);
        }
    } else {
        int dev = remote_.index;
        const Device& d = setup_.devices[dev];
        int n = cmdCount(dev);
        std::vector<bool> listed(n, false);
        auto addCmd = [&](const std::string& name, const std::string& right) {
            int i = findCmd(dev, name);
            if (i < 0 || listed[i]) return;
            listed[i] = true;
            add(humanize(cmdName(dev, i)), right, {Step{dev, cmdName(dev, i)}});
        };
        if (d.power == PowerType::Toggle) addCmd(d.powerToggle, "");
        if (d.power == PowerType::Discrete) {
            addCmd(d.powerOn, "");
            addCmd(d.powerOff, "");
        }
        if (d.power == PowerType::None)  // a plain .ir file: its power commands by name
            for (const char* p : {"Power", "PowerToggle", "PowerOn", "PowerOff", "Power_on", "Power_off"}) addCmd(p, "");
        for (auto& name : keyNames) {
            auto seq = resolveKey(name);
            if (seq.size() == 1) addCmd(seq[0].command, keyFor(name));
        }
        for (int i = 0; i < n; i++)
            if (!listed[i]) addCmd(cmdName(dev, i), "");
    }
    sel_ = std::max(0, std::min(remote_.listSel, (int)items_.size() - 1));
}

void App::openDbModel(const LogiDb::Model& m) {
    progress("Database", "Reading codes...");
    setup_.removeTransientDevices();
    dbDev_ = DbDevice();
    dbDev_.brand = brands_[brandSel_].name;
    dbDev_.model = m.name;
    if (!db_.commands(fs_, m.codeset, dbDev_.cmds) || dbDev_.cmds.empty()) {
        toast("Unreadable codes");
        draw();
        return;
    }
    int dev = setup_.addTransientDevice(fs_, dbDev_.brand + " " + dbDev_.model, "");
    dbDev_.device = dev;
    Device& d = setup_.devices[dev];
    if (m.power.size() > 2 && m.power[0] == 't') {
        d.power = PowerType::Toggle;
        d.powerToggle = m.power.substr(2);
    } else if (m.power.size() > 2 && m.power[0] == 'd') {
        auto parts = split(m.power.substr(2), ',');
        if (parts.size() == 2) {
            d.power = PowerType::Discrete;
            d.powerOn = parts[0];
            d.powerOff = parts[1];
        }
    }
    openRemote(false, dev, Screen::Models, true);
}

void App::saveTransient() {
    int dev = remote_.index;
    std::string dir = std::string(ROOT) + "/ir";
    fs_.mkdirs(dir);
    std::string name = safeFileName(setup_.devices[dev].name);
    if (name.empty()) name = "device";
    std::string path = dir + "/" + name + ".ir";
    progress("Saving", name + ".ir");
    std::string data;
    if (dev == dbDev_.device) {
        std::vector<std::pair<std::string, IrSignal>> sigs;
        for (size_t i = 0; i < dbDev_.cmds.size(); i++) {
            IrSignal s;
            if (db_.load(fs_, dbDev_.cmds[i], s)) sigs.push_back({dbDev_.cmds[i].name, s});
        }
        data = IrFile::serializeRaw(sigs, dbDev_.brand + " " + dbDev_.model + " - from the Logitech database, saved by CardHarmony");
    } else {
        auto r = fs_.open(setup_.devices[dev].irPath);
        if (r) {
            data.resize(r->size());
            if (!data.empty()) r->read((uint8_t*)&data[0], data.size());
        }
    }
    if (data.empty() || !fs_.writeFile(path, data)) {
        toast("Could not save");
        draw();
        return;
    }
    loadAll();
    showDevices();
    toast("Saved in Devices");
}

// Only the loose .ir files of /CardHarmony/ir: devices of setup.json are managed in Afterglow.
bool App::canRemove() {
    return !remote_.activity && !remote_.transient && !setup_.devices[remote_.index].fromSetup;
}

void App::removeSaved() {
    std::string name = toAscii(setup_.devices[remote_.index].name);
    std::string path = setup_.devices[remote_.index].irPath;
    if (!fs_.remove(path)) {
        toast("Could not remove");
        return;
    }
    loadAll();
    showDevices();
    toast("Removed: " + name);
}

void App::leaveRemote() {
    if (remote_.transient) setup_.removeTransientDevices();
    Screen back = remote_.back;
    sel_ = 0;
    if (back == Screen::Devices) showDevices();
    else if (back == Screen::Activities) showActivities();
    else if (back == Screen::Models) showModels();
    else if (back == Screen::Files) showFiles();
    else showHome();
}

// ---------------------------------------------------------------- keys

const std::vector<Page>& App::remotePages() {
    if (remote_.activity) return setup_.activities[remote_.index].pages;
    const Device& d = setup_.devices[remote_.index];
    return d.pages.empty() ? remote_.autoPages : d.pages;
}

std::vector<Step> App::resolveKey(const std::string& keyName) {
    if (remote_.activity) {
        for (auto& k : setup_.activities[remote_.index].keys)
            if (k.first == keyName) return k.second;
        return {};
    }
    int dev = remote_.index;
    const Device& d = setup_.devices[dev];
    if (!d.keys.empty()) {
        for (auto& k : d.keys)
            if (k.first == keyName) return {Step{dev, k.second}};
        return {};
    }
    for (auto& cand : commandCandidatesForKey(keyName))
        if (findCmd(dev, cand) >= 0) return {Step{dev, cand}};
    return {};
}

// The Cardputer key(s) a remote key is on, as printed on the keyboard.
std::string App::keyFor(const std::string& keyName) {
    std::string out;
    for (uint8_t k = 0; k < 56; k++)
        if (keymap_[k] == keyName) out += (out.empty() ? "" : " ") + keyLabel(k);
    return out;
}

void App::wakeDisplay() {
    if (dimmed_ || screenOff_) {
        M5Cardputer.Display.wakeup();
        M5Cardputer.Display.setBrightness(BRIGHT_ON);
        dimmed_ = screenOff_ = false;
        draw();
    }
}

void App::loop() {
    KeyEvent ev;
    if (keys_.poll(ev)) {
        bool wasOff = screenOff_;
        wakeDisplay();
        if (!wasOff) handleKey(ev);  // the key that wakes the screen does nothing else
    }
    uint32_t idle = millis() - keys_.lastActivityMs();
    if (!dimmed_ && set_.dimSec && idle > (uint32_t)set_.dimSec * 1000) {
        M5Cardputer.Display.setBrightness(BRIGHT_DIM);
        dimmed_ = true;
    }
    if (!screenOff_ && set_.offSec && idle > (uint32_t)set_.offSec * 1000) {
        M5Cardputer.Display.setBrightness(0);
        M5Cardputer.Display.sleep();
        screenOff_ = true;
        if (sdOk_) restCard(PIN_SD_CS);  // not used again before a key turns the screen on
    }
    ledUpdate();
    if (footerUntil_ && millis() > footerUntil_) {
        footerUntil_ = 0;
        footer_.clear();
        if (!screenOff_) draw();
    }
    // With the screen off there is nothing to do until a key is pressed. That key only
    // turns the screen on again.
    if (screenOff_ && !ledOffAt_ && !footerUntil_ && !ir_.busyMs() && napUntilKey()) return;
    delay(5);
}

void App::handleKey(const KeyEvent& ev) {
    switch (screen_) {
        case Screen::Remote: handleRemoteKey(ev); break;
        case Screen::Power: handlePowerKey(ev); break;
        case Screen::Settings: handleSettingsKey(ev); break;
        default: handleListKey(ev); break;
    }
}

// Arrows move through a list: one row up or down, a screen left or right.
bool App::moveSelection(const KeyEvent& ev, int& sel, int n) {
    if (ev.key == K_SEMICOLON) { if (n) sel = (sel + n - 1) % n; draw(); return true; }
    if (ev.key == K_DOT) { if (n) sel = (sel + 1) % n; draw(); return true; }
    if (ev.key == K_COMMA) { sel = std::max(0, sel - rows()); draw(); return true; }
    if (ev.key == K_SLASH) { sel = std::min(std::max(0, n - 1), sel + rows()); draw(); return true; }
    return false;
}

void App::handleListKey(const KeyEvent& ev) {
    int n = (int)items_.size();
    if (moveSelection(ev, sel_, n)) return;
    if (ev.key == K_ENTER) { listSelect(); return; }
    if (ev.key == K_ESC) {
        bool hadFilter = !filter_.empty();
        filter_.clear();
        sel_ = 0;
        if (hadFilter && (screen_ == Screen::Brands || screen_ == Screen::Models || screen_ == Screen::Files)) {
            if (screen_ == Screen::Brands) showBrands();
            else if (screen_ == Screen::Models) showModels();
            else showFiles();
            return;
        }
        if (screen_ == Screen::Models) { sel_ = brandSel_; showBrands(); return; }
        if (screen_ == Screen::Files && filesDir_ != "/") {
            size_t s = filesDir_.rfind('/');
            filesDir_ = s == 0 ? "/" : filesDir_.substr(0, s);
            showFiles();
            return;
        }
        showHome();
        return;
    }
    if (screen_ == Screen::Activities) {
        if (ev.key >= K_1 && ev.key <= K_1 + 8) {
            int a = ev.key - K_1;
            if (a < (int)setup_.activities.size()) startActivity(a);
        }
        return;
    }
    // typing filters the database and file lists
    if (screen_ == Screen::Brands || screen_ == Screen::Models || screen_ == Screen::Files) {
        if (ev.key == K_DEL) {
            if (!filter_.empty()) filter_.pop_back();
        } else if (ev.ch && ev.ch != ';' && ev.ch != '.' && ev.ch != ',' && ev.ch != '/') {
            filter_.push_back(ev.ch);
        } else {
            return;
        }
        sel_ = 0;
        if (screen_ == Screen::Brands) showBrands();
        else if (screen_ == Screen::Models) showModels();
        else showFiles();
    }
}

void App::listSelect() {
    if (items_.empty()) return;
    const ListItem& it = items_[sel_];
    switch (screen_) {
        case Screen::Home:
            if (it.value == -6) showActivities();
            else if (it.value == -1) showDevices();
            else if (it.value == -2) { filter_.clear(); sel_ = 0; showBrands(); }
            else if (it.value == -3) { filter_.clear(); sel_ = 0; filesDir_ = "/"; showFiles(); }
            else if (it.value == -4) allOff();
            else if (it.value == -5) { sel_ = 0; showSettings(); }
            break;
        case Screen::Activities:
            startActivity(it.value);
            break;
        case Screen::Devices:
            openRemote(false, it.value, Screen::Devices, false);
            break;
        case Screen::Brands:
            brandSel_ = it.value;
            filter_.clear();
            sel_ = 0;
            showModels();
            break;
        case Screen::Models:
            openDbModel(models_[it.value]);
            break;
        case Screen::Files:
            if (it.value == -1) {
                size_t s = filesDir_.rfind('/');
                filesDir_ = s == 0 ? "/" : filesDir_.substr(0, s);
                filter_.clear();
                sel_ = 0;
                showFiles();
            } else if (it.value == 1) {
                filesDir_ = (filesDir_ == "/" ? "" : filesDir_) + "/" + it.data;
                filter_.clear();
                sel_ = 0;
                showFiles();
            } else {
                setup_.removeTransientDevices();
                dbDev_ = DbDevice();
                std::string path = (filesDir_ == "/" ? "" : filesDir_) + "/" + it.data;
                int dev = setup_.addTransientDevice(fs_, it.data.substr(0, it.data.size() - 3), path);
                openRemote(false, dev, Screen::Files, true);
            }
            break;
        default:
            break;
    }
}

void App::handleRemoteKey(const KeyEvent& ev) {
    const auto& pages = remotePages();
    int np = (int)pages.size();
    // a removal asks for fn+S twice in a row; any other key calls it off
    bool confirmed = removeUntil_ && (int32_t)(removeUntil_ - millis()) > 0;
    removeUntil_ = 0;
    if (ev.key == K_ESC) { leaveRemote(); return; }
    if (ev.fn) {
        // fn combinations are commands of CardHarmony itself, never sent to a device
        if (ev.key == K_S && remote_.transient) saveTransient();
        else if (ev.key == K_S && canRemove()) {
            if (confirmed) {
                removeSaved();
            } else {
                removeUntil_ = millis() + 4000;
                toast("fn+S again to remove it", 4000);
            }
        }
        else if (ev.key == K_S && !remote_.activity) toast("Remove it in Afterglow (setup.json)");
        else if (ev.key == K_O) allOff();
        else if (!remote_.listMode && ev.key == K_COMMA && np) { remote_.page = (remote_.page + np - 1) % np; draw(); }
        else if (!remote_.listMode && ev.key == K_SLASH && np) { remote_.page = (remote_.page + 1) % np; draw(); }
        return;
    }
    if (ev.key == K_TAB) {
        if (remote_.listMode) remote_.listSel = sel_;
        remote_.listMode = !remote_.listMode;
        backToRemote();
        return;
    }
    if (remote_.listMode) {
        // in the list the arrows scroll and ok sends; every other key still sends its command
        if (moveSelection(ev, sel_, (int)items_.size())) return;
        if (ev.key == K_ENTER) {
            if (items_.empty()) return;
            if (items_[sel_].value == ROW_POWER) {
                remote_.listSel = sel_;
                showPower();
                return;
            }
            sendHeld(listSeqs_[items_[sel_].value]);
            draw();
            return;
        }
    } else {
        for (int k = 0; k < 4; k++) {
            if (ev.key == kSoftKeys[k]) {
                if (np && pages[remote_.page].slot[k].used()) sendHeld(pages[remote_.page].slot[k].seq);
                draw();
                return;
            }
        }
    }
    if (ev.key < 56 && !keymap_[ev.key].empty()) {
        auto seq = resolveKey(keymap_[ev.key]);
        if (seq.empty()) toast(keyTitle(keymap_[ev.key]) + ": not assigned");
        else sendHeld(seq);
        draw();
    }
}

void App::handlePowerKey(const KeyEvent& ev) {
    int n = (int)items_.size();
    if (ev.key == K_ESC) { backToRemote(); return; }
    if (!n) return;
    if (moveSelection(ev, sel_, n)) return;
    int dev = items_[sel_].value / 2;
    bool wanted = items_[sel_].value % 2 == 1;
    if (ev.key == K_ENTER) {
        // send the power command again, towards the state the activity wants
        sendPower(dev, wanted);
        setOn(dev, wanted);
        toast(toAscii(setup_.devices[dev].name) + (wanted ? ": power on sent" : ": power off sent"));
    } else if (ev.key == K_SPACE) {
        // only correct what the remote believes, without sending anything
        setOn(dev, !isOn(dev));
    } else {
        return;
    }
    items_[sel_].right = isOn(dev) ? "on" : "off";
    draw();
}

void App::handleSettingsKey(const KeyEvent& ev) {
    if (ev.key == K_ESC) { sel_ = 0; showHome(); return; }
    if (moveSelection(ev, sel_, (int)items_.size())) return;
    if (ev.key != K_ENTER || items_.empty()) return;
    switch (items_[sel_].value) {
        case 1: set_.bigText = !set_.bigText; break;
        case 2: set_.dimSec = nextChoice(kDimChoices, set_.dimSec); break;
        case 3: set_.offSec = nextChoice(kOffChoices, set_.offSec); break;
        case 4:
            set_.led = !set_.led;
            if (!set_.led) rgbLedWrite(PIN_LED, 0, 0, 0);
            break;
        case 5: set_.startInActivity = !set_.startInActivity; break;
        default: return;
    }
    saveSettings();
    showSettings();
}

// ---------------------------------------------------------------- drawing

int App::rows() const { return set_.bigText ? 4 : 6; }
int App::rowH() const { return set_.bigText ? 24 : 17; }
int App::footerY() const { return set_.bigText ? 119 : 121; }

void App::toast(const std::string& text, uint32_t ms) {
    footer_ = text;
    footerUntil_ = millis() + ms;
    draw();
}

void App::progress(const std::string& title, const std::string& line) {
    canvas_.fillSprite(C_BG);
    drawHeader(title, "");
    canvas_.setFont(set_.bigText ? &fonts::DejaVu18 : &fonts::DejaVu12);
    if (canvas_.textWidth(line.c_str()) > W - 8) canvas_.setFont(&fonts::DejaVu12);
    if (canvas_.textWidth(line.c_str()) > W - 8) canvas_.setFont(&fonts::DejaVu9);
    canvas_.setTextColor(C_TEXT);
    canvas_.setTextDatum(middle_center);
    canvas_.drawString(line.c_str(), W / 2, 70);
    canvas_.setTextDatum(top_left);
    canvas_.pushSprite(0, 0);
}

// Text with arrow marks, in the current font and text colour.
int App::richWidth(const std::string& s) {
    int tri = canvas_.fontHeight() * 6 / 10;
    int w = 0;
    std::string run;
    for (char c : s) {
        if (c >= A_UP && c <= A_RIGHT) {
            w += canvas_.textWidth(run.c_str()) + tri + 2;
            run.clear();
        } else {
            run.push_back(c);
        }
    }
    return w + canvas_.textWidth(run.c_str());
}

void App::drawRich(const std::string& s, int x, int yMid, bool alignRight, uint16_t color) {
    if (alignRight) x -= richWidth(s);
    int tri = canvas_.fontHeight() * 6 / 10;
    canvas_.setTextColor(color);
    canvas_.setTextDatum(middle_left);
    std::string run;
    auto flush = [&]() {
        if (run.empty()) return;
        canvas_.drawString(run.c_str(), x, yMid);
        x += canvas_.textWidth(run.c_str());
        run.clear();
    };
    for (char c : s) {
        if (c < A_UP || c > A_RIGHT) {
            run.push_back(c);
            continue;
        }
        flush();
        int x0 = x + 1, y0 = yMid - tri / 2, h = tri;
        switch (c) {
            case A_UP: canvas_.fillTriangle(x0, y0 + h, x0 + h, y0 + h, x0 + h / 2, y0, color); break;
            case A_DOWN: canvas_.fillTriangle(x0, y0, x0 + h, y0, x0 + h / 2, y0 + h, color); break;
            case A_LEFT: canvas_.fillTriangle(x0 + h, y0, x0 + h, y0 + h, x0, y0 + h / 2, color); break;
            default: canvas_.fillTriangle(x0, y0, x0, y0 + h, x0 + h, y0 + h / 2, color); break;
        }
        x += tri + 2;
    }
    flush();
    canvas_.setTextDatum(top_left);
}

void App::drawHeader(const std::string& title, const std::string& right) {
    canvas_.fillRect(0, 0, W, HEADER_H, C_PANEL);
    canvas_.setFont(&fonts::DejaVu12);
    canvas_.setTextColor(C_TEXT);
    std::string r = right;
    int bat = M5Cardputer.Power.getBatteryLevel();
    if (bat >= 0 && bat <= 100) r += (r.empty() ? "" : "  ") + std::to_string(bat) + "%";
    int rw = canvas_.textWidth(r.c_str());
    std::string t = title;
    while (t.size() > 1 && canvas_.textWidth(t.c_str()) > W - 16 - rw) t.pop_back();
    canvas_.setTextDatum(top_left);
    canvas_.drawString(t.c_str(), 5, 3);
    canvas_.setTextColor(C_DIM);
    canvas_.setTextDatum(top_right);
    canvas_.drawString(r.c_str(), W - 4, 3);
    canvas_.setTextDatum(top_left);
    canvas_.drawFastHLine(0, HEADER_H, W, C_ACCENT);
}

// Footer hints are separated by two spaces; the last ones go when they do not fit.
void App::drawFooter(const std::string& text) {
    int fy = footerY();
    canvas_.fillRect(0, fy, W, H - fy, C_BG);
    canvas_.setFont(set_.bigText ? &fonts::DejaVu12 : &fonts::DejaVu9);
    std::string s = footer_.empty() ? text : toAscii(footer_);
    while (richWidth(s) > W - 8) {
        size_t cut = s.rfind("  ");
        if (cut == std::string::npos || cut == 0) {
            s.pop_back();
            continue;
        }
        s = s.substr(0, cut);
    }
    drawRich(s, 4, fy + (H - fy) / 2, false, footer_.empty() ? C_DIM : C_WARN);
}

void App::drawList(const std::string& title, const std::string& headerRight) {
    bool searching = screen_ == Screen::Brands || screen_ == Screen::Models || screen_ == Screen::Files;
    std::string right = searching && !filter_.empty() ? "[" + filter_ + "]" : headerRight;
    drawHeader(title, right);
    int n = (int)items_.size();
    const int R = rows(), RH = rowH();
    int top = std::max(0, std::min(sel_ - R / 2, n - R));
    canvas_.setFont(set_.bigText ? &fonts::DejaVu18 : &fonts::DejaVu12);
    for (int r = 0; r < R && top + r < n; r++) {
        int i = top + r;
        int y = HEADER_H + 2 + r * RH;
        bool s = i == sel_;
        if (s) canvas_.fillRoundRect(2, y, W - 6, RH - 1, 4, C_ACCENT);
        int rw = items_[i].right.empty() ? 0 : richWidth(items_[i].right) + 10;
        std::string text = items_[i].text;
        int maxW = W - 16 - rw;
        while (text.size() > 1 && canvas_.textWidth(text.c_str()) > maxW) text.pop_back();
        canvas_.setTextColor(s ? C_BG : C_TEXT);
        canvas_.setTextDatum(middle_left);
        canvas_.drawString(text.c_str(), 7, y + RH / 2);
        if (rw) {
            drawRich(items_[i].right, W - 9, y + RH / 2, true, s ? C_BG : C_DIM);
        }
    }
    if (n == 0) {
        canvas_.setTextColor(C_DIM);
        canvas_.setTextDatum(middle_center);
        canvas_.drawString("nothing here", W / 2, 65);
    }
    canvas_.setTextDatum(top_left);
    // scroll bar
    if (n > R) {
        int area = R * RH;
        int h = std::max(8, area * R / n);
        int y = HEADER_H + 2 + (area - h) * top / std::max(1, n - R);
        canvas_.fillRect(W - 2, y, 2, h, C_DIM);
    }
}

void App::drawRemote() {
    std::string title = remote_.activity ? setup_.activities[remote_.index].name : setup_.devices[remote_.index].name;
    std::string save = remote_.transient ? "fn+S save  " : "";
    std::string remove = canRemove() ? "fn+S remove  " : "";
    if (remote_.listMode) {
        drawList(toAscii(title), "list");
        drawFooter(save + "ok send  tab buttons  " + remove + "esc back");
        return;
    }
    const auto& pages = remotePages();
    int np = (int)pages.size();
    drawHeader(toAscii(title), np > 1 ? std::to_string(remote_.page + 1) + "/" + std::to_string(np) : "");
    const int bw = 116, bh = 48;
    const int xs[2] = {3, 121}, ys[2] = {22, 71};
    for (int k = 0; k < 4; k++) {
        int x = xs[k % 2], y = ys[k / 2];
        const Button* b = np ? &pages[remote_.page].slot[k] : nullptr;
        bool used = b && b->used();
        canvas_.fillRoundRect(x, y, bw, bh, 7, used ? C_PANEL : C_OFF);
        // the key, as a solid badge in the corner
        const int bw2 = 17, bh2 = 16;
        canvas_.fillRoundRect(x + 3, y + 3, bw2, bh2, 3, used ? C_ACCENT : C_PANEL);
        canvas_.setFont(&fonts::FreeSansBold9pt7b);
        canvas_.setTextSize(0.75f);  // a W at full size is wider than the badge
        canvas_.setTextColor(used ? C_BG : C_OFF);
        canvas_.setTextDatum(middle_center);
        canvas_.drawString(keyLabel(kSoftKeys[k]).c_str(), x + 3 + bw2 / 2, y + 3 + bh2 / 2 + 1);
        canvas_.setTextSize(1);
        canvas_.setTextDatum(top_left);
        if (!used) continue;
        // label on up to two lines
        std::string label = humanize(b->title());
        canvas_.setFont(set_.bigText ? &fonts::DejaVu18 : &fonts::DejaVu12);
        canvas_.setTextColor(C_TEXT);
        std::vector<std::string> lines(1);
        // One line sits below the badge and may use the whole width; when the label needs two,
        // the first one gets less room, so it does not run under the badge.
        if (canvas_.textWidth(label.c_str()) <= bw - 12) {
            lines[0] = label;
        } else {
            auto room = [&](size_t line) { return line == 0 ? bw - 44 : bw - 12; };
            for (auto& w : split(label, ' ')) {
                std::string tryLine = lines.back().empty() ? w : lines.back() + " " + w;
                if (canvas_.textWidth(tryLine.c_str()) <= room(lines.size() - 1) || lines.back().empty()) lines.back() = tryLine;
                else lines.push_back(w);
            }
        }
        if (lines.size() > 2) {
            lines.resize(2);
            lines[1] += "..";
        }
        for (auto& l : lines)
            while (l.size() > 1 && canvas_.textWidth(l.c_str()) > bw - 8) l.pop_back();
        int lh = canvas_.fontHeight();
        canvas_.setTextDatum(middle_center);
        if (lines.size() == 1) {
            // a wide line moves down as far as it takes to clear the badge
            int cy = bh / 2 + 3;
            if (canvas_.textWidth(lines[0].c_str()) > bw - 44) cy = std::max(cy, 3 + bh2 + lh / 2);
            canvas_.drawString(lines[0].c_str(), x + bw / 2, y + cy);
        }
        else {
            canvas_.drawString(lines[0].c_str(), x + bw / 2, y + bh / 2 + 3 - lh / 2 - 1);
            canvas_.drawString(lines[1].c_str(), x + bw / 2, y + bh / 2 + 3 + lh / 2 + 1);
        }
        canvas_.setTextDatum(top_left);
    }
    std::string hint = save;
    if (np > 1) hint += std::string("fn+") + A_LEFT + A_RIGHT + " page  ";
    hint += "tab list  " + remove + "esc back";
    drawFooter(hint);
}

void App::draw() {
    if (screenOff_) return;
    canvas_.fillSprite(C_BG);
    switch (screen_) {
        case Screen::Home:
            drawList("CardHarmony");
            drawFooter("ok open");
            break;
        case Screen::Activities:
            drawList("Activities");
            drawFooter("ok start  1-9 quick start  esc back");
            break;
        case Screen::Devices:
            drawList("Devices");
            drawFooter("ok open  esc back");
            break;
        case Screen::Brands:
            drawList("Brands");
            drawFooter("type to search  ok open  esc back");
            break;
        case Screen::Models:
            drawList(toAscii(brands_[brandSel_].name));
            drawFooter("type to search  ok try  esc back");
            break;
        case Screen::Files:
            drawList(filesDir_);
            drawFooter("ok open  type to search  esc up");
            break;
        case Screen::Settings:
            drawList("Settings");
            drawFooter("ok change  esc back");
            break;
        case Screen::Power:
            drawList("Device states");
            drawFooter("ok resend  space correct  esc back");
            break;
        case Screen::Remote:
            drawRemote();
            break;
    }
    canvas_.pushSprite(0, 0);
}

}  // namespace ch
