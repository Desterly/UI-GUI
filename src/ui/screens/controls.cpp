// Manual control: temperatures, fans, toolheads and movement.

#include "ui/screens/controls.hpp"

#include "ui/screens/filament.hpp"
#include "ui/screens/format.hpp"
#include "ui/screens/calibration.hpp"
#include "ui/ui.hpp"

#include <cstdio>

namespace {
constexpr const char* control_names[]{"Heated Bed Temp", "Printing Speed", "Fan Speed", "LED Strip"};
constexpr const char* fan_names[]{"Main Cooling Fan Speed", "Assist Cooling Fan Speed", "Exhaust fan speed", "Recirculation fan speed"};
}

// Changing the tab builds the page again.
void ControlsScreen::build()
{
    header("Control");
    constexpr const char* tabs[]{"Temperature", "Toolheads", "Movement"};
    for (int index = 0; index < 3; ++index) {
        const auto tab = static_cast<Tab>(index);
        make_.button(root_, tabs[index], 14 + index * 153, 55, 146, 38, [this, tab] {
            tab_ = tab;
            ui_.rebuild();
        }, tab == tab_);
    }
    switch (tab_) {
    case Tab::control: build_control(); break;
    case Tab::toolheads: build_toolheads(); break;
    case Tab::movement: build_movement(); break;
    }
    notice(287);
}

// Bed, speed, fan and light.
void ControlsScreen::build_control()
{
    for (int index = 0; index < 4; ++index) {
        const auto control = static_cast<Control>(index);
        auto* card = make_.panel(root_, 14 + index % 2 * 231, 105 + index / 2 * 84, 221, 76);
        make_.text(card, control_names[index], 11, 10, 196, &lv_font_montserrat_14, theme::subtle);
        values_[index] = make_.text(card, "", 11, 35, 131, &lv_font_montserrat_18, theme::ink);
        buttons_[index] = make_.button(card, "Set", 151, 33, 59, 31, [this, control] {
            if (control == Control::fan) ui_.open<FanScreen>();
            else if (control == Control::light) toggle_light();
            else adjust(control);
        });
    }
}

// One card for each toolhead, which opens its page.
void ControlsScreen::build_toolheads()
{
    for (int tool = 0; tool < tool_count; ++tool) {
        auto* card = make_.panel(root_, 14 + tool % 2 * 231, 105 + tool / 2 * 84, 221, 76);
        Widgets::on_click(card, [this, tool] { ui_.open<ToolScreen>(tool); });
        make_.text(card, tool_title(tool), 11, 10, 196, &lv_font_montserrat_14, theme::subtle);
        values_[tool] = make_.text(card, "", 11, 35, 196, &lv_font_montserrat_18, theme::ink);
    }
}

// Buttons for each axis, the distance to move, and homing.
void ControlsScreen::build_movement()
{
    constexpr const char* axes[]{"X", "Y", "Z"};
    for (int axis = 0; axis < 3; ++axis) {
        const int left = 14 + axis * 153;
        make_.text(root_, axes[axis], left + 7, 103, 24, &lv_font_montserrat_18, theme::mint);
        values_[axis] = make_.text(root_, "", left + 32, 105, 114, &lv_font_montserrat_14, theme::ink);
        make_.button(root_, "-", left, 131, 67, 45, [this, axis] { jog(axis, -jog_step_ / 100.); });
        make_.button(root_, "+", left + 75, 131, 67, 45, [this, axis] { jog(axis, jog_step_ / 100.); });
    }
    constexpr int steps[]{10, 100, 1000};
    constexpr const char* names[]{"0.1 mm", "1 mm", "10 mm"};
    for (int index = 0; index < 3; ++index) {
        make_.button(root_, names[index], 14 + index * 153, 184, 145, 39, [this, step = steps[index]] {
            jog_step_ = step;
            ui_.rebuild();
        }, jog_step_ == steps[index]);
    }
    make_.button(root_, "Home XY", 14, 232, 220, 41, [this] {
        dialogs_.confirm("Home XY", "Home the horizontal axes?", "Home", [this] { report(printer_.home_axes(true)); });
    });
    make_.button(root_, "Home all axes", 244, 232, 222, 41, [this] {
        dialogs_.confirm("Home all axes", "Home X, Y, and Z?", "Home", [this] { report(printer_.home_axes(false)); });
    });
}

// What to know before using this tab.
std::string ControlsScreen::hint() const
{
    if (!state_.ready) return "Controls become available when Klipper is ready.";
    if (const int tool = state_.moving_tool(); tool >= 0) {
        return "Moving toolhead " + std::to_string(tool + 1) + "...";
    }
    if (tab_ == Tab::movement && state_.homed.find('z') == std::string::npos) return "Not homed. Only Z can move, without limits.";
    if (tab_ != Tab::toolheads) return {};
    for (int tool = 0; tool < tool_count; ++tool) {
        if (state_.is_active_tool(tool)) return "Active tool | " + std::to_string(tool + 1);
    }
    return "Toolhead temperatures";
}

// Only the values of the open tab.
void ControlsScreen::update()
{
    switch (tab_) {
    case Tab::control:
        make_.set(values_[0], reading(state_.bed, "°") + " / " + reading(state_.bed_target, "°C"));
        make_.set(values_[1], reading(state_.speed, "%"));
        make_.set(values_[2], reading(state_.fan, "%"));
        make_.set(values_[3], on_off(state_.light));
        for (auto* button : buttons_) Widgets::enable(button, state_.ready);
        break;
    case Tab::toolheads:
        for (int tool = 0; tool < tool_count; ++tool) {
            make_.set(values_[tool], reading(state_.tools[tool].temperature, "°") + " / " +
                                     reading(state_.tools[tool].target, "°C"));
        }
        break;
    case Tab::movement:
        for (int axis = 0; axis < 3; ++axis) {
            char value[32] = "--";
            if (state_.position) std::snprintf(value, sizeof value, "%.2f mm", (*state_.position)[axis]);
            make_.set(values_[axis], value);
        }
        break;
    }
}

// A keypad for the bed, and a slider for the speed.
void ControlsScreen::adjust(Control control)
{
    const auto title = control_names[static_cast<int>(control)];
    const auto done = [this, control](int value) { apply(control, value); };
    if (control == Control::bed) {
        dialogs_.number(title, {state_.bed_target.value_or(0), 0, 100, 5, " °C", {5, 20, 50}}, done);
    } else {
        dialogs_.slide(title, {state_.speed.value_or(100), 50, 150, 5, "%", {}, {50, 100, 120, 150}}, done);
    }
}

// Asks once before the bed moves for the first time, because it can run into a print or a tool.
void ControlsScreen::jog(int axis, double distance)
{
    const auto go = [this, axis, distance] { report(printer_.jog(axis, distance)); };
    if (axis != 2 || z_confirmed_) {
        go();
        return;
    }
    dialogs_.confirm("Move the bed?", "Check that no print or tool is near the bed and the toolhead.", "Move", [this, go] {
        z_confirmed_ = true;
        go();
    });
}

// Four fans with the top cover, and two without it.
void FanScreen::build()
{
    header("Fan Speed");
    fan_count_ = state_.purifier == true ? 4 : 2;
    for (int fan = 0; fan < fan_count_; ++fan) {
        auto* card = make_.panel(root_, 14 + 230 * (fan % 2), 60 + 89 * (fan / 2), 222, 80);
        make_.text(card, fan_names[fan], 12, 10, 194, &lv_font_montserrat_14, theme::subtle);
        values_[fan] = make_.text(card, "", 12, 40, 108, &lv_font_montserrat_18, theme::ink);
        make_.button(card, "Set", 133, 36, 75, 33, [this, fan] {
            change(fan);
        });
    }
    cover_ = fan_count_ > 2 ? make_.text(root_, "", 14, 240, 452, &lv_font_montserrat_14, theme::subtle) : nullptr;
    notice(268, 14, 452, 2);
}

// Asks before a fan slows down when that can do harm.
void FanScreen::change(int fan)
{
    const int now = speed(fan).value_or(0);
    dialogs_.slide(fan_names[fan], {now, 0, 100, 5, "%", {}, {0, 25, 50, 75, 100}}, [this, fan, now](int percent) {
        const bool filter = fan == 3;
        // Slowing a fan matters to a running print, and the filter only works while air moves through it.
        if (percent < now && (state_.active() || filter)) {
            dialogs_.confirm("Lower the fan speed?", filter ? "Less air passes through the filter then."
                                                            : "This can affect the quality of the print.", "Lower",
                             [this, fan, percent] { apply(fan, percent); });
        } else {
            apply(fan, percent);
        }
    });
}

// In the order of the cards.
std::optional<int> FanScreen::speed(int fan) const
{
    const std::optional<int> speeds[]{state_.fan, state_.assist_fan, state_.purifier_exhaust, state_.purifier_inner};
    return speeds[fan];
}

// The part fan has a request of its own.
void FanScreen::apply(int fan, int percent)
{
    if (fan == 0) report(printer_.set(Control::fan, percent));
    else report(printer_.accessory_fan(fan > 1, fan == 3, percent));
}

// Builds the page again when the top cover comes or goes.
void FanScreen::update()
{
    if (fan_count_ != (state_.purifier == true ? 4 : 2)) {
        ui_.rebuild();
        return;
    }
    for (int fan = 0; fan < fan_count_; ++fan) make_.set(values_[fan], reading(speed(fan), "%"));
    if (cover_) {
        constexpr const char* modes[]{"Idle", "Cooling the chamber", "Warming the chamber", "Keeping the chamber warm"};
        const int mode = state_.purifier_mode.value_or(-1);
        std::string text = std::string("Top Cover | ") + (mode >= 0 && mode < 4 ? modes[mode] : "Connected");
        if (state_.filter_seconds) text += " | Filter used " + std::to_string(*state_.filter_seconds / 3600) + " h";
        make_.set(cover_, text);
    }
}

// After the introduction of the top cover, offers to calibrate again.
bool FanScreen::leave()
{
    if (!introduced_) return true;
    introduced_ = false;
    if (state_.purifier != true || !state_.idle()) return true;
    dialogs_.ask("Vibration Compensation", "The top cover changes how the printer vibrates. Calibrate again for the best print quality.",
                 "Not now", [this] { ui_.back(); }, "Calibrate Now", [this] {
        ui_.open<CalibrationRunScreen>(std::vector<CalibrationTask>{CalibrationTask::vibration});
    });
    return false;
}

// Pictures of the cover and of the way to its settings.
void CoverGuideScreen::build()
{
    header("New top cover", false);
    make_.text(root_, "New top cover detected", 14, 57, 452, &lv_font_montserrat_16, theme::mint);
    ui_.picture(root_, "png/top_cover.png", 14, 82, 150, 140);
    const bool pictures = ui_.picture(root_, "png/top_cover_navi.png", 184, 82, 130, 80) != nullptr;
    ui_.picture(root_, "png/top_cover_enter.png", 330, 82, 136, 80);
    make_.text(root_, "Its fans and filter are on the control page, under Fan Speed.", pictures ? 184 : 14, pictures ? 172 : 90,
               pictures ? 282 : 452, &lv_font_montserrat_16, theme::ink, 3);
    make_.button(root_, "Later", 14, 263, 221, 43, [this] { ui_.back(); });
    make_.button(root_, "Open top cover", 245, 263, 221, 43, [this] {
        ui_.settings().save_cover_introduced(true);
        ui_.restart_at<FanScreen>(true);
    }, true);
}

// Closes when the cover is gone.
void CoverGuideScreen::update()
{
    // It was taken off again.
    if (state_.ready && state_.purifier == false) ui_.back();
}

// Counts as shown, unless the cover was only taken off again.
bool CoverGuideScreen::leave()
{
    if (state_.purifier == true) ui_.settings().save_cover_introduced(true);
    return true;
}

// Everything that can be done with one toolhead.
void ToolScreen::build()
{
    header("Toolhead " + std::to_string(tool_ + 1));
    temperature_ = make_.text(root_, "", 14, 61, 230, &lv_font_montserrat_24, theme::ink);
    nozzle_ = make_.text(root_, "", 14, 100, 450, &lv_font_montserrat_16, theme::subtle);
    attached_ = make_.text(root_, "", 250, 68, 216, &lv_font_montserrat_16, theme::mint);
    lv_obj_set_style_text_align(attached_, LV_TEXT_ALIGN_RIGHT, 0);
    make_.button(root_, "Nozzle temperature", 14, 139, 220, 46, [this] {
        dialogs_.number("Nozzle temperature", {state_.tools[tool_].target.value_or(0),
                                               printer_.minimum_tool_temperature(tool_), 300, 5, " °C", {5, 20, 50}},
                        [this](int value) { report(printer_.heat_tool(tool_, value)); });
    });
    make_.button(root_, "Filament profile", 244, 139, 222, 46, [this] { ui_.open<ProfileScreen>(tool_); });
    make_.button(root_, "Attach", 14, 198, 220, 46, [this] {
        dialogs_.confirm("Attach toolhead", "Pick up the selected toolhead?", "Attach",
                         [this] { report(printer_.tool_action(tool_, true)); });
    });
    make_.button(root_, "Park", 244, 198, 222, 46, [this] {
        dialogs_.confirm("Park toolhead", "Return the selected toolhead to its dock?", "Park",
                         [this] { report(printer_.tool_action(tool_, false)); });
    });
    make_.button(root_, "Extrude", 14, 254, 139, 39, [this] { report(printer_.extrude(tool_, false)); });
    make_.button(root_, "Retract", 165, 254, 139, 39, [this] { report(printer_.extrude(tool_, true)); });
    make_.button(root_, "Nozzle info", 316, 254, 150, 39, [this] { ui_.open<NozzleScreen>(tool_); });
    notice(299);
}

// Also points out a toolhead that is neither in its dock nor on the carriage.
void ToolScreen::update()
{
    const auto& tool = state_.tools[tool_];
    make_.set(temperature_, reading(tool.temperature, "°") + " / " + reading(tool.target, "°C"));
    char size[36] = "Nozzle size not reported";
    if (tool.nozzle_diameter) {
        std::snprintf(size, sizeof size, "Nozzle %.1f mm%s", *tool.nozzle_diameter, tool.nozzle_type == "high_flow" ? " | High flow" : "");
    }
    using Place = ToolState::Place;
    const bool lost = !tool.moving && tool.place == Place::lost;
    const bool attached = state_.is_active_tool(tool_) || tool.place == Place::carriage;
    make_.set(attached_, tool.moving ? "Moving..." : lost ? "Not in its dock" : attached ? "Attached" : "In its dock");
    Widgets::set_text_color(attached_, lost ? theme::amber : theme::mint);
    make_.set(nozzle_, size);
}

// Starts with what the printer has on record.
NozzleScreen::NozzleScreen(Ui& ui, int tool)
    : Screen(ui), tool_(tool), diameter_(state_.tools[tool].nozzle_diameter.value_or(0.4)),
      high_flow_(state_.tools[tool].nozzle_type == "high_flow")
{}

// Size and type. Nothing is sent before Save.
void NozzleScreen::build()
{
    header("Nozzle settings");
    make_.text(root_, tool_title(tool_), 15, 65, 445, &lv_font_montserrat_18, theme::ink);
    static constexpr double diameters[]{0.2, 0.4, 0.6, 0.8};
    static constexpr const char* sizes[]{"0.2 mm", "0.4 mm", "0.6 mm", "0.8 mm"};
    for (int index = 0; index < 4; ++index) {
        make_.button(root_, sizes[index], 14 + 115 * index, 103, 106, 42, [this, index] {
            diameter_ = diameters[index];
            ui_.rebuild();
        }, diameter_ == diameters[index]);
    }
    const auto flow = [this](const char* title, int left, int width, bool high) {
        make_.button(root_, title, left, 167, width, 42, [this, high] {
            high_flow_ = high;
            ui_.rebuild();
        }, high_flow_ == high);
    };
    flow("Standard", 14, 220, false);
    flow("High flow", 244, 222, true);
    notice(226);
    make_.button(root_, "Save", 302, 256, 164, 47, [this] {
        dialogs_.confirm("Save nozzle settings", "Apply the selected diameter and nozzle type?", "Save",
                         [this] { report(printer_.set_nozzle(tool_, diameter_, high_flow_)); });
    }, true);
}
