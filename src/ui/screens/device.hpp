// Pages about the printer itself: messages, maintenance, firmware, usage and storage.

#pragma once

#include "ui/screen.hpp"

#include "device/device_indicators.hpp"

#include <array>
#include <chrono>
#include <cstddef>

// Reports from the printer's exception manager.
class MessagesScreen : public Screen {
public:
    explicit MessagesScreen(Ui& ui);
    Section section() const override { return Section::home; }
    void build() override;
    void update() override;
    bool stays_open() const override { return true; }

private:
    lv_obj_t* list_ = nullptr;
    std::string shown_;
};

// Opens the page that deals with this problem. Null if there is none.
Click remedy(Ui& ui, const DeviceMessage& message);

// One report: what it means, where to read more, and where to fix it.
class MessageScreen : public Screen {
public:
    MessageScreen(Ui& ui, DeviceMessage message) : Screen(ui), message_(std::move(message)) {}
    void build() override;
    bool stays_open() const override { return true; }

private:
    DeviceMessage message_;
};

// Service functions, and the switches that need some care.
class MaintenanceScreen : public Screen {
public:
    explicit MaintenanceScreen(Ui& ui);
    Section section() const override { return Section::settings; }
    void build() override;
    void update() override;

private:
    void toggle_advanced();
    void toggle_maintenance();
    void toggle_root();

    bool ssh_ = false;
    // Looking for the server takes a moment, so it is not done on every update.
    std::chrono::steady_clock::time_point ssh_checked_{};
    unsigned revision_ = 0;
    std::array<lv_obj_t*, 3> values_{};
};

// The name of the printer.
class IdentityScreen : public Screen {
public:
    explicit IdentityScreen(Ui& ui);
    void build() override;
    void update() override;

private:
    void rename();

    lv_obj_t* name_ = nullptr;
    bool filled_ = false;
};

// The installed firmware, and its update from a file.
class FirmwareScreen : public Screen {
public:
    explicit FirmwareScreen(Ui& ui);
    void build() override;
    void update() override;
    bool leave() override;
    bool keep_awake() const override { return installing(); }
    bool stays_open() const override { return installing() || seen_.state == "failed"; }

private:
    // An update is being installed.
    bool installing() const;

    // Reports from before this screen opened are old news.
    UpdateProgress seen_;
    bool install_requested_ = false;
    lv_obj_t* version_ = nullptr;
    lv_obj_t* status_ = nullptr;
    lv_obj_t* meter_ = nullptr;
    lv_obj_t* local_ = nullptr;
};

// Counters for prints, toolhead changes and the filter, and the maintenance that goes with them.
class UsageScreen : public Screen {
public:
    explicit UsageScreen(Ui& ui);
    Section section() const override { return Section::settings; }
    void build() override;
    void update() override;

private:
    lv_obj_t* jobs_ = nullptr;
    lv_obj_t* time_ = nullptr;
    std::array<lv_obj_t*, tool_count> pickups_{};
    lv_obj_t* lubrication_ = nullptr;
    lv_obj_t* filter_ = nullptr;
};

// Free space on the printer.
class StorageScreen : public Screen {
public:
    explicit StorageScreen(Ui& ui);
    Section section() const override { return Section::settings; }
    void build() override;
    void update() override;

private:
    lv_obj_t* capacity_ = nullptr;
};
