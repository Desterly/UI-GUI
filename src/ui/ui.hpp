// The interface as a whole.

#pragma once

#include "device/device_indicators.hpp"
#include "ui/alerts.hpp"
#include "ui/dialogs.hpp"
#include "ui/menu.hpp"
#include "ui/screen.hpp"
#include "ui/settings_store.hpp"
#include "ui/sleeper.hpp"
#include "ui/translator.hpp"
#include "ui/widgets.hpp"

#include <algorithm>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

class Storage;
class System;
class Wifi;

// Owns what every screen shares, and the stack of open screens.
class Ui {
public:
    // What the interface works with. Anything that is left out is simply not offered.
    struct Options {
        std::string preferences;
        std::string resources = "/home/lava/resource";
        // Switches the backlight off and on. Returns whether that worked.
        std::function<bool(bool on)> display_power;
        Wifi* wifi = nullptr;
        Storage* storage = nullptr;
        System* system = nullptr;
        // Translations that people add for text the firmware has no string for: LANGUAGE.json, with
        // the English text as the key.
        std::string translations = "/home/lava/printer_data/config/u1-gui-locales";
        std::string mac_address = "/sys/class/net/wlan0/address";
    };

    // `state` is read on every refresh and must outlive the interface.
    Ui(lv_display_t* display, Moonraker& printer, const PrinterState& state, Options options);
    ~Ui();
    Ui(const Ui&) = delete;
    Ui& operator=(const Ui&) = delete;

    // Shows Home.
    void start();
    // Call several times a second.
    void refresh();
    // The latest news from DeviceIndicators.
    void set_indicators(Indicators indicators) { indicators_ = indicators; }

    // Navigation. A screen may call these from its own handlers: it stays alive until the next refresh.
    template<class T, class... Args>
    void open(Args&&... args) { push(std::make_unique<T>(*this, std::forward<Args>(args)...)); }
    // Opens a page directly above Home, and closes everything else.
    template<class T, class... Args>
    void restart_at(Args&&... args)
    {
        auto screen = std::make_unique<T>(*this, std::forward<Args>(args)...);
        unwind();
        push(std::move(screen));
    }
    // Whether a page of this kind is open, even if another one covers it.
    template<class T>
    bool is_open() const
    {
        return std::any_of(stack_.begin(), stack_.end(), [](const auto& screen) {
            return dynamic_cast<const T*>(screen.get()) != nullptr;
        });
    }
    // Returns to the page before, unless the current one wants to stay.
    void back();
    // Closes everything above Home.
    void home();
    // Goes to a part of the menu, unless the current page wants to stay.
    void go(Section section);
    // Creates the current screen's widgets again.
    void rebuild();

    // What pages work with. Wi-Fi, storage and system can be null.
    Moonraker& printer() { return printer_; }
    const PrinterState& state() const { return state_; }
    Wifi* wifi() { return options_.wifi; }
    Storage* storage() { return options_.storage; }
    System* system() { return options_.system; }
    // Of the wireless interface.
    std::string mac_address() const;
    const Widgets& widgets() const { return widgets_; }
    Dialogs& dialogs() { return dialogs_; }
    Translator& translator() { return translator_; }
    SettingsStore& settings() { return settings_; }
    const Indicators& indicators() const { return indicators_; }
    lv_obj_t* root() { return root_; }
    // One of the firmware's own pictures, such as "png/top_cover.png", scaled to fit. Null when this
    // printer does not have it.
    lv_obj_t* picture(lv_obj_t* parent, const std::string& name, int left, int top, int width, int height);
    // The same for any other file.
    lv_obj_t* picture_file(lv_obj_t* parent, const std::string& path, int left, int top, int width, int height);
    // The connection to the printer in one or two words.
    std::string connection_text() const;
    // The display is turned off.
    bool asleep() const { return sleeper_.asleep(); }

private:
    // Puts a page on top and shows it.
    void push(std::unique_ptr<Screen> screen);
    // Takes every page above Home off the stack.
    void unwind();
    // Shows the page that is on top now.
    void show_current();
    // Questions that can come up on any screen.
    void update_prompts();
    // The page that is shown until the printer is ready.
    void show_startup();
    // Goes back to Home when nobody needs the page anymore, if the user wants that.
    void return_home();
    // Everything that was started has ended, and nothing on the display waits for an answer.
    bool settled() const;
    // Watches the top cover being put on and taken off.
    void update_cover();
    // Tells the printer that an update is being installed, and that it failed.
    void mark_update();
    // Switches Wi-Fi on, unless the user has switched it off. Then applies the saved compatibility mode, which the
    // radio forgets when it is switched off.
    void start_wifi();

    Moonraker& printer_;
    const PrinterState& state_;
    Options options_;
    lv_obj_t* root_;
    Translator translator_;
    SettingsStore settings_;
    Widgets widgets_;
    Dialogs dialogs_;
    Menu menu_;
    Alerts alerts_;
    Sleeper sleeper_;
    Indicators indicators_;
    // When settled() became true, by LVGL's clock.
    uint32_t settled_at_ = 0;
    // Which of the questions below is open now.
    enum class Prompt { none, startup, access, recovery } prompt_ = Prompt::none;
    // The user chose to go on without the printer, until it is ready again.
    bool startup_dismissed_ = false;
    bool recovery_offered_ = false;
    // Who the open connection request is from.
    std::string prompted_for_;
    // The top cover is connected, and was taken off since.
    bool cover_seen_ = false;
    bool cover_lost_ = false;
    std::chrono::steady_clock::time_point update_marked_at_{};
    lv_obj_t* startup_title_ = nullptr;
    lv_obj_t* startup_text_ = nullptr;
    lv_obj_t* startup_restart_ = nullptr;
    bool wifi_started_ = false;
    bool wifi_mode_restored_ = false;
    // Holds the widgets of the current page.
    lv_obj_t* page_ = nullptr;
    // Whose widgets are shown completely, or null while a screen is being built.
    Screen* shown_ = nullptr;
    std::vector<std::unique_ptr<Screen>> stack_;
    // Pages that were closed since the last refresh. They may still be running one of their own functions, so they
    // are deleted later.
    std::vector<std::unique_ptr<Screen>> closed_;
};
