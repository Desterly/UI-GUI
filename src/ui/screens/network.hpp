// Network pages.

#pragma once

#include "device/wifi.hpp"
#include "ui/screen.hpp"

// Use without the cloud, and the programs that are connected.
class LanScreen : public Screen {
public:
    explicit LanScreen(Ui& ui);
    Section section() const override { return Section::settings; }
    void build() override;
    void update() override;

private:
    lv_obj_t* mode_ = nullptr;
    lv_obj_t* code_ = nullptr;
    lv_obj_t* clients_ = nullptr;
    lv_obj_t* change_ = nullptr;
    lv_obj_t* refresh_ = nullptr;
    lv_obj_t* disconnect_ = nullptr;
};

// Nearby networks.
class NetworkScreen : public Screen {
public:
    explicit NetworkScreen(Ui& ui);
    Section section() const override { return Section::settings; }
    void build() override;
    void update() override;

protected:
    std::string hint() const override;
    bool shows_printer_messages() const override { return false; }

private:
    void toggle_radio();
    void toggle_compatible();

    WifiStatus status_;
    bool filled_ = false;
    lv_obj_t* link_ = nullptr;
    lv_obj_t* scan_ = nullptr;
    lv_obj_t* disconnect_ = nullptr;
    lv_obj_t* compatible_ = nullptr;
    lv_obj_t* power_ = nullptr;
    lv_obj_t* list_ = nullptr;
};

// Networks that the printer has a password for.
class SavedNetworksScreen : public Screen {
public:
    using Screen::Screen;
    Section section() const override { return Section::settings; }
    void build() override;
    void update() override;

protected:
    std::string hint() const override;
    bool shows_printer_messages() const override { return false; }

private:
    WifiStatus status_;
    bool filled_ = false;
    lv_obj_t* list_ = nullptr;
};

// Joins a nearby, saved or hidden network.
class JoinNetworkScreen : public Screen {
public:
    // Where the network comes from. A hidden one also needs its name typed in.
    enum class Kind { nearby, saved, hidden };
    JoinNetworkScreen(Ui& ui, Kind kind, WifiNetwork network = {});
    void build() override;
    void update() override;

protected:
    std::string hint() const override;
    bool shows_printer_messages() const override { return false; }

private:
    void build_name();
    void build_password();
    void build_details();
    void name_done();
    void join();

    Kind kind_;
    WifiNetwork network_;
    // What was sent to the radio last, until it is connected.
    std::string joining_;
    lv_obj_t* ssid_ = nullptr;
    lv_obj_t* password_ = nullptr;
    lv_obj_t* security_ = nullptr;
};
