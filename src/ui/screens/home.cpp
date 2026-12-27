// The start page.

#include "ui/screens/home.hpp"

#include "ui/screens/controls.hpp"
#include "ui/screens/device.hpp"
#include "ui/screens/filament.hpp"
#include "ui/screens/files.hpp"
#include "ui/screens/format.hpp"
#include "ui/screens/job.hpp"
#include "ui/screens/spools.hpp"
#include "ui/ui.hpp"

#include <algorithm>
#include <utility>

namespace {
// There is something to see on the print page.
bool has_job(const PrinterState& state)
{
    return state.active() || state.job == "complete" || state.recovery == true;
}
}

// Creates the page from top to bottom.
void HomeScreen::build()
{
    headline_ = make_.text(root_, "", 14, 11, 222, theme().title, theme().ink);
    status_.build(ui_, root_, 242, 13);
    auto* bell = make_.panel(root_, 344, 4, 48, 42);
    lv_obj_set_style_bg_opa(bell, LV_OPA_TRANSP, 0);
    create_glyph(bell, Glyph::bell, make_.x(10), make_.y(9), theme().ink);
    Widgets::on_click(bell, [this] { ui_.open<MessagesScreen>(); });
    auto* badge = make_.panel(bell, 26, 1, 20, 20);
    lv_obj_remove_flag(badge, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
    Widgets::set_background(badge, theme().accent);
    messages_ = make_.text(badge, "", 0, 0, 20, theme().small, theme().on_accent);
    Widgets::align_center(messages_);
    // The highest temperatures that the printer can reach, and a little more.
    constexpr int highest[]{120, 320, 80};
    // Each one leads to what changes its temperature. For the chamber, that is the fans.
    const Click actions[]{[this] { heat_bed(); }, [this] { ui_.open<ToolScreen>(std::max(shown_tool(state_), 0)); },
                          [this] { ui_.open<FanScreen>(); }};
    for (int index = 0; index < 3; ++index) build_gauge(index, highest[index], actions[index]);
    for (int index = 0; index < tool_count; ++index) build_filament(index);
    action_ = make_.button(root_, "Choose a file", 14, 250, 376, 58, [this] {
        if (broken()) report(printer_.restart_klipper());
        else if (has_job(state_)) ui_.open<PrintScreen>();
        else ui_.restart_at<FilesScreen>();
    }, true);
}

void HomeScreen::build_gauge(int index, int high, Click action)
{
    auto& gauge = gauges_[index];
    auto* area = make_.hot_spot(root_, 14 + 128 * index, 47, 120, 141, std::move(action));
    gauge.dial = make_.dial(area, 2, 0, 116, 0, high);
    gauge.value = make_.fitting_text(gauge.dial, "", 0, 0, 78, theme().large, theme().ink);
    Widgets::align_center(gauge.value);
    lv_obj_center(gauge.value);
    gauge.name = make_.fitting_text(area, "", 0, 117, 120, theme().body, theme().subtle);
    Widgets::align_center(gauge.name);
}

// One of the four filament cards, with stripes for spools that have several colors.
void HomeScreen::build_filament(int index)
{
    auto& slot = slots_[index];
    auto* card = make_.tile(root_, 14 + 96 * index, 192, 88, 46, [this] { ui_.restart_at<FilamentScreen>(); });
    auto* swatch = make_.patch(card, 5, 6, 9, 34, theme().track);
    lv_obj_set_style_clip_corner(swatch, true, 0);
    for (auto*& band : slot.bands) {
        band = make_.panel(swatch, -1, -1, 9, 34);
        lv_obj_remove_flag(band, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_radius(band, 0, 0);
    }
    slot.material = make_.fitting_text(card, "", 18, 4, 70, theme().small, theme().ink);
    slot.detail = make_.fitting_text(card, "", 18, 23, 70, theme().small, theme().subtle);
}

// Goes to the print page while there is a job.
void HomeScreen::update()
{
    if (state_.active()) {
        // It was started from this screen or from elsewhere.
        ui_.open<PrintScreen>();
        return;
    }
    // From then on the printer says when the list has changed.
    if (state_.ready && !asked_) printer_.query(Query::messages);
    asked_ = state_.ready;
    make_.set(headline_, headline());
    status_.update(ui_);
    const auto count = state_.messages.size();
    make_.set(messages_, count > 9 ? "9+" : std::to_string(count));
    Widgets::show(lv_obj_get_parent(messages_), count > 0);
    set_gauge(0, "Bed", state_.bed, state_.bed_target);
    // The first one stands for all while none is in use.
    const int tool = std::max(shown_tool(state_), 0);
    set_gauge(1, tool_title(tool), state_.tools[tool].temperature, state_.tools[tool].target);
    set_gauge(2, "Chamber", state_.chamber, {});
    make_.set_caption(action_, broken() ? "Restart Klipper" : state_.recovery == true ? "Continue print" :
                               has_job(state_) ? "Details" : "Choose a file");
    Widgets::enable(action_, state_.ready || broken());
    for (int index = 0; index < tool_count; ++index) update_slot(index);
}

void HomeScreen::set_gauge(int index, const std::string& name, std::optional<int> value, std::optional<int> target)
{
    const auto& gauge = gauges_[index];
    make_.set(gauge.name, name);
    make_.set(gauge.value, reading(value, "°"));
    Widgets::set_dial(gauge.dial, value, target.value_or(0) > 0 ? target : std::nullopt);
}

// The most important thing to know right now.
std::string HomeScreen::headline() const
{
    if (!state_.ready) return state_.fault.empty() ? ui_.connection_text() : "Printer stopped";
    if (state_.job == "complete") return "Print complete";
    if (state_.job == "error") return "Print error";
    if (state_.job == "cancelled") return "Print cancelled";
    return "Ready to print";
}

// Material and color of one toolhead, and what is left on the spool or its brand. Colors only appear for filament that
// is really loaded.
void HomeScreen::update_slot(int index)
{
    const auto& filament = state_.filament[index];
    const auto& slot = slots_[index];
    const auto present = filament.loaded ? filament.loaded : state_.tools[index].filament;
    const bool empty = present == false;
    const bool named = !filament.material.empty() && filament.material != "NONE";
    make_.set(slot.material, empty ? "Empty" : named ? filament_name(filament) : present ? "Unknown" : "--");

    const auto* spool = !empty && filament.spool > 0 ? state_.spoolman.find(filament.spool) : nullptr;
    const bool weighed = spool && spool->grams;
    make_.set(slot.detail, weighed ? weight(*spool) : empty || !named || filament.vendor == "NONE" ? "" : filament.vendor);
    Widgets::set_text_color(slot.detail, weighed ? weight_color(*spool) : theme().subtle);

    const bool colored = named && !empty;
    const bool striped = colored && filament.band_count > 0;
    const int count = striped ? static_cast<int>(filament.band_count) : 1;
    const int height = make_.y(34);
    for (int band = 0; band < static_cast<int>(slot.bands.size()); ++band) {
        auto* stripe = slot.bands[band];
        Widgets::show(stripe, band < count);
        if (band >= count) continue;
        lv_obj_set_y(stripe, height * band / count - 1);
        lv_obj_set_height(stripe, height * (band + 1) / count - height * band / count);
        Widgets::set_background(stripe, striped ? filament.bands[band] : colored ? filament.color.value_or(theme().track) : theme().track);
    }
}
