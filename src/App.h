#pragma once
#include <M5Cardputer.h>
#include <Preferences.h>
#include <string>
#include <vector>
#include "core/LogiDb.h"
#include "core/Setup.h"
#include "hw/IrTx.h"
#include "hw/Keys.h"
#include "hw/SdFs.h"

namespace ch {

class App {
public:
    void begin();
    void loop();

private:
    enum class Screen { Home, Activities, Remote, Devices, Brands, Models, Files, Power, Settings };

    struct ListItem {
        std::string text;
        std::string right;  // may hold the arrow marks drawn by drawRich()
        int value = 0;
        std::string data;
    };

    struct RemoteCtx {
        bool activity = false;
        int index = -1;          // activity or device index
        int page = 0;
        bool listMode = false;   // every command in a list instead of the four screen buttons
        int listSel = 0;
        std::vector<Page> autoPages;
        Screen back = Screen::Home;
        bool transient = false;  // a device opened from the database or the file browser
    };

    // device data, wherever it comes from (a .ir file or the database)
    struct DbDevice {
        int device = -1;  // index in setup.devices, -1 when none
        std::string brand, model;
        std::vector<LogiDb::Command> cmds;
    };

    // what the user can change in Settings, kept in NVS
    struct Settings {
        int dimSec = 20;   // 0: never
        int offSec = 60;   // 0: never
        bool bigText = false;
        bool led = true;
        bool startInActivity = false;  // open the running activity when switched on
    };

    SdFs fs_;
    IrTx ir_;
    Keys keys_;
    Setup setup_;
    LogiDb db_{"/CardHarmony/db"};
    Preferences prefs_;
    M5Canvas canvas_{&M5Cardputer.Display};
    bool sdOk_ = false;
    bool dbOk_ = false;
    Settings set_;

    Screen screen_ = Screen::Home;
    RemoteCtx remote_;
    DbDevice dbDev_;
    int currentActivity_ = -1;

    // generic list state
    std::vector<ListItem> items_;
    int sel_ = 0;
    std::string filter_;
    std::string footer_;
    uint32_t footerUntil_ = 0;
    // what each row of the remote's command list sends
    std::vector<std::vector<Step>> listSeqs_;

    // database navigation
    std::vector<LogiDb::Brand> brands_;
    std::vector<LogiDb::Model> models_;
    int brandSel_ = 0;
    // file browser
    std::string filesDir_ = "/";

    // keymap: Cardputer key -> Logitech key name
    std::string keymap_[56];

    // display power and the send LED
    bool dimmed_ = false, screenOff_ = false;
    uint32_t ledOffAt_ = 0;
    uint32_t removeUntil_ = 0;  // fn+S again before this time removes the open device

    // --- setup and state
    void loadAll();
    void loadKeymap();
    void loadSettings();
    void saveSettings();
    bool isOn(int dev);
    void setOn(int dev, bool on);
    std::string stateKey(int dev);

    // --- commands
    int cmdCount(int dev);
    std::string cmdName(int dev, int i);
    int findCmd(int dev, const std::string& name);
    bool loadCmd(int dev, int i, IrSignal& s, std::string* err);
    bool sendStep(const Step& st, bool showFeedback = true);
    void sendSequence(const std::vector<Step>& seq);
    bool runSteps(const std::vector<Step>& seq, const std::string& title = "", const std::vector<uint32_t>& readyAt = {});
    bool pause(uint32_t ms, bool escStops);
    void sendHeld(const std::vector<Step>& seq);
    bool sendPower(int dev, bool on);
    void ledOn();
    void ledDone();
    void ledUpdate();

    // --- activities
    void startActivity(int a);
    void allOff();

    // --- screens
    void showHome();
    void showActivities();
    void showDevices();
    void showBrands();
    void showModels();
    void showFiles();
    void showSettings();
    void showPower();
    void openRemote(bool activity, int index, Screen back, bool transient);
    void backToRemote();
    void buildRemoteList();
    void openDbModel(const LogiDb::Model& m);
    void saveTransient();
    bool canRemove();
    void removeSaved();
    void leaveRemote();

    void handleKey(const KeyEvent& ev);
    void handleListKey(const KeyEvent& ev);
    void listSelect();
    void handleRemoteKey(const KeyEvent& ev);
    void handlePowerKey(const KeyEvent& ev);
    void handleSettingsKey(const KeyEvent& ev);
    bool moveSelection(const KeyEvent& ev, int& sel, int n);

    const std::vector<Page>& remotePages();
    std::vector<Step> resolveKey(const std::string& keyName);
    std::string keyFor(const std::string& keyName);

    // --- drawing
    void draw();
    void drawHeader(const std::string& title, const std::string& right);
    void drawFooter(const std::string& text);
    void drawList(const std::string& title, const std::string& headerRight = "");
    void drawRemote();
    void progress(const std::string& title, const std::string& line);
    void toast(const std::string& text, uint32_t ms = 1500);
    void wakeDisplay();
    int richWidth(const std::string& s);
    void drawRich(const std::string& s, int x, int yMid, bool alignRight, uint16_t color);
    int rows() const;
    int rowH() const;
    int footerY() const;
};

}  // namespace ch
