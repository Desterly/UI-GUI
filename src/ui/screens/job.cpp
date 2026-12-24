// The pages from choosing filaments to the finished print.

#include "ui/screens/job.hpp"

#include "printer/job_file.hpp"
#include "ui/screens/filament.hpp"
#include "ui/screens/files.hpp"
#include "ui/screens/format.hpp"
#include "ui/screens/glyphs.hpp"
#include "ui/ui.hpp"

#include <algorithm>

namespace {
// A small square in the color of a filament.
void add_swatch(const Widgets& make, lv_obj_t* parent, int left, int top, int size, std::optional<uint32_t> color)
{
    auto* swatch = make.panel(parent, left, top, size, size);
    lv_obj_remove_flag(swatch, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(swatch, 6, 0);
    lv_obj_set_style_border_width(swatch, 1, 0);
    lv_obj_set_style_border_color(swatch, lv_color_hex(theme::border), 0);
    Widgets::set_background(swatch, color.value_or(theme::background));
}
}

// The same cards as on the filament page.
void JobFilamentScreen::build()
{
    header("Edit filament");
    cards_.build(ui_, root_, 57);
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
    auto* item = make_.button(list_, "", 0, index * 63, 447, 57, [this, slot] { choose_tool(slot); });
    add_swatch(make_, item, 10, 9, 22, wanted.color);
    make_.text(item, "Filament " + std::to_string(slot + 1) + (wanted.material.empty() ? "" : " | " + wanted.material), 42, 10, 170,
               &lv_font_montserrat_16, theme::ink);
    make_.text(item, LV_SYMBOL_RIGHT, 216, 11, 20, &lv_font_montserrat_14, theme::subtle);
    if (tool >= 0) add_swatch(make_, item, 240, 9, 22, state_.filament[tool].color);
    make_.text(item, tool < 0 ? "Unassigned" : tool_title(tool) + " | " + filament_name(state_.filament[tool]), 272, 10, 168,
               &lv_font_montserrat_16, theme::ink);
    make_.text(item, issues.empty() ? "Ready" : issues.front().text, 42, 34, 396, &lv_font_montserrat_14,
               issues.empty() ? theme::subtle : theme::amber);
}

// Lists all four toolheads, with what is loaded in them.
void MappingScreen::choose_tool(int slot)
{
    std::vector<Dialogs::Choice> choices;
    const int current = draft_->options.mapping[slot];
    for (int tool = 0; tool < tool_count; ++tool) {
        const auto issues = draft_->issues(slot, tool);
        auto title = tool_title(tool) + " | " + (!issues.empty() && issues.front().blocking ? issues.front().text : filament_name(state_.filament[tool]));
        choices.push_back({std::move(title), [this, slot, tool] { draft_->choose_tool(slot, tool); }, tool == current,
                           state_.filament[tool].color.value_or(theme::background)});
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
        make_.set(make_.value_row(list, index++, title, [this, value = &setting] {
            *value = !*value;
            ui_.rebuild();
        }), on_off(setting));
    };
    auto& options = draft_->options;
    option("Heated Bed Leveling", options.level);
    option("Time-lapse", options.timelapse);
    make_.row(list, index++, advanced_ ? "Hide advanced options" : "Advanced options", [this] {
        advanced_ = !advanced_;
        ui_.rebuild();
    });
    if (advanced_) {
        make_.set(make_.value_row(list, index++, "Dynamic Flow Calibration", [this] {
            auto& choice = draft_->options;
            choice.flow = !choice.flow;
            // Start from the toolheads that this job uses.
            choice.flow_tools.fill(false);
            for (const int slot : draft_->slots()) {
                if (choice.flow && choice.mapping[slot] >= 0) choice.flow_tools[choice.mapping[slot]] = true;
            }
            ui_.rebuild();
        }), on_off(options.flow));
        for (int tool = 0; tool < tool_count; ++tool) {
            const auto number = std::to_string(tool + 1);
            if (options.flow) option("Calibrate toolhead " + number, options.flow_tools[tool]);
            if (!state_.filament[tool].soft) {
                option("Unload toolhead " + number + " after print", options.unload[tool]);
                continue;
            }
            options.unload[tool] = false;
            make_.set(make_.value_row(list, index++, "Unload toolhead " + number + " after print", [this] {
                say("Flexible filament has to be unloaded by hand");
            }), "Off");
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

// Blocking issues stop here. Others are listed, and the user decides.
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
        dialogs_.confirm("Start print", "Print " + file_name(draft_->path()) + " with these preferences?", "Print", [this] { send(); });
        return;
    }
    std::string text;
    for (std::size_t index = 0; index < std::min<std::size_t>(issues.size(), 3); ++index) text += issues[index].text + "\n";
    if (issues.size() > 3) text += "and " + std::to_string(issues.size() - 3) + " more\n";
    dialogs_.ask("Print anyway?", text, "Go back", [] {}, "Print", [this] { send(); });
}

// Goes to the print page once the printer has accepted.
void JobOptionsScreen::send()
{
    if (printer_.start(draft_->path(), draft_->options)) ui_.restart_at<PrintScreen>();
    else report(false);
}

// The job at the top, the temperatures below it, and the controls of the job at the bottom.
void PrintScreen::build()
{
    header("Print");
    auto* card = make_.panel(root_, 14, 54, 452, 137);
    headline_ = make_.text(card, "", 12, 7, 296, &lv_font_montserrat_24, theme::ink);
    filename_ = make_.text(card, "", 12, 39, 296, &lv_font_montserrat_16, theme::subtle);
    details_ = make_.text(card, "", 12, 62, 296, &lv_font_montserrat_16, theme::ink);
    remaining_ = make_.text(card, "", 12, 85, 150, &lv_font_montserrat_16, theme::mint);
    elapsed_ = make_.text(card, "", 162, 86, 146, &lv_font_montserrat_14, theme::subtle);
    lv_obj_set_style_text_align(elapsed_, LV_TEXT_ALIGN_RIGHT, 0);
    progress_ = make_.meter(card, 12, 114, 296, 11);
    thumbnail_.build(make_, card, 320, 6, 124, 124);
    thumbnail_.show(make_, preview_.plate(1));
    auto* temperatures = make_.panel(root_, 14, 197, 452, 36);
    create_glyph(temperatures, Glyph::bed, 9, 5);
    bed_ = make_.text(temperatures, "", 38, 8, 98, &lv_font_montserrat_16, theme::ink);
    create_glyph(temperatures, Glyph::chamber, 143, 5);
    chamber_ = make_.text(temperatures, "", 172, 8, 56, &lv_font_montserrat_16, theme::ink);
    tool_ = make_.text(temperatures, "", 238, 9, 94, &lv_font_montserrat_14, theme::mint);
    nozzle_ = make_.text(temperatures, "", 334, 8, 112, &lv_font_montserrat_16, theme::ink);
    notice(236);
    primary_ = make_.button(root_, "Pause", 14, 256, 145, 52, [this] { primary_action(); }, true);
    stop_ = make_.button(root_, "Stop", 167, 256, 145, 52, [this] { stop_action(); });
    skip_ = make_.button(root_, "Skip Objects", 320, 256, 146, 52, [this] { ui_.open<ObjectsScreen>(); });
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
    if (mode() == Mode::complete) return "Job complete";
    const auto current = phase(state_);
    if (!current.empty()) return current;
    if (state_.paused()) return "Paused";
    if (state_.job == "printing") return "Printing";
    if (state_.busy) return "Starting print";
    if (state_.job == "error") return "Print error";
    if (state_.job == "cancelled") return "Print cancelled";
    return "Print status";
}

// Percent and layer, as far as they are known.
std::string PrintScreen::progress_text() const
{
    auto text = reading(state_.progress, "%");
    if (state_.layer && state_.total_layers) {
        text += " | Layer " + std::to_string(*state_.layer) + "/" + std::to_string(*state_.total_layers);
    }
    return text;
}

// Texts and buttons change with the state of the job.
void PrintScreen::update()
{
    if (preview_.update(state_.gcodes_root, state_.filename, 1, "")) thumbnail_.show(make_, preview_.plate(1));
    // The slicer's time estimate is part of the metadata.
    if (state_.active() && !state_.filename.empty() && state_.file.path != state_.filename) {
        printer_.query(Query::metadata, state_.filename);
    }
    const auto current = mode();
    make_.set(headline_, headline());
    make_.set(filename_, state_.ready ? file_name(state_.filename) : state_.fault);
    make_.set(details_, progress_text());
    const auto left = remaining_seconds(state_);
    make_.set(remaining_, left ? duration(*left) + " left" : "");
    make_.set(elapsed_, state_.elapsed ? duration(*state_.elapsed) + " elapsed" : "");
    Widgets::set_meter(progress_, state_.progress.value_or(0));
    update_temperatures();
    make_.set_caption(primary_, current == Mode::recovery ? "Recover" : current == Mode::complete ? "Reprint" :
                                state_.paused() ? "Resume" : "Pause");
    make_.set_caption(stop_, current == Mode::recovery ? "Discard" : current == Mode::complete ? "Completed" : "Stop");
    Widgets::enable(primary_, current == Mode::recovery || current == Mode::complete || state_.paused() ||
                              state_.job == "printing");
    Widgets::enable(stop_, current != Mode::none);
    Widgets::enable(skip_, current == Mode::active && !state_.objects.empty());
}

// The bed, the chamber, and the toolhead in use. The target is only shown while there is one.
void PrintScreen::update_temperatures()
{
    const auto heater = [](std::optional<int> value, std::optional<int> target) {
        return target.value_or(0) > 0 ? reading(value, "") + " / " + reading(target, "°C") : reading(value, "°C");
    };
    make_.set(bed_, heater(state_.bed, state_.bed_target));
    make_.set(chamber_, reading(state_.chamber, "°C"));
    int active = -1;
    for (int tool = 0; tool < tool_count; ++tool) {
        if (state_.is_active_tool(tool)) active = tool;
    }
    if (const int moving = state_.moving_tool(); moving >= 0) active = moving;
    make_.set(tool_, active < 0 ? "No toolhead" : tool_title(active));
    make_.set(nozzle_, active < 0 ? "" : heater(state_.tools[active].temperature, state_.tools[active].target));
}

// Pause, resume, reprint or recover.
void PrintScreen::primary_action()
{
    switch (mode()) {
    case Mode::recovery:
        dialogs_.confirm("Recover print", "Continue the saved job?", "Continue", [this] { report(printer_.print(PrintAction::recover)); });
        break;
    case Mode::complete:
        reprint();
        break;
    case Mode::active:
        if (state_.paused()) resume_print();
        else report(printer_.print(PrintAction::pause));
        break;
    case Mode::none:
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
    dialogs_.ask("Reprint", "Print " + file_name(state_.filename) + " again with the same toolheads, filament and preferences?",
                 "Change", [this] { ui_.open<FileScreen>(state_.filename); }, "Reprint", [this] {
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
    header("Skip Objects");
    map_ = make_.panel(root_, 14, 57, map_size, map_size);
    Widgets::set_background(map_, theme::surface);
    list_ = make_.scroll(root_, 57, map_size);
    lv_obj_set_x(list_, make_.x(232));
    lv_obj_set_width(list_, make_.x(234));
    notice(282, 14, 280);
    skip_ = make_.button(root_, "Skip", 322, 273, 144, 39, [this] { skip(); }, true);
    filled_ = false;
}

// What to do, or how many objects are selected.
std::string ObjectsScreen::hint() const
{
    return objects_.empty() ? "" : chosen_.empty() ? "Tap the objects to skip." : std::to_string(chosen_.size()) + " selected";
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
    Widgets::enable(skip_, !chosen_.empty() && state_.active());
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
        auto* item = make_.button(list_, "", 0, index * 44, 228, 39, [this, name = object.name] { toggle(name); });
        Widgets::enable(item, !done);
        if (chosen) lv_obj_set_style_border_color(item, lv_color_hex(theme::mint), 0);
        make_.text(item, std::to_string(index + 1) + "  " + object.name, 9, 4, 210, &lv_font_montserrat_14,
                   done ? theme::disabled : theme::ink);
        make_.text(item, done ? "Skipped" : chosen ? "Selected" : object.name == current_ ? "Printing now" : "", 9, 20, 210,
                   &lv_font_montserrat_14, chosen ? theme::mint : theme::subtle);
        ++index;
    }
    if (!index) make_.text(list_, "No object names reported.", 4, 8, 220, &lv_font_montserrat_14, theme::subtle, 2);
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
        const uint32_t color = done ? theme::disabled : chosen ? theme::mint : object.name == current_ ? theme::amber : theme::ink;
        auto* number = make_.text(area, std::to_string(index), 0, 0, 24, &lv_font_montserrat_14, color);
        lv_obj_set_style_text_align(number, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_center(number);
        auto* line = lv_line_create(map_);
        lv_obj_remove_flag(line, LV_OBJ_FLAG_CLICKABLE);
        lv_line_set_points(line, points.data(), static_cast<uint32_t>(points.size()));
        lv_obj_set_style_line_width(line, chosen ? 3 : 2, 0);
        lv_obj_set_style_line_color(line, lv_color_hex(color), 0);
    }
    if (!any) make_.text(map_, "This file does not describe where its objects are.", 12, 80, map_size - 24, &lv_font_montserrat_14,
                         theme::subtle, 3);
}

// Asks first, because a skipped object cannot be finished later.
void ObjectsScreen::skip()
{
    const auto count = chosen_.size();
    const auto what = count == 1 ? *chosen_.begin() : std::to_string(count) + " objects";
    dialogs_.warn("Skip Objects", "Stop printing " + what + "? This cannot be undone.", "Skip", [this] {
        const bool accepted = printer_.skip_objects({chosen_.begin(), chosen_.end()});
        if (accepted) chosen_.clear();
        report(accepted);
        fill();
    });
}
