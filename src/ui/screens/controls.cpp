// Manual control: temperatures, fans, toolheads and movement.

#include "ui/screens/controls.hpp"

#include "ui/screens/filament.hpp"
#include "ui/screens/format.hpp"
#include "ui/screens/calibration.hpp"
#include "ui/ui.hpp"

#include <cstdio>
#include <utility>

namespace {
// The titles of the dialogs, and the shorter names on the page.
constexpr const char* control_names[]{"Heated bed temperature", "Printing speed", "Fan speed", "LED strip"};
constexpr const char* short_names[]{"Heated bed", "Print speed", "Fans", "LED strip"};
constexpr const char* fan_names[]{"Main cooling fan speed", "Assist cooling fan speed", "Exhaust fan speed", "Recirculation fan speed"};

// "0.4 mm", and the type if it is not the usual one.
std::string nozzle_text(const ToolState& tool)
{
    if (!tool.nozzle_diameter) return "";
    char size[24];
    std::snprintf(size, sizeof size, "%.1f mm", *tool.nozzle_diameter);
    return size + std::string(tool.nozzle_type == "high_flow" ? ", high flow" : "");
}

// The same in half the space.
std::string short_nozzle_text(const ToolState& tool)
{
    const auto text = nozzle_text(tool);
    return tool.nozzle_type == "high_flow" && text.size() > 3 ? text.substr(0, 3) + " high flow" : text;
}

// Where a toolhead is, with a color that points out a problem.
std::pair<const char*, uint32_t> place_text(const PrinterState& state, int index)
{
    const auto& tool = state.tools[index];
    using Place = ToolState::Place;
    if (tool.moving) return {"Moving...", theme().ink};
    if (tool.place == Place::lost) return {"Not in its dock", theme().caution};
    if (state.is_active_tool(index) || tool.place == Place::carriage) return {"Attached", theme().good};
    return {"In its dock", theme().subtle};
}

// The target, if the heater is on.
std::optional<int> wanted(std::optional<int> target) { return target.value_or(0) > 0 ? target : std::nullopt; }
}

// Changing the tab builds the page again.
void ControlsScreen::build()
{
    constexpr const char* tabs[]{"Temperature", "Toolheads", "Movement"};
    for (int index = 0; index < 3; ++index) {
        const auto tab = static_cast<Tab>(index);
        make_.option(root_, tabs[index], 14 + index * 128, 10, 120, 42, [this, tab] {
            tab_ = tab;
            ui_.rebuild();
        }, tab == tab_);
    }
    switch (tab_) {
    case Tab::control: build_control(); break;
    case Tab::toolheads: build_toolheads(); break;
    case Tab::movement: build_movement(); break;
    }
    notice(292);
}

// One of four panels with a dial on the left, and its value and name next to it.
lv_obj_t* ControlsScreen::build_cell(int index, const std::string& name, int high, Click on_click)
{
    const int left = 14 + index % 2 * 192;
    const int top = 60 + index / 2 * 115;
    auto* cell = on_click ? make_.tile(root_, left, top, 184, 109, std::move(on_click)) : make_.panel(root_, left, top, 184, 109);
    dials_[index] = make_.dial(cell, 8, 11, 87, 0, high);
    values_[index] = make_.text(cell, "", 103, 6, 78, theme().title, theme().ink);
    make_.fitting_text(cell, name, 103, 35, 78, theme().small, theme().subtle);
    return cell;
}

// Bed, speed, fan and light. Each panel is one large button.
void ControlsScreen::build_control()
{
    constexpr int highest[]{120, 200, 100, 100};
    for (int index = 0; index < 4; ++index) {
        const auto control = static_cast<Control>(index);
        cells_[index] = build_cell(index, short_names[index], highest[index], [this, control] {
            if (control == Control::fan) ui_.open<FanScreen>();
            else if (control == Control::light) toggle_light();
            else adjust(control);
        });
        details_[index] = make_.fitting_text(cells_[index], "", 103, 78, control == Control::light ? 78 : 58, theme().small, theme().subtle);
        // The light switches at once, and the others open something.
        if (control != Control::light) make_.text(cells_[index], LV_SYMBOL_RIGHT, 163, 78, 16, theme().small, theme().subtle);
    }
    // The light is only on or off, so its dial is just a frame.
    auto* frame = dials_[static_cast<int>(Control::light)];
    auto* cover = make_.panel(frame, 0, 0, 72, 72);
    lv_obj_set_style_radius(cover, LV_RADIUS_CIRCLE, 0);
    lv_obj_remove_flag(cover, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_center(cover);
    light_ = create_glyph(frame, Glyph::light, 0, 0, theme().disabled);
    lv_obj_center(light_);
}

// One panel for each toolhead, which opens its page.
void ControlsScreen::build_toolheads()
{
    for (int tool = 0; tool < tool_count; ++tool) {
        auto* cell = build_cell(tool, tool_title(tool), 320, [this, tool] { ui_.open<ToolScreen>(tool); });
        places_[tool] = make_.text(cell, "", 103, 59, 80, theme().small, theme().ink);
        nozzles_[tool] = make_.fitting_text(cell, "", 103, 82, 78, theme().small, theme().subtle);
    }
}

// Buttons for each axis, the distance to move, and homing.
void ControlsScreen::build_movement()
{
    constexpr const char* axes[]{"X", "Y", "Z"};
    for (int axis = 0; axis < 3; ++axis) {
        const int left = 14 + axis * 128;
        make_.text(root_, axes[axis], left, 59, 20, theme().title, theme().subtle);
        values_[axis] = make_.text(root_, "", left + 24, 63, 96, theme().body, theme().ink);
        for (const int sign : {-1, 1}) {
            auto* button = make_.button(root_, "", sign < 0 ? left : left + 64, 91, 56, 60, [this, axis, sign] { jog(axis, sign * jog_step_ / 100.); });
            auto* caption = make_.text(button, sign < 0 ? "-" : "+", 0, 0, 56, theme().large, theme().ink);
            Widgets::align_center(caption);
            lv_obj_center(caption);
        }
    }
    constexpr int steps[]{10, 100, 1000};
    constexpr const char* names[]{"0.1 mm", "1 mm", "10 mm"};
    for (int index = 0; index < 3; ++index) {
        make_.option(root_, names[index], 14 + index * 128, 163, 120, 50, [this, step = steps[index]] {
            jog_step_ = step;
            ui_.rebuild();
        }, jog_step_ == steps[index]);
    }
    make_.button(root_, "Home XY", 14, 225, 184, 58, [this] {
        dialogs_.confirm("Home XY", "Home the horizontal axes?", "Home", [this] { report(printer_.home_axes(true)); });
    });
    make_.button(root_, "Home all axes", 206, 225, 184, 58, [this] {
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
    return {};
}

// Only the values of the open tab.
void ControlsScreen::update()
{
    switch (tab_) {
    case Tab::control:
        make_.set(values_[0], reading(state_.bed, "°"));
        make_.set(values_[1], reading(state_.speed, "%"));
        make_.set(values_[2], reading(state_.fan, "%"));
        make_.set(values_[3], on_off(state_.light));
        Widgets::set_dial(dials_[0], state_.bed, wanted(state_.bed_target));
        Widgets::set_dial(dials_[1], state_.speed);
        Widgets::set_dial(dials_[2], state_.fan);
        tint_glyph(light_, state_.light == true ? theme().accent : theme().disabled);
        // What a tap is about, if the value alone does not say it.
        make_.set(details_[0], !state_.bed_target ? "" : *state_.bed_target > 0 ? "of " + reading(state_.bed_target, "°") : "Off");
        make_.set(details_[3], !state_.light ? "" : *state_.light ? "Turn off" : "Turn on");
        for (auto* cell : cells_) Widgets::enable(cell, state_.ready);
        break;
    case Tab::toolheads:
        for (int tool = 0; tool < tool_count; ++tool) {
            const auto& tool_state = state_.tools[tool];
            const auto [place, color] = place_text(state_, tool);
            make_.set(values_[tool], reading(tool_state.temperature, "°"));
            Widgets::set_dial(dials_[tool], tool_state.temperature, wanted(tool_state.target));
            make_.set(places_[tool], place);
            Widgets::set_text_color(places_[tool], color);
            make_.set(nozzles_[tool], short_nozzle_text(tool_state));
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

// Four fans with the top cover, and two without it. Each panel is one large button.
void FanScreen::build()
{
    header("Fan speed");
    fan_count_ = state_.purifier == true ? 4 : 2;
    for (int fan = 0; fan < fan_count_; ++fan) {
        auto* card = make_.tile(root_, 14 + 192 * (fan % 2), 57 + 92 * (fan / 2), 184, 86, [this, fan] { change(fan); });
        make_.fitting_text(card, fan_names[fan], 10, 4, 166, theme().small, theme().subtle);
        dials_[fan] = make_.dial(card, 10, 26, 54, 0, 100);
        values_[fan] = make_.text(card, "", 76, 39, 80, theme().title, theme().ink);
        make_.text(card, LV_SYMBOL_RIGHT, 163, 44, 16, theme().small, theme().subtle);
    }
    cover_ = fan_count_ > 2 ? make_.text(root_, "", 14, 243, 376, theme().small, theme().subtle) : nullptr;
    notice(268, 14, 0, 2);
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
    for (int fan = 0; fan < fan_count_; ++fan) {
        make_.set(values_[fan], reading(speed(fan), "%"));
        Widgets::set_dial(dials_[fan], speed(fan));
    }
    if (cover_) {
        constexpr const char* modes[]{"Idle", "Cooling the chamber", "Warming the chamber", "Keeping the chamber warm"};
        const int mode = state_.purifier_mode.value_or(-1);
        std::string text = std::string("Top cover: ") + (mode >= 0 && mode < 4 ? modes[mode] : "Connected");
        if (state_.filter_seconds) text += ", filter used " + std::to_string(*state_.filter_seconds / 3600) + " h";
        make_.set(cover_, text);
    }
}

// After the introduction of the top cover, offers to calibrate again.
bool FanScreen::leave()
{
    if (!introduced_) return true;
    introduced_ = false;
    if (state_.purifier != true || !state_.idle()) return true;
    dialogs_.ask("Vibration compensation", "The top cover changes how the printer vibrates. Calibrate again for the best print quality.",
                 "Not now", [this] { ui_.back(); }, "Calibrate now", [this] {
        ui_.open<CalibrationRunScreen>(std::vector<CalibrationTask>{CalibrationTask::vibration});
    });
    return false;
}

// Pictures of the cover and of the way to its settings.
void CoverGuideScreen::build()
{
    header("New top cover", false);
    make_.text(root_, "New top cover detected", 14, 57, 452, theme().body, theme().accent);
    ui_.picture(root_, "png/top_cover.png", 14, 82, 150, 140);
    const bool pictures = ui_.picture(root_, "png/top_cover_navi.png", 184, 82, 130, 80) != nullptr;
    ui_.picture(root_, "png/top_cover_enter.png", 330, 82, 136, 80);
    make_.text(root_, "Its fans and filter are on the control page, under Fans.", pictures ? 184 : 14, pictures ? 172 : 90,
               pictures ? 282 : 452, theme().body, theme().ink, 3);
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

// The state at the top, what is mounted below it, and then what the toolhead can do.
void ToolScreen::build()
{
    header(tool_title(tool_));
    dial_ = make_.dial(root_, 14, 57, 104, 0, 320);
    auto* degrees = make_.text(dial_, "°C", 0, 0, 104, theme().body, theme().subtle);
    Widgets::align_center(degrees);
    lv_obj_center(degrees);
    temperature_ = make_.text(root_, "", 132, 63, 258, theme().title, theme().ink);
    place_ = make_.text(root_, "", 132, 96, 258, theme().strong, theme().ink);
    notice(125, 132, 0, 2);
    const auto fact = [this](const char* name, int left, Click open) {
        auto* tile = make_.tile(root_, left, 169, 184, 46, std::move(open));
        make_.fitting_text(tile, name, 12, 4, 140, theme().small, theme().subtle);
        make_.text(tile, LV_SYMBOL_RIGHT, 162, 14, 16, theme().small, theme().subtle);
        return make_.fitting_text(tile, "", 12, 21, 146, theme().strong, theme().ink);
    };
    filament_ = fact("Filament", 14, [this] { ui_.open<ProfileScreen>(tool_); });
    nozzle_ = fact("Nozzle", 206, [this] { ui_.open<NozzleScreen>(tool_); });
    make_.button(root_, "Set temperature", 14, 223, 184, 42, [this] {
        dialogs_.number("Nozzle temperature", {state_.tools[tool_].target.value_or(0),
                                               printer_.minimum_tool_temperature(tool_), 300, 5, " °C", {5, 20, 50}},
                        [this](int value) { report(printer_.heat_tool(tool_, value)); });
    });
    move_ = make_.button(root_, "Attach", 206, 223, 184, 42, [this] { move(); });
    make_.button(root_, "Extrude", 14, 272, 184, 42, [this] { report(printer_.extrude(tool_, false)); });
    make_.button(root_, "Retract", 206, 272, 184, 42, [this] { report(printer_.extrude(tool_, true)); });
}

// Neither in its dock nor on the carriage, so only the user can tell what should happen.
bool ToolScreen::astray() const
{
    return state_.tools[tool_].place == ToolState::Place::lost && !state_.is_active_tool(tool_);
}

bool ToolScreen::attached() const
{
    return state_.is_active_tool(tool_) || state_.tools[tool_].place == ToolState::Place::carriage;
}

// Picks the toolhead up, or returns it to its dock.
void ToolScreen::move()
{
    const auto go = [this](bool pick_up) { return [this, pick_up] { report(printer_.tool_action(tool_, pick_up)); }; };
    if (astray()) {
        dialogs_.ask("Toolhead not in its dock", "Attach it to the carriage, or return it to its dock?", "Park", go(false), "Attach", go(true));
    } else if (attached()) {
        dialogs_.confirm("Park toolhead", "Return this toolhead to its dock?", "Park", go(false));
    } else {
        dialogs_.confirm("Attach toolhead", "Pick up this toolhead?", "Attach", go(true));
    }
}

// Also points out a toolhead that is neither in its dock nor on the carriage.
void ToolScreen::update()
{
    const auto& tool = state_.tools[tool_];
    make_.set(temperature_, reading(tool.temperature, "°") + (tool.target.value_or(0) > 0 ? " of " + reading(tool.target, "°") : ""));
    Widgets::set_dial(dial_, tool.temperature, wanted(tool.target));
    const auto [place, color] = place_text(state_, tool_);
    make_.set(place_, place);
    Widgets::set_text_color(place_, color);
    make_.set_caption(move_, astray() ? "Attach or park" : attached() ? "Park" : "Attach");
    const auto& slot = state_.filament[tool_];
    const bool known = !slot.material.empty() && slot.material != "NONE";
    make_.set(filament_, slot.loaded == false ? "Empty" : known ? filament_name(slot) : slot.loaded ? "Unknown" : "--");
    const auto nozzle = nozzle_text(tool);
    make_.set(nozzle_, nozzle.empty() ? "Not reported" : nozzle);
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
    make_.text(root_, tool_title(tool_), 14, 63, 376, theme().strong, theme().ink);
    static constexpr double diameters[]{0.2, 0.4, 0.6, 0.8};
    static constexpr const char* sizes[]{"0.2 mm", "0.4 mm", "0.6 mm", "0.8 mm"};
    for (int index = 0; index < 4; ++index) {
        make_.option(root_, sizes[index], 14 + 96 * index, 96, 88, 48, [this, index] {
            diameter_ = diameters[index];
            ui_.rebuild();
        }, diameter_ == diameters[index]);
    }
    const auto flow = [this](const char* title, int left, int width, bool high) {
        make_.option(root_, title, left, 156, width, 48, [this, high] {
            high_flow_ = high;
            ui_.rebuild();
        }, high_flow_ == high);
    };
    flow("Standard", 14, 184, false);
    flow("High flow", 206, 184, true);
    notice(222);
    make_.button(root_, "Save", 206, 252, 184, 56, [this] {
        dialogs_.confirm("Save nozzle settings", "Apply the selected diameter and nozzle type?", "Save",
                         [this] { report(printer_.set_nozzle(tool_, diameter_, high_flow_)); });
    }, true);
}
