// Filament: what is loaded, and how to change it.

#include "ui/screens/filament.hpp"

#include "printer/filament_catalog.hpp"
#include "ui/screens/format.hpp"
#include "ui/screens/spools.hpp"
#include "ui/ui.hpp"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <memory>

namespace {
// The colors that are offered directly. Others can be mixed.
constexpr uint32_t palette[]{0xffffff, 0xf5f4eb, 0xc0c4c8, 0x7c8288, 0x3f454b, 0x111111, 0x7a4b2b, 0xe0bd82,
                             0xd63a32, 0xf08a3c, 0xf4d03f, 0x9fd356, 0x2f9e58, 0x35c4c0, 0x2f6fd0, 0x7a4fc0};

// Whether `text` ends with `suffix`.
bool ends_with(const std::string& text, const char* suffix)
{
    const std::string end = suffix;
    return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
}
}

// The same activity has a different name in every mode, so only the end of the name is compared.
std::string feeder_step(const FeederState& feeder)
{
    const auto& step = feeder.step;
    if (step.empty() || step == "none" || step == "inited") return {};
    if (step == "wait_insert") return "Insert filament";
    if (ends_with(step, "_homing")) return "Homing";
    if (ends_with(step, "_picking")) return "Picking up the toolhead";
    if (ends_with(step, "_heating")) return "Heating Nozzle";
    if (ends_with(step, "heat_finish")) return "Hot";
    if (ends_with(step, "_feeding")) return "Feeding filament";
    if (ends_with(step, "_extruding")) return "Extruding";
    if (ends_with(step, "_flushing")) return "Purging old filament";
    if (step == "unload_doing") return "Unloading";
    if (step == "preload_finish") return "Filament is ready to load";
    if (step == "load_finish") return "Loaded";
    if (step == "unload_finish") return "Unloaded";
    if (ends_with(step, "_fail")) return "Failed";
    if (ends_with(step, "_prepare")) return "Preparing";
    return {};
}

// The sensor sees filament, but the printer has no material for it.
bool needs_profile(const FilamentState& filament)
{
    return filament.loaded == true && (filament.material.empty() || filament.material == "NONE");
}

// Used by the filament page and by the setup of a print.
void FilamentCards::build(Ui& ui, lv_obj_t* parent, int top)
{
    const auto& make = ui.widgets();
    for (int tool = 0; tool < tool_count; ++tool) {
        auto& view = cards_[tool];
        auto* card = make.panel(parent, 14 + tool % 2 * 230, top + tool / 2 * 88, 222, 81);
        Widgets::on_click(card, [&ui, tool] {
            const auto& state = ui.state();
            // SpoolLink sets the profile of a spool, so that is not for editing here.
            if (state.spoolman.can_link() && state.filament[tool].spool > 0) ui.open<SpoolScreen>(state.filament[tool].spool, tool);
            else if (needs_spool(state, tool)) ui.open<SpoolsScreen>(tool);
            else ui.open<ProfileScreen>(tool);
        });
        view.swatch = make.panel(card, 10, 11, 30, 59);
        lv_obj_remove_flag(view.swatch, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_radius(view.swatch, 8, 0);
        make.text(card, tool_title(tool), 51, 9, 100, &lv_font_montserrat_14, theme::subtle);
        view.temperature = make.text(card, "", 152, 9, 60, &lv_font_montserrat_14, theme::subtle);
        lv_obj_set_style_text_align(view.temperature, LV_TEXT_ALIGN_RIGHT, 0);
        view.material = make.text(card, "", 51, 30, 160, &lv_font_montserrat_18, theme::ink);
        view.vendor = make.text(card, "", 51, 55, 160, &lv_font_montserrat_14, theme::subtle);
    }
}

// Material, brand, color and temperature of each toolhead.
void FilamentCards::update(const Widgets& make, const PrinterState& state)
{
    for (int tool = 0; tool < tool_count; ++tool) {
        const auto& slot = state.filament[tool];
        const auto& view = cards_[tool];
        const bool known = !slot.material.empty() && slot.material != "NONE";
        make.set(view.material, slot.loaded == false ? "No Filament" : known ? filament_name(slot) : slot.loaded ? "Unknown" : "--");
        const auto* spool = slot.loaded != false && slot.spool > 0 ? state.spoolman.find(slot.spool) : nullptr;
        if (needs_spool(state, tool)) {
            make.set(view.material, "Unknown tag");
            make.set(view.vendor, "Tap to link");
            Widgets::set_text_color(view.vendor, theme::amber);
        } else if (spool && spool->grams) {
            make.set(view.vendor, weight_left(*spool));
            Widgets::set_text_color(view.vendor, weight_color(*spool));
        } else {
            make.set(view.vendor, needs_profile(slot) ? "Tap to edit" : slot.loaded == false || !known || slot.vendor == "NONE" ? "" : slot.vendor);
            Widgets::set_text_color(view.vendor, needs_profile(slot) ? theme::amber : theme::subtle);
        }
        make.set(view.temperature, reading(state.tools[tool].temperature, "°C"));
        Widgets::set_background(view.swatch, slot.loaded != false && known && slot.color ? *slot.color : theme::border);
    }
}

// The weights may have changed since the last visit.
FilamentScreen::FilamentScreen(Ui& ui) : Screen(ui)
{
    if (state_.spoolman.available) printer_.query(Query::spoolman);
}

// The cards, and the way to loading and unloading.
void FilamentScreen::build()
{
    header("Filament");
    cards_.build(ui_, root_, 57);
    spoolman_ = state_.spoolman.available;
    if (spoolman_) {
        make_.button(root_, "Load", 14, 237, 145, 45, [this] { ui_.open<FeederScreen>(false); }, true);
        make_.button(root_, "Unload", 167, 237, 145, 45, [this] { ui_.open<FeederScreen>(true); });
        make_.button(root_, "Spoolman", 320, 237, 146, 45, [this] {
            if (state_.spoolman.can_link()) ui_.open<SpoolmanScreen>();
            else ui_.open<SpoolsScreen>();
        });
    } else {
        make_.button(root_, "Loading Mode", 14, 237, 220, 45, [this] { ui_.open<FeederScreen>(false); }, true);
        make_.button(root_, "Unloading Mode", 244, 237, 222, 45, [this] { ui_.open<FeederScreen>(true); });
    }
    notice(292);
}

// The button follows Moonraker, which can be set up while the page is open.
void FilamentScreen::update()
{
    if (spoolman_ != state_.spoolman.available) {
        ui_.rebuild();
        return;
    }
    cards_.update(make_, state_);
}

// Starts with the current profile, or with plain PLA if there is none.
ProfileScreen::ProfileScreen(Ui& ui, int tool) : Screen(ui), tool_(tool)
{
    const auto& slot = state_.filament[tool];
    const bool known = !slot.material.empty() && slot.material != "NONE";
    profile_ = {slot.vendor, slot.material, slot.subtype, slot.color.value_or(0xffffff)};
    if (!known) profile_ = {"Generic", "PLA", "PLA", slot.color.value_or(0xffffff)};
}

// Brand, type and variant at the top, and colors below.
void ProfileScreen::build()
{
    header("Filament Details");
    const auto field = [this](const char* title, const std::string& value, int left, Click choose) {
        make_.text(root_, title, left + 3, 56, 140, &lv_font_montserrat_14, theme::subtle);
        make_.button(root_, value, left, 75, 144, 41, std::move(choose));
    };
    const auto none = [](const std::string& text) { return text.empty() || text == "NONE"; };
    const bool plain = none(profile_.subtype) || profile_.subtype == profile_.material;
    field("Brand", none(profile_.vendor) ? "--" : profile_.vendor, 14, [this] { choose_vendor(); });
    field("Type", profile_.material, 168, [this] { choose_material(); });
    field("Variant", plain ? "Standard" : profile_.subtype, 322, [this] { choose_subtype(); });
    make_.text(root_, tool_title(tool_), 17, 125, 150, &lv_font_montserrat_14, theme::subtle);
    for (int index = 0; index < static_cast<int>(std::size(palette)); ++index) {
        const uint32_t color = palette[index];
        const bool chosen = profile_.color == color;
        auto* swatch = make_.button(root_, chosen ? LV_SYMBOL_OK : "", 14 + 57 * (index % 8), 145 + index / 8 * 44, 53, 39, [this, color] {
            profile_.color = color;
            ui_.rebuild();
        });
        Widgets::set_background(swatch, color);
        const bool bright = (color >> 16 & 255) * 299 + (color >> 8 & 255) * 587 + (color & 255) * 114 >= 145000;
        Widgets::set_text_color(swatch, bright ? theme::background : theme::ink);
    }
    notice(238, 14, 452, 1);
    auto* sample = make_.panel(root_, 14, 265, 43, 43);
    Widgets::set_background(sample, profile_.color);
    make_.button(root_, "Other color", 67, 265, 180, 43, [this] {
        ui_.open<ColorScreen>(profile_.color, [this](uint32_t color) { profile_.color = color; });
    });
    make_.button(root_, "Save", 264, 265, 202, 43, [this] { save(); }, true);
}

// Each material has other variants, so the variant starts over.
void ProfileScreen::set_material(const std::string& material)
{
    profile_.material = material;
    const auto subtypes = filament_subtypes(profile_.vendor, material);
    profile_.subtype = subtypes.empty() || subtypes.front().empty() ? material : subtypes.front();
}

// Keeps the material if the new brand has it too.
void ProfileScreen::choose_vendor()
{
    std::vector<Dialogs::Choice> choices;
    for (const auto& vendor : filament_vendors()) {
        choices.push_back({vendor, [this, vendor] {
            profile_.vendor = vendor;
            const auto materials = filament_materials(vendor);
            const bool sold = std::find(materials.begin(), materials.end(), profile_.material) != materials.end();
            set_material(sold ? profile_.material : materials.front());
            ui_.rebuild();
        }, vendor == profile_.vendor});
    }
    dialogs_.choose("Brand", std::move(choices));
}

// Offers what the brand makes.
void ProfileScreen::choose_material()
{
    // A brand that is not in the catalog came from another program. Offer the plain materials then.
    auto materials = filament_materials(profile_.vendor);
    const bool foreign = materials.empty();
    if (foreign) materials = filament_materials("Generic");
    std::vector<Dialogs::Choice> choices;
    for (const auto& material : materials) {
        choices.push_back({material, [this, material, foreign] {
            if (foreign) profile_.vendor = "Generic";
            set_material(material);
            ui_.rebuild();
        }, material == profile_.material});
    }
    dialogs_.choose("Type", std::move(choices));
}

// Many materials have only one variant.
void ProfileScreen::choose_subtype()
{
    const auto subtypes = filament_subtypes(profile_.vendor, profile_.material);
    if (subtypes.empty()) {
        say("There are no variants of this filament");
        return;
    }
    std::vector<Dialogs::Choice> choices;
    for (const auto& subtype : subtypes) {
        const auto value = subtype.empty() ? profile_.material : subtype;
        choices.push_back({subtype.empty() ? "Standard" : subtype, [this, value] {
            profile_.subtype = value;
            ui_.rebuild();
        }, value == profile_.subtype});
    }
    dialogs_.choose("Variant", std::move(choices));
}

// Warns when the filament could clog the installed nozzle.
void ProfileScreen::save()
{
    const auto store = [this] { report(printer_.filament_profile(tool_, profile_)); };
    const auto& nozzle = state_.tools[tool_].nozzle_diameter;
    if (nozzle && *nozzle < .3 && !fits_fine_nozzle(profile_.material, profile_.subtype)) {
        dialogs_.confirm("Nozzle too fine", profile_.material + " can clog the 0.2 mm nozzle of this toolhead. Save anyway?", "Save", store);
    } else {
        store();
    }
}

// Tagged spools describe themselves.
std::string ProfileScreen::hint() const
{
    return state_.filament[tool_].official ? "This spool was read from its tag and cannot be edited." : "";
}

// One slider for each color channel, and a large sample.
void ColorScreen::build()
{
    header("Color", false);
    sample_ = make_.panel(root_, 14, 62, 110, 150);
    code_ = make_.text(root_, "", 14, 222, 110, &lv_font_montserrat_16, theme::ink);
    lv_obj_set_style_text_align(code_, LV_TEXT_ALIGN_CENTER, 0);
    constexpr const char* names[]{"Red", "Green", "Blue"};
    for (int channel = 0; channel < 3; ++channel) {
        const int shift = 16 - 8 * channel;
        const int top = 64 + channel * 58;
        make_.text(root_, names[channel], 146, top, 200, &lv_font_montserrat_14, theme::subtle);
        make_.slider(root_, 154, top + 28, 296, 0, 255, static_cast<int>(color_ >> shift & 255), [this, shift](int value) {
            color_ = (color_ & ~(255u << shift)) | static_cast<uint32_t>(value) << shift;
            show();
        });
    }
    make_.button(root_, "Use this color", 264, 265, 202, 43, [this] {
        apply_(color_);
        ui_.back();
    }, true);
    show();
}

// Updates the sample and its code.
void ColorScreen::show()
{
    Widgets::set_background(sample_, color_);
    char code[10];
    std::snprintf(code, sizeof code, "#%06X", static_cast<unsigned>(color_));
    make_.set(code_, code);
}

// A button for each toolhead. Several can be chosen.
void FeederScreen::build()
{
    header(unload_ ? "Unloading Mode" : "Loading Mode");
    make_.text(root_, unload_ ? "Select the toolheads to unload." : "Insert the filament, then select the toolheads to load.",
               14, 56, 452, &lv_font_montserrat_14, theme::subtle);
    for (int tool = 0; tool < tool_count; ++tool) {
        auto* item = make_.button(root_, "", 14 + tool % 2 * 230, 80 + tool / 2 * 75, 222, 68, [this, tool] {
            chosen_[tool] = !chosen_[tool];
            ui_.rebuild();
        });
        if (chosen_[tool]) lv_obj_set_style_border_color(item, lv_color_hex(theme::mint), 0);
        make_.text(item, tool_title(tool), 12, 10, 170, &lv_font_montserrat_16, theme::ink);
        details_[tool] = make_.text(item, "", 12, 35, 200, &lv_font_montserrat_14, theme::subtle);
        if (chosen_[tool]) make_.text(item, LV_SYMBOL_OK, 192, 11, 24, &lv_font_montserrat_16, theme::mint);
    }
    if (!unload_) {
        make_.button(root_, "Manual Loading", 14, 236, 223, 45, [this] {
            const auto tools = chosen_tools();
            ui_.open<ManualLoadScreen>(tools.empty() ? 0 : tools.front());
        });
    }
    start_ = make_.button(root_, unload_ ? "Unload" : "Load", 245, 236, 221, 45, [this] { start(); }, true);
    notice(291);
}

// In the order in which they will be worked on.
std::vector<int> FeederScreen::chosen_tools() const
{
    std::vector<int> tools;
    for (int tool = 0; tool < tool_count; ++tool) {
        if (chosen_[tool]) tools.push_back(tool);
    }
    return tools;
}

// Asks before anything heats up or moves.
void FeederScreen::start()
{
    auto tools = chosen_tools();
    const bool soft = unload_ && std::any_of(tools.begin(), tools.end(), [this](int tool) { return state_.filament[tool].soft; });
    dialogs_.confirm(unload_ ? "Unload filament" : "Load filament",
                     soft ? "Flexible filament has to be pulled out by hand. The printer tells you when. Start?"
                          : "The nozzles heat up and the toolheads move. Is the printer clear?", unload_ ? "Unload" : "Load", [this, tools] {
        if (printer_.feeder(tools, unload_)) ui_.open<FeedingScreen>();
        else report(false);
    });
}

// Moves on to the progress page when loading was started, even if that happened elsewhere.
void FeederScreen::update()
{
    if (state_.feeding.active() && state_.feeding.unload == unload_) {
        ui_.open<FeedingScreen>();
        return;
    }
    for (int tool = 0; tool < tool_count; ++tool) {
        const auto& feeder = state_.feeders[tool];
        const auto step = feeder_step(feeder);
        make_.set(details_[tool], feeder.present != true ? "No feeder detected" :
                                  !unload_ && feeder.automatic == false ? "Automatic loading is off" :
                                  filament_name(state_.filament[tool]) + (step.empty() ? "" : " | " + step));
    }
    Widgets::enable(start_, state_.can_handle_filament() && !state_.busy && !chosen_tools().empty());
}

// One line for each toolhead, and room for a picture and advice.
void FeedingScreen::build()
{
    header(state_.feeding.unload ? "Unloading" : "Loading");
    headline_ = make_.text(root_, "", 14, 58, 410, &lv_font_montserrat_24, theme::ink);
    int row = 0;
    steps_ = {};
    for (const int tool : state_.feeding.tools) {
        make_.text(root_, tool_title(tool), 14, 97 + row * 23, 130, &lv_font_montserrat_16, theme::subtle);
        steps_[row] = make_.text(root_, "", 150, 97 + row * 23, 316, &lv_font_montserrat_16, theme::ink);
        ++row;
    }
    picture_ = ui_.picture(root_, "gif/pull_filament.gif", 262, 95, 204, 96);
    advice_ = make_.text(root_, "", 14, 195, 452, &lv_font_montserrat_16, theme::amber, 3);
    stop_ = make_.button(root_, "Stop", 14, 263, 221, 43, [this] { report(printer_.cancel_feeder()); });
    primary_ = make_.button(root_, "", 245, 263, 221, 43, [this] { primary_action(); }, true);
}

// What the user should do now, or what went wrong.
std::string FeedingScreen::advice() const
{
    const auto& job = state_.feeding;
    using State = FeedingJob::State;
    switch (job.state) {
    case State::waiting_for_hand:
        return "Tap Continue and pull the filament gently out of toolhead " + std::to_string(job.tool() + 1) +
               " while the extruder turns back.";
    case State::stopping: return "Stopping after the current step...";
    case State::finished: return job.unload ? "Wind the filament back onto its spool." : "";
    case State::failed: return job.error;
    default: return {};
    }
}

// Follows the job from the first toolhead to the result.
void FeedingScreen::update()
{
    using State = FeedingJob::State;
    const auto& job = state_.feeding;
    if (job.state == State::none) {
        ui_.back();
        return;
    }
    const bool waiting = job.state == State::waiting_for_hand;
    make_.set(headline_, waiting ? "Your help is needed" :
                         job.active() ? (job.unload ? "Unloading filament" : "Loading filament") :
                         job.state == State::finished ? (job.unload ? "Filament unloaded" : "Filament loaded") :
                         job.state == State::stopped ? "Stopped" : job.unload ? "Unloading failed" : "Loading failed");
    for (std::size_t row = 0; row < job.tools.size(); ++row) {
        const bool current = row == job.current;
        const auto step = feeder_step(state_.feeders[job.tools[row]]);
        make_.set(steps_[row], row < job.current ? "Done" : !current ? "Waiting" : waiting ? "Hot" :
                               job.state == State::failed ? "Failed" : job.state == State::stopped ? "Stopped" :
                               step.empty() ? "Working" : step);
        Widgets::set_text_color(steps_[row], row < job.current ? theme::mint : current ? theme::ink : theme::disabled);
    }
    make_.set(advice_, advice());
    if (picture_) Widgets::show(picture_, waiting);
    Widgets::show(stop_, job.active());
    Widgets::enable(stop_, job.state != State::stopping);
    Widgets::show(primary_, waiting || !job.active());
    make_.set_caption(primary_, waiting ? "Continue" : job.state == State::finished ? "Done" : "Retry");
}

// Continue, done or retry, depending on how things went.
void FeedingScreen::primary_action()
{
    const auto job = state_.feeding;
    if (job.state == FeedingJob::State::waiting_for_hand) {
        report(printer_.continue_feeder());
    } else if (job.state == FeedingJob::State::finished) {
        ui_.back();
    } else {
        // Only what is still to be done.
        const auto next = job.tools.begin() + static_cast<std::ptrdiff_t>(std::min(job.current, job.tools.size()));
        if (printer_.feeder({next, job.tools.end()}, job.unload)) ui_.rebuild();
        else dialogs_.inform("Cannot retry yet", printer_.refusal().empty() ? "Wait until the printer is idle." : printer_.refusal());
    }
}

// Leaving means stopping, so it asks first.
bool FeedingScreen::leave()
{
    if (state_.feeding.active()) {
        dialogs_.confirm(state_.feeding.unload ? "Stop unloading?" : "Stop loading?", "The printer finishes the current step first.", "Stop",
                         [this] { printer_.cancel_feeder(); }, "Keep going");
        return false;
    }
    printer_.dismiss_feeder();
    return true;
}

// The printer is in the middle of loading by hand.
bool ManualLoadScreen::started() const
{
    const auto& step = state_.feeders[tool_].step;
    return state_.machine_state == MachineState::manual_loading ||
           (step.rfind("manual_sta_", 0) == 0 && step != "manual_sta_finish" && step != "manual_sta_fail");
}

// Translates the feeder's current step into text and buttons.
ManualLoadScreen::Stage ManualLoadScreen::stage() const
{
    const auto& feeder = state_.feeders[tool_];
    const std::string prefix = "manual_sta_";
    const auto step = feeder.step.rfind(prefix, 0) == 0 ? feeder.step.substr(prefix.size()) : std::string();
    if (step == "prepare_finish") {
        return {"Insert the filament", "Push the filament through the feeder until the gears in the toolhead grip it. Then extrude.",
                "Extrude", ManualFeed::extrude};
    }
    if (step == "extrude_finish") {
        return {"Does filament come out?", "If not, push it in again and extrude once more. If it does, purge the old color.",
                "Purge", ManualFeed::flush, "Extrude again", ManualFeed::extrude};
    }
    if (step == "flush_finish") {
        return {"Is the color clean?", "Purge again until only the new filament comes out.",
                "Finish", ManualFeed::finish, "Purge again", ManualFeed::flush};
    }
    if (step == "prepare_fail") return {"Preparing failed", state_.message, "Retry", ManualFeed::prepare};
    if (step == "extrude_fail") return {"Extruding failed", state_.message, "Retry", ManualFeed::extrude};
    if (step == "flush_fail") return {"Purging failed", state_.message, "Retry", ManualFeed::flush};
    if (state_.busy || (started() && !step.empty())) {
        const auto doing = feeder_step(feeder);
        return {doing.empty() ? "Working" : doing, "Keep your hands away from the toolhead.", "", ManualFeed::prepare, "",
                ManualFeed::prepare, true};
    }
    if (step == "finish") return {"Loaded", "The filament is loaded. Set its profile if it changed.", "", ManualFeed::prepare};
    return {"Load by hand", "The printer picks up the toolhead and heats the nozzle. Then you push the filament in.",
            "Prepare", ManualFeed::prepare};
}

// The toolhead at the top, instructions in the middle, buttons below.
void ManualLoadScreen::build()
{
    header("Manual Loading");
    for (int tool = 0; tool < tool_count; ++tool) {
        tools_[tool] = make_.button(root_, tool_title(tool), 14 + 115 * tool, 56, 107, 38, [this, tool] {
            tool_ = tool;
            ui_.rebuild();
        }, tool_ == tool);
    }
    title_ = make_.text(root_, "", 14, 110, 410, &lv_font_montserrat_24, theme::ink);
    text_ = make_.text(root_, "", 14, 148, 452, &lv_font_montserrat_16, theme::subtle, 3);
    secondary_ = make_.button(root_, "", 14, 218, 221, 43, [this] { run(stage().secondary_action); });
    primary_ = make_.button(root_, "", 245, 218, 221, 43, [this] { run(stage().primary_action); }, true);
    notice(274, 14, 452, 2);
}

// Sends one stage to the printer.
void ManualLoadScreen::run(ManualFeed action)
{
    report(printer_.feed(tool_, action));
}

// Closes the page once loading has been called off.
void ManualLoadScreen::update()
{
    if (leaving_ && !started() && !state_.busy) {
        ui_.back();
        return;
    }
    const auto now = stage();
    make_.set(title_, now.title);
    make_.set(text_, now.text);
    Widgets::show(primary_, !now.primary.empty());
    Widgets::show(secondary_, !now.secondary.empty());
    make_.set_caption(primary_, now.primary);
    make_.set_caption(secondary_, now.secondary);
    // The firmware ties a started load to its toolhead.
    for (auto* tool : tools_) Widgets::enable(tool, !started() && !state_.busy);
}

// The printer has to end the mode before the page can close.
bool ManualLoadScreen::leave()
{
    if (!started()) return true;
    if (state_.busy) {
        say("Wait for the current step to end");
        return false;
    }
    dialogs_.confirm("Stop loading?", "The nozzle cools down and the toolhead is released.", "Stop", [this] {
        leaving_ = printer_.feed(tool_, ManualFeed::cancel);
        report(leaving_);
    }, "Keep going");
    return false;
}

// One line for each feeder.
void FeederServiceScreen::build()
{
    header("Filament Feeder");
    for (int tool = 0; tool < tool_count; ++tool) {
        auto* card = make_.panel(root_, 14, 56 + tool * 53, 452, 48);
        make_.text(card, tool_title(tool), 12, 5, 120, &lv_font_montserrat_16, theme::ink);
        status_[tool] = make_.text(card, "", 12, 26, 170, &lv_font_montserrat_14, theme::subtle);
        automatic_[tool] = make_.button(card, "", 186, 6, 148, 36, [this, tool] {
            const auto on = state_.feeders[tool].automatic;
            report(on && printer_.auto_loading(tool, !*on));
        });
        release_[tool] = make_.button(card, "Release", 342, 6, 102, 36, [this, tool] {
            dialogs_.confirm("Release the feeder?", "Its drive returns to the neutral position. Use this when support asks for it.", "Release",
                             [this, tool] { report(printer_.release_feeder(tool)); });
        });
    }
    notice(278, 14, 452, 2);
}

// Shows what each feeder is doing, or its error.
void FeederServiceScreen::update()
{
    for (int tool = 0; tool < tool_count; ++tool) {
        const auto& feeder = state_.feeders[tool];
        const bool present = feeder.present == true;
        const auto step = feeder_step(feeder);
        const bool faulty = !feeder.error.empty() && feeder.error != "ok";
        make_.set(status_[tool], !present ? "No feeder detected" : faulty ? "Error: " + feeder.error : step.empty() ? "Ready" : step);
        make_.set_caption(automatic_[tool], "Automatic: " + on_off(feeder.automatic));
        Widgets::enable(automatic_[tool], present && state_.idle());
        Widgets::enable(release_[tool], present && state_.idle() && !state_.busy);
    }
}
