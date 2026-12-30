// Manual control: temperatures, fans, toolheads and movement.

#pragma once

#include "ui/screen.hpp"

#include <array>

// Temperatures, speeds, toolheads and movement, on three tabs.
class ControlsScreen : public Screen {
public:
    // The tabs, from left to right.
    enum class Tab { control, toolheads, movement };
    explicit ControlsScreen(Ui& ui, Tab tab = Tab::control) : Screen(ui), tab_(tab) {}
    Section section() const override { return Section::control; }
    void build() override;
    void update() override;

protected:
    std::string hint() const override;

private:
    lv_obj_t* build_cell(int index, const std::string& name, int high, int height, Click on_click);
    void build_control();
    void build_toolheads();
    void build_movement();
    void adjust_speed();
    void jog(int axis, double distance);
    void apply(Control control, int value) { report(printer_.set(control, value)); }

    Tab tab_;
    // In hundredths of a millimeter.
    int jog_step_ = 100;
    // The warning about moving the bed was read.
    bool z_confirmed_ = false;
    // The dials of the first two tabs. The light has an icon instead.
    std::array<lv_obj_t*, 4> dials_{};
    std::array<lv_obj_t*, 4> values_{};
    std::array<lv_obj_t*, 4> details_{};
    std::array<lv_obj_t*, 4> cells_{};
    lv_obj_t* light_ = nullptr;
    // Only shown while something is heated.
    lv_obj_t* cool_ = nullptr;
    // Where each toolhead is, and its nozzle.
    std::array<lv_obj_t*, 4> places_{};
    std::array<lv_obj_t*, 4> nozzles_{};
};

// All fans, including those in the top cover when it is connected.
class FanScreen : public Screen {
public:
    // `introduced` is set when the guide for a new top cover led here.
    explicit FanScreen(Ui& ui, bool introduced = false) : Screen(ui), introduced_(introduced) {}
    Section section() const override { return Section::control; }
    void build() override;
    void update() override;
    bool leave() override;
    // Leaving asks a question then.
    bool stays_open() const override { return introduced_; }

private:
    // In percent. Empty while it is not known.
    std::optional<int> speed(int fan) const;
    void change(int fan);
    void apply(int fan, int percent);

    bool introduced_;
    int fan_count_ = 0;
    std::array<lv_obj_t*, 4> dials_{};
    lv_obj_t* cover_ = nullptr;
    std::array<lv_obj_t*, 4> values_{};
};

// One toolhead: temperature, nozzle, filament, and picking it up or parking it.
class ToolScreen : public Screen {
public:
    ToolScreen(Ui& ui, int tool) : Screen(ui), tool_(tool) {}
    Section section() const override { return Section::control; }
    void build() override;
    void update() override;

private:
    bool astray() const;
    bool attached() const;
    void move();

    int tool_;
    lv_obj_t* dial_ = nullptr;
    lv_obj_t* temperature_ = nullptr;
    lv_obj_t* place_ = nullptr;
    lv_obj_t* filament_ = nullptr;
    lv_obj_t* nozzle_ = nullptr;
    lv_obj_t* move_ = nullptr;
};

// Which nozzle is installed in a toolhead.
class NozzleScreen : public Screen {
public:
    NozzleScreen(Ui& ui, int tool);
    Section section() const override { return Section::control; }
    void build() override;

private:
    int tool_;
    double diameter_;
    bool high_flow_;
};

// Says where the settings of a newly connected top cover are.
class CoverGuideScreen : public Screen {
public:
    using Screen::Screen;
    void build() override;
    void update() override;
    bool leave() override;
    bool stays_open() const override { return true; }
};
