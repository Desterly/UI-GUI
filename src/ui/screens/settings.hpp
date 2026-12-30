// The settings menu and its smaller pages.

#pragma once

#include "ui/screen.hpp"

#include <array>

// The menu.
class SettingsScreen : public Screen {
public:
    explicit SettingsScreen(Ui& ui);
    Section section() const override { return Section::settings; }
    void build() override;
    void update() override;

private:
    // The address on the page. Its row only exists while a cable is connected.
    std::string ethernet_;
    lv_obj_t* wifi_ = nullptr;
    lv_obj_t* lan_ = nullptr;
};

// What this printer is: name, version, serial number and so on.
class AboutScreen : public Screen {
public:
    explicit AboutScreen(Ui& ui);
    Section section() const override { return Section::settings; }
    void build() override;
    void update() override;

private:
    std::array<lv_obj_t*, 5> values_{};
};

// How long the display stays on.
class TimeoutScreen : public Screen {
public:
    using Screen::Screen;
    Section section() const override { return Section::settings; }
    void build() override;
};

// When a page makes way for Home.
class ReturnHomeScreen : public Screen {
public:
    using Screen::Screen;
    Section section() const override { return Section::settings; }
    void build() override;
};

// The language of the interface.
class LanguageScreen : public Screen {
public:
    using Screen::Screen;
    Section section() const override { return Section::settings; }
    void build() override;
};

// What the printer does by itself during and after a print.
class PreferencesScreen : public Screen {
public:
    using Screen::Screen;
    Section section() const override { return Section::settings; }
    void build() override;
    void update() override;

private:
    std::array<lv_obj_t*, 4> values_{};
    lv_obj_t* match_ = nullptr;
    lv_obj_t* sensitivity_ = nullptr;
};

// Camera-based defect detection.
class MonitoringScreen : public Screen {
public:
    using Screen::Screen;
    Section section() const override { return Section::settings; }
    void build() override;
    void update() override;

private:
    std::array<lv_obj_t*, 4> values_{};
    std::array<lv_obj_t*, 3> levels_{};
};

// Lets the user pick how sensitive a detector is. `report` is called with whether the printer accepted it.
void choose_sensitivity(Ui& ui, Detector detector, const std::string& title, std::function<void(bool)> report);
