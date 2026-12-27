// The pages from choosing filaments to the finished print.

#include "ui/screens/job.hpp"

#include "printer/job_file.hpp"
#include "ui/screens/controls.hpp"
#include "ui/screens/filament.hpp"
#include "ui/screens/files.hpp"
#include "ui/screens/format.hpp"
#include "ui/ui.hpp"

#include <algorithm>

// The same cards as on the filament page.
void JobFilamentScreen::build()
{
    header("Edit filament");
    cards_.build(ui_, root_, 57, 84);
    notice(238, 14, 452, 2);
    make_.button(root_, "Next", 322, 268, 144, 43, [this] { next(); }, true);
}

// Points out filament that still needs a name.
std::string JobFilamentScreen::hint() const
{
    const bool open = std::any_of(state_.filament.begin(), state_.filament.end(), needs_profile);
    return open ? "Some filament was not recognized. Tap it and choose what is loaded."
                : "Snapmaker spools are recognized by their tag. Tap any other to change it.";
}

// Follows changes to the loaded filament.
void JobFilamentScreen::update() { cards_.update(make_, state_); }

// This page can be reached from the mapping page as well. Then it only has to go back.
void JobFilamentScreen::next()
{
    if (ui_.is_open<MappingScreen>()) ui_.back();
    else ui_.open<MappingScreen>(draft_);
}

// Matches the toolheads again, because a profile may have changed in the meantime.
void MappingScreen::build()
{
    header("Filament setup");
    // The profiles can be edited between two visits to this page.
    draft_->match_tools();
    list_ = make_.scroll(root_, 57, 195);
    notice(266, 14, 158, 2);
    make_.button(root_, "Edit filament", 178, 260, 136, 43, [this] {
        if (ui_.is_open<JobFilamentScreen>()) ui_.back();
        else ui_.open<JobFilamentScreen>(draft_);
    });
    make_.button(root_, "Next", 322, 260, 144, 43, [this] { ui_.open<JobOptionsScreen>(draft_); }, true);
    shown_.clear();
}

// Says whether something needs attention.
std::string MappingScreen::hint() const
{
    return draft_->issues().empty() ? "Tap to change a toolhead." : "Check the marked filaments.";
}

// Describes the list in a short text and only builds it again when that text changes.
void MappingScreen::update()
{
    // What is loaded can change while this page is open.
    std::string version = "|";
    for (const int slot : draft_->slots()) {
        const int tool = draft_->options.mapping[slot];
        version += std::to_string(tool);
        if (tool >= 0) version += filament_name(state_.filament[tool]) + std::to_string(state_.filament[tool].color.value_or(1u << 24));
        for (const auto& issue : draft_->issues(slot, tool)) version += issue.text;
        version += "|";
    }
    if (version == shown_) return;
    shown_ = version;
    const auto scroll = lv_obj_get_scroll_y(list_);
    lv_obj_clean(list_);
    int index = 0;
    for (const int slot : draft_->slots()) add_row(index++, slot);
    lv_obj_scroll_to_y(list_, scroll, LV_ANIM_OFF);
}

// What the file wants on the left, what will print it on the right, and any problem below.
void MappingScreen::add_row(int index, int slot)
{
    const int tool = draft_->options.mapping[slot];
    const auto wanted = draft_->expected(slot);
    const auto issues = draft_->issues(slot, tool);
    auto* item = make_.tile(list_, 0, index * 63, make_.entry_width(list_), 58, [this, slot] { choose_tool(slot); });
    make_.patch(item, 10, 9, 22, 22, wanted.color.value_or(theme().page));
    make_.fitting_text(item, "Filament " + std::to_string(slot + 1) + (wanted.material.empty() ? "" : ": " + wanted.material), 42, 10, 170,
               theme().body, theme().ink);
    make_.text(item, LV_SYMBOL_RIGHT, 216, 11, 20, theme().small, theme().subtle);
    if (tool >= 0) make_.patch(item, 240, 9, 22, 22, state_.filament[tool].color.value_or(theme().page));
    make_.fitting_text(item, tool < 0 ? "Unassigned" : tool_title(tool) + ": " + filament_name(state_.filament[tool]), 272, 10, 164,
               theme().body, theme().ink);
    make_.text(item, issues.empty() ? "Ready" : issues.front().text, 42, 34, 396, theme().small,
               issues.empty() ? theme().subtle : theme().caution);
}

// Lists all four toolheads, with what is loaded in them.
void MappingScreen::choose_tool(int slot)
{
    std::vector<Dialogs::Choice> choices;
    const int current = draft_->options.mapping[slot];
    for (int tool = 0; tool < tool_count; ++tool) {
        const auto issues = draft_->issues(slot, tool);
        auto title = tool_title(tool) + ": " + (!issues.empty() && issues.front().blocking ? issues.front().text : filament_name(state_.filament[tool]));
        choices.push_back({std::move(title), [this, slot, tool] { draft_->choose_tool(slot, tool); }, tool == current,
                           state_.filament[tool].color.value_or(theme().page)});
    }
    dialogs_.choose("Toolhead for filament " + std::to_string(slot + 1), std::move(choices));
}

// Leveling and time-lapse are always visible. The rest is behind "Advanced options".
void JobOptionsScreen::build()
{
    header("Print preferences");
    auto* list = make_.scroll(root_, 56, 190);
    int index = 0;
    const auto option = [this, list, &index](const std::string& title, bool& setting) {
        make_.set_switch(make_.value_row(list, index++, title, [this, value = &setting] {
            *value = !*value;
            ui_.rebuild();
        }), setting);
    };
    auto& options = draft_->options;
    option("Heated bed leveling", options.level);
    option("Time-lapse", options.timelapse);
    make_.row(list, index++, advanced_ ? "Hide advanced options" : "Advanced options", [this] {
        advanced_ = !advanced_;
        ui_.rebuild();
    });
    if (advanced_) {
        make_.set_switch(make_.value_row(list, index++, "Dynamic flow calibration", [this] {
            auto& choice = draft_->options;
            choice.flow = !choice.flow;
            // Start from the toolheads that this job uses.
            choice.flow_tools.fill(false);
            for (const int slot : draft_->slots()) {
                if (choice.flow && choice.mapping[slot] >= 0) choice.flow_tools[choice.mapping[slot]] = true;
            }
            ui_.rebuild();
        }), options.flow);
        for (int tool = 0; tool < tool_count; ++tool) {
            const auto number = std::to_string(tool + 1);
            if (options.flow) option("Calibrate toolhead " + number, options.flow_tools[tool]);
            if (!state_.filament[tool].soft) {
                option("Unload toolhead " + number + " after print", options.unload[tool]);
                continue;
            }
            options.unload[tool] = false;
            make_.set_switch(make_.value_row(list, index++, "Unload toolhead " + number + " after print", [this] {
                say("Flexible filament has to be unloaded by hand");
            }), false);
        }
    }
    notice(262, 14, 298, 2);
    print_ = make_.button(root_, "Print", 322, 258, 144, 45, [this] { start(); }, true);
}

// Only an idle printer can start.
void JobOptionsScreen::update()
{
    draft_->update();
    Widgets::enable(print_, state_.idle() && !state_.busy);
}

// Blocking issues stop here. Others are listed, and the user decides. Without any, the print starts at once.
void JobOptionsScreen::start()
{
    const auto issues = draft_->issues();
    if (!issues.empty() && issues.front().blocking) {
        dialogs_.inform("Cannot print yet", issues.front().text);
        return;
    }
    const auto& options = draft_->options;
    if (options.flow && std::none_of(options.flow_tools.begin(), options.flow_tools.end(), [](bool on) { return on; })) {
        say("Select at least one toolhead for flow calibration");
        return;
    }
    if (issues.empty()) {
        send();
        return;
    }
    std::string text;
    for (std::size_t index = 0; index < std::min<std::size_t>(issues.size(), 3); ++index) text += issues[index].text + "\n";
    if (issues.size() > 3) text += "and " + std::to_string(issues.size() - 3) + " more\n";
    dialogs_.ask("Print anyway?", text, "Go back", [] {}, "Print anyway", [this] { send(); }, false);
}

// Goes to the print page once the printer has accepted.
void JobOptionsScreen::send()
{
    if (printer_.start(draft_->path(), draft_->options)) ui_.restart_at<PrintScreen>();
    else report(false);
}

// The progress on the left, the job next to it, and the temperatures and buttons below.
void PrintScreen::build()
{
    progress_ = make_.dial(root_, 14, 10, 144, 0, 100);
    percent_ = make_.text(progress_, "", 0, 0, 144, theme().huge, theme().ink);
    Widgets::align_center(percent_);
    lv_obj_center(percent_);
    filename_ = make_.text(root_, "", 172, 9, 122, theme().body, theme().subtle);
    status_.build(ui_, root_, 300, 9);
    time_ = make_.fitting_text(root_, "", 172, 36, 218, theme().large, theme().ink);
    headline_ = make_.text(root_, "", 172, 40, 218, theme().title, theme().ink);
    details_ = make_.text(root_, "", 172, 81, 158, theme().body, theme().subtle);
    layer_ = make_.text(root_, "", 172, 105, 158, theme().strong, theme().ink);
    thumbnail_.build(make_, root_, 336, 78, 54, 54);
    thumbnail_.show(make_, preview_.plate(1));
    notice(139, 172);
    constexpr int lefts[]{14, 157, 262};
    constexpr int widths[]{141, 103, 130};
    constexpr int highest[]{320, 120, 80};
    // The same as on the start page.
    const Click actions[]{[this] {
        if (const int tool = shown_tool(state_); tool >= 0) ui_.open<ToolScreen>(tool);
    }, [this] { heat_bed(); }, [this] { ui_.open<FanScreen>(); }};
    for (int index = 0; index < 3; ++index) {
        auto& gauge = gauges_[index];
        auto* area = make_.hot_spot(root_, lefts[index], 165, widths[index], 62, actions[index]);
        gauge.dial = make_.dial(area, 0, 3, 56, 0, highest[index]);
        gauge.value = make_.text(area, "", 62, 3, widths[index] - 62, theme().title, theme().ink);
        gauge.name = make_.fitting_text(area, "", 62, 34, widths[index] - 62, theme().body, theme().subtle);
    }
    // Only what makes sense for this job: one, two or three buttons.
    stop_ = skip_ = nullptr;
    built_for_ = mode();
    const bool active = built_for_ == Mode::active;
    const int width = active ? 138 : built_for_ == Mode::none ? 376 : 184;
    primary_ = make_.button(root_, "", 14, 240, width, 68, [this] { primary_action(); }, true);
    if (built_for_ == Mode::none) return;
    stop_ = make_.button(root_, "", 22 + width, 240, active ? 90 : 184, 68, [this] { stop_action(); });
    if (active) skip_ = make_.button(root_, "Skip objects", 258, 240, 132, 68, [this] { ui_.open<ObjectsScreen>(); });
}

// A running job comes before anything else.
PrintScreen::Mode PrintScreen::mode() const
{
    if (state_.active()) return Mode::active;
    if (state_.recovery == true) return Mode::recovery;
    return state_.job == "complete" ? Mode::complete : Mode::none;
}

// What the printer is doing, as exactly as it says.
std::string PrintScreen::headline() const
{
    if (!state_.ready) return state_.fault.empty() ? ui_.connection_text() : "Printer stopped";
    if (mode() == Mode::recovery) return "Print recovery";
    if (mode() == Mode::complete) return "Print complete";
    const auto current = phase(state_);
    if (!current.empty()) return current;
    if (state_.paused()) return "Paused";
    if (state_.job == "printing") return "Printing";
    // After a print was stopped, the printer still tidies up.
    if (state_.busy) return state_.job == "cancelled" ? "Working" : "Starting print";
    if (state_.job == "error") return "Print error";
    if (state_.job == "cancelled") return "Print cancelled";
    return "No print running";
}

// Texts and buttons change with the state of the job.
void PrintScreen::update()
{
    if (built_for_ != mode()) {
        ui_.rebuild();
        return;
    }
    if (preview_.update(state_.gcodes_root, state_.filename, 1, "")) thumbnail_.show(make_, preview_.plate(1));
    // The slicer's time estimate is part of the metadata.
    if (state_.active() && !state_.filename.empty() && state_.file.path != state_.filename) {
        printer_.query(Query::metadata, state_.filename);
    }
    const auto current = mode();
    make_.set(percent_, reading(state_.progress, "%"));
    Widgets::set_dial(progress_, state_.progress);
    make_.set(filename_, state_.ready ? file_title(state_.filename) : state_.fault);
    status_.update(ui_);
    update_times();
    update_temperatures();
    make_.set_caption(primary_, current == Mode::recovery ? "Continue print" : current == Mode::complete ? "Print again" :
                                current == Mode::none ? "Done" : state_.paused() ? "Resume" : "Pause");
    Widgets::enable(primary_, current != Mode::active || state_.paused() || state_.job == "printing");
    if (stop_) make_.set_caption(stop_, current == Mode::recovery ? "Discard" : current == Mode::complete ? "Done" : "Stop");
    if (skip_) Widgets::enable(skip_, !state_.objects.empty());
}

// The time that is left is the most interesting while the printer really prints. Otherwise it says what it is doing.
void PrintScreen::update_times()
{
    const auto left = remaining_seconds(state_);
    const auto elapsed = state_.elapsed ? duration(*state_.elapsed) + " elapsed" : "";
    const bool counting = left && mode() == Mode::active && !state_.paused() && phase(state_).empty();
    make_.set(time_, counting ? duration(*left) + " left" : "");
    make_.set(headline_, counting ? "" : headline());
    make_.set(details_, counting || !left || mode() != Mode::active ? elapsed : duration(*left) + " left");
    make_.set(layer_, state_.layer && state_.total_layers
                          ? "Layer " + std::to_string(*state_.layer) + " of " + std::to_string(*state_.total_layers) : "");
}

// The toolhead in use, the bed, and the chamber. The target is only marked while there is one.
void PrintScreen::update_temperatures()
{
    const int tool = shown_tool(state_);
    if (tool < 0) set_gauge(0, "No toolhead", {}, {});
    else set_gauge(0, tool_title(tool), state_.tools[tool].temperature, state_.tools[tool].target);
    set_gauge(1, "Bed", state_.bed, state_.bed_target);
    set_gauge(2, "Chamber", state_.chamber, {});
}

void PrintScreen::set_gauge(int index, const std::string& name, std::optional<int> value, std::optional<int> target)
{
    const auto& gauge = gauges_[index];
    make_.set(gauge.name, name);
    make_.set(gauge.value, reading(value, "°"));
    Widgets::set_dial(gauge.dial, value, target.value_or(0) > 0 ? target : std::nullopt);
}

// Pause, resume, reprint or recover. After a print that did not finish, there is only the way back.
void PrintScreen::primary_action()
{
    switch (mode()) {
    case Mode::recovery:
        dialogs_.confirm("Continue print", "Continue the saved job?", "Continue", [this] { report(printer_.print(PrintAction::recover)); });
        break;
    case Mode::complete:
        reprint();
        break;
    case Mode::active:
        if (state_.paused()) resume_print();
        else report(printer_.print(PrintAction::pause));
        break;
    case Mode::none:
        ui_.home();
        break;
    }
}

// Repeats the last print with the same options. If one of its toolheads is empty by now, the job is set up from the
// beginning.
void PrintScreen::reprint()
{
    if (state_.filename.empty()) return;
    // Without the earlier choices, or without their filament, the job is set up like a new one.
    const auto& last = state_.last_options;
    bool empty = false;
    if (last) {
        const bool told = std::find(last->used.begin(), last->used.end(), true) != last->used.end();
        for (int tool = 0; tool < tool_count; ++tool) {
            const auto end = last->mapping.begin() + tool_count;
            const bool used = told ? last->used[tool] : std::find(last->mapping.begin(), end, tool) != end;
            empty = empty || (used && state_.filament[tool].loaded == false);
        }
    }
    if (!last || empty) {
        ui_.open<FileScreen>(state_.filename);
        return;
    }
    dialogs_.ask("Print again?", "Print " + file_name(state_.filename) + " again with the same toolheads, filament and preferences?",
                 "Change", [this] { ui_.open<FileScreen>(state_.filename); }, "Print again", [this] {
        if (!state_.last_options) return;
        JobOptions options;
        options.mapping = state_.last_options->mapping;
        options.flow_tools = state_.last_options->flow_tools;
        options.unload = state_.last_options->unload;
        options.level = state_.last_options->level;
        options.flow = state_.last_options->flow;
        options.timelapse = state_.last_options->timelapse;
        report(printer_.start(state_.filename, options));
    });
}

// Stop, discard a job that could be recovered, or put a finished one away.
void PrintScreen::stop_action()
{
    switch (mode()) {
    case Mode::recovery:
        dialogs_.warn("Discard recovery", "Discard the saved recovery state?", "Discard",
                         [this] { report(printer_.print(PrintAction::discard)); });
        break;
    case Mode::complete:
        printer_.print(PrintAction::acknowledge);
        ui_.home();
        break;
    case Mode::active:
        stop_print();
        break;
    case Mode::none:
        break;
    }
}

namespace {
constexpr int map_size = 208;
// The bed is 270 mm square.
constexpr float bed_size = 270;
}

// The view of the bed on the left and the list on the right.
void ObjectsScreen::build()
{
    header("Skip objects");
    map_ = make_.panel(root_, 14, 57, map_size, map_size);
    Widgets::set_background(map_, theme().card);
    list_ = make_.scroll(root_, 57, map_size, 232, 234);
    notice(282, 14, 280);
    skip_ = make_.button(root_, "Skip", 322, 273, 144, 39, [this] { skip(); }, true);
    filled_ = false;
}

// The button says how many objects are selected.
std::string ObjectsScreen::hint() const
{
    return objects_.empty() ? "" : "Tap what should not be printed any further.";
}

// The object is not printed any more.
bool ObjectsScreen::skipped(const std::string& name) const
{
    return std::find(excluded_.begin(), excluded_.end(), name) != excluded_.end();
}

// Drops objects from the selection that are gone or already skipped.
void ObjectsScreen::update()
{
    if (!filled_ || objects_ != state_.objects || excluded_ != state_.excluded || current_ != state_.current_object) {
        filled_ = true;
        objects_ = state_.objects;
        excluded_ = state_.excluded;
        current_ = state_.current_object;
        for (auto name = chosen_.begin(); name != chosen_.end();) {
            const bool gone = skipped(*name) || std::none_of(objects_.begin(), objects_.end(),
                                                             [&](const PrintObject& object) { return object.name == *name; });
            name = gone ? chosen_.erase(name) : std::next(name);
        }
        fill();
    }
    const auto count = chosen_.size();
    make_.set_caption(skip_, count > 1 ? "Skip " + std::to_string(count) + " objects" : "Skip object");
    Widgets::enable(skip_, count > 0 && state_.active());
}

// Selects an object, or takes it out of the selection.
void ObjectsScreen::toggle(const std::string& name)
{
    if (!chosen_.erase(name)) chosen_.insert(name);
    fill();
}

// Numbers the objects in the same way as the map.
void ObjectsScreen::fill()
{
    const auto scroll = lv_obj_get_scroll_y(list_);
    lv_obj_clean(list_);
    int index = 0;
    for (const auto& object : objects_) {
        const bool done = skipped(object.name);
        const bool chosen = chosen_.count(object.name) != 0;
        auto* item = make_.tile(list_, 0, index * 48, 226, 44, [this, name = object.name] { toggle(name); }, chosen);
        Widgets::enable(item, !done);
        make_.text(item, std::to_string(index + 1) + "  " + object.name, 9, 3, 208, theme().small,
                   done ? theme().disabled : theme().ink);
        make_.text(item, done ? "Skipped" : chosen ? "Selected" : object.name == current_ ? "Printing now" : "", 9, 22, 208,
                   theme().small, chosen ? theme().accent : theme().subtle);
        ++index;
    }
    if (!index) make_.text(list_, "No object names reported.", 4, 8, 220, theme().small, theme().subtle, 2);
    lv_obj_scroll_to_y(list_, scroll, LV_ANIM_OFF);
    draw_map();
}

// Draws the outline of each object from above. Small objects get a larger area for the finger.
void ObjectsScreen::draw_map()
{
    lv_obj_clean(map_);
    outlines_.clear();
    outlines_.reserve(objects_.size());
    const float width = static_cast<float>(make_.x(map_size));
    const float height = static_cast<float>(make_.y(map_size));
    bool any = false;
    int index = 0;
    for (const auto& object : objects_) {
        ++index;
        if (object.outline.size() < 3) continue;
        any = true;
        const bool done = skipped(object.name);
        const bool chosen = chosen_.count(object.name) != 0;
        auto& points = outlines_.emplace_back();
        float left = width, right = 0, top = height, bottom = 0;
        for (const auto& point : object.outline) {
            // The front of the bed is at the bottom of the picture.
            const float px = std::clamp(point[0] / bed_size, 0.F, 1.F) * width;
            const float py = (1 - std::clamp(point[1] / bed_size, 0.F, 1.F)) * height;
            points.push_back({static_cast<lv_value_precise_t>(px), static_cast<lv_value_precise_t>(py)});
            left = std::min(left, px);
            right = std::max(right, px);
            top = std::min(top, py);
            bottom = std::max(bottom, py);
        }
        points.push_back(points.front());
        // A touch area at least as large as a fingertip.
        const float touch_width = std::max(right - left, width / 9);
        const float touch_height = std::max(bottom - top, height / 9);
        auto* area = lv_obj_create(map_);
        lv_obj_remove_style_all(area);
        lv_obj_set_pos(area, static_cast<int>((left + right - touch_width) / 2), static_cast<int>((top + bottom - touch_height) / 2));
        lv_obj_set_size(area, static_cast<int>(touch_width), static_cast<int>(touch_height));
        if (!done) Widgets::on_click(area, [this, name = object.name] { toggle(name); });
        const uint32_t color = done ? theme().disabled : chosen ? theme().accent : object.name == current_ ? theme().good : theme().ink;
        auto* number = make_.text(area, std::to_string(index), 0, 0, 24, theme().small, color);
        Widgets::align_center(number);
        lv_obj_center(number);
        auto* line = lv_line_create(map_);
        lv_obj_remove_flag(line, LV_OBJ_FLAG_CLICKABLE);
        lv_line_set_points(line, points.data(), static_cast<uint32_t>(points.size()));
        lv_obj_set_style_line_width(line, chosen ? 3 : 2, 0);
        lv_obj_set_style_line_color(line, lv_color_hex(color), 0);
    }
    if (!any) make_.text(map_, "This file does not describe where its objects are.", 12, 80, map_size - 24, theme().small,
                         theme().subtle, 3);
}

// Asks first, because a skipped object cannot be finished later.
void ObjectsScreen::skip()
{
    const auto count = chosen_.size();
    const auto what = count == 1 ? *chosen_.begin() : std::to_string(count) + " objects";
    dialogs_.warn("Skip objects", "Stop printing " + what + "? This cannot be undone.", count == 1 ? "Skip object" : "Skip objects", [this] {
        const bool accepted = printer_.skip_objects({chosen_.begin(), chosen_.end()});
        if (accepted) chosen_.clear();
        report(accepted);
        fill();
    });
}
