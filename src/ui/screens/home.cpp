// The start page.

#include "ui/screens/home.hpp"

#include "ui/screens/controls.hpp"
#include "ui/screens/device.hpp"
#include "ui/screens/filament.hpp"
#include "ui/screens/files.hpp"
#include "ui/screens/format.hpp"
#include "ui/screens/glyphs.hpp"
#include "ui/screens/job.hpp"
#include "ui/screens/settings.hpp"
#include "ui/ui.hpp"

namespace {
// Dark or light text, whichever is easier to read on this color.
uint32_t readable_ink(uint32_t color)
{
    const auto red = (color >> 16) & 255;
    const auto green = (color >> 8) & 255;
    const auto blue = color & 255;
    return red * 299 + green * 587 + blue * 114 >= 145000 ? theme::background : theme::ink;
}

// Puts an indicator into words.
const char* signal_text(Signal signal, const char* on, const char* off)
{
    return signal == Signal::on ? on : signal == Signal::off ? off : "Waiting for status";
}

// Klipper knows about recordings itself. Only the camera service knows whether somebody is watching.
Signal camera_signal(const PrinterState& state, const Indicators& signals)
{
    return state.recording == true ? Signal::on : signals.camera;
}

// There is something to see on the print page.
bool has_job(const PrinterState& state)
{
    return state.active() || state.job == "complete" || state.recovery == true;
}
}

// Creates the page from top to bottom.
void HomeScreen::build()
{
    was_active_ = state_.active();
    name_ = make_.text(root_, "U1", 16, 14, 40, &lv_font_montserrat_24, theme::ink);
    stop_button(12, 12);
    build_toolbar();
    make_.text(root_, "FILAMENT", 16, 65, 160, &lv_font_montserrat_14, theme::subtle);
    for (int index = 0; index < tool_count; ++index) build_filament(index);
    build_job();
    make_.button(root_, "Control", 14, 263, 147, 43, [this] { ui_.open<ControlsScreen>(); }, true);
    make_.button(root_, "Settings", 169, 263, 143, 43, [this] { ui_.open<SettingsScreen>(); });
    make_.button(root_, "Assistant", 320, 263, 146, 43, [this] { ui_.open<MessagesScreen>(); });
}

// Temperatures and connections. A tap shows them in detail.
void HomeScreen::build_toolbar()
{
    auto* toolbar = make_.button(root_, "", 62, 8, 404, 45, [this] { show_printer_status(ui_); });
    const auto icon = [toolbar](Glyph glyph, int left) { return create_glyph(toolbar, glyph, left, 10); };
    icon(Glyph::bed, 13);
    bed_ = make_.text(toolbar, "", 45, 13, 62, &lv_font_montserrat_16, theme::ink);
    icon(Glyph::chamber, 118);
    chamber_ = make_.text(toolbar, "", 149, 13, 62, &lv_font_montserrat_16, theme::ink);
    connections_ = {icon(Glyph::camera, 239), icon(Glyph::cloud, 296), icon(Glyph::wifi, 353)};
}

// One of the four filament cards, with stripes for spools that have several colors.
void HomeScreen::build_filament(int index)
{
    auto& slot = slots_[index];
    auto* card = make_.panel(root_, 14 + 115 * index, 87, 107, 65);
    Widgets::on_click(card, [this] { ui_.open<FilamentScreen>(); });
    slot.material = make_.text(card, "", 46, 25, 57, &lv_font_montserrat_14, theme::ink);
    auto* swatch = make_.panel(card, 9, 14, 29, 37);
    lv_obj_remove_flag(swatch, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(swatch, 8, 0);
    lv_obj_set_style_clip_corner(swatch, true, 0);
    for (auto*& band : slot.bands) {
        band = make_.panel(swatch, 0, 0, 29, 37);
        lv_obj_remove_flag(band, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_radius(band, 0, 0);
    }
    slot.number = make_.text(swatch, std::to_string(index + 1), 0, 0, 25, &lv_font_montserrat_16, theme::ink);
    lv_obj_set_style_text_align(slot.number, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(slot.number);
}

// The card with the current job, or a button to start one.
void HomeScreen::build_job()
{
    auto* card = make_.panel(root_, 14, 164, 452, 87);
    Widgets::on_click(card, [this] {
        if (has_job(state_)) ui_.open<PrintScreen>();
    });
    headline_ = make_.text(card, "", 14, 10, 240, &lv_font_montserrat_24, theme::ink);
    subtitle_ = make_.text(card, "", 14, 44, 240, &lv_font_montserrat_14, theme::subtle);
    action_ = make_.button(card, "Start", 324, 20, 113, 41, [this] {
        if (has_job(state_)) ui_.open<PrintScreen>();
        else ui_.open<FilesScreen>();
    }, true);
    pause_ = make_.button(card, "Pause", 262, 20, 87, 41, [this] {
        if (state_.paused()) resume_print();
        else report(printer_.print(PrintAction::pause));
    }, true);
    stop_ = make_.button(card, "Stop", 355, 20, 82, 41, [this] { stop_print(); });
    meter_ = make_.meter(card, 14, 72, 424, 4);
}

// Goes to the print page as soon as a job starts.
void HomeScreen::update()
{
    if (state_.active() && !was_active_) {
        // A job arrived, from this screen or from elsewhere.
        ui_.open<PrintScreen>();
        return;
    }
    was_active_ = state_.active();
    Widgets::show(name_, !state_.working());
    make_.set(bed_, reading(state_.bed, "°C"));
    make_.set(chamber_, reading(state_.chamber, "°C"));
    const auto& signals = ui_.indicators();
    tint_glyph(connections_[0], camera_signal(state_, signals));
    tint_glyph(connections_[1], signals.cloud);
    tint_glyph(connections_[2], signals.wifi);
    update_job();
    for (int index = 0; index < tool_count; ++index) update_slot(index);
}

// The most important thing to know right now.
std::string HomeScreen::headline() const
{
    if (!state_.ready) return state_.fault.empty() ? ui_.connection_text() : "Printer stopped";
    if (state_.active()) {
        const std::string text = state_.paused() ? "Paused" : "Printing";
        return state_.progress ? text + " | " + std::to_string(*state_.progress) + "%" : text;
    }
    if (state_.job == "complete") return "Print complete";
    if (state_.job == "error") return "Print error";
    if (state_.job == "cancelled") return "Print cancelled";
    return "Ready to print";
}

// Shows a running job, the last result, or nothing to do. The buttons change to match.
void HomeScreen::update_job()
{
    make_.set(headline_, headline());
    const bool active = state_.active();
    make_.set(subtitle_, !state_.ready ? (state_.fault.empty() ? "Waiting for printer status" : state_.fault)
                                       : state_.filename.empty() ? "No job selected" : state_.filename);
    make_.set_caption(action_, state_.recovery == true && !state_.active() ? "Recover" : has_job(state_) ? "Details" : "Start");
    Widgets::show(action_, !active);
    Widgets::show(pause_, active);
    Widgets::show(stop_, active);
    make_.set_caption(pause_, state_.paused() ? "Resume" : "Pause");
    Widgets::enable(pause_, state_.paused() || state_.job == "printing");
    Widgets::show(meter_, active && state_.progress);
    Widgets::set_meter(meter_, state_.progress.value_or(0));
}

// Material and color of one toolhead. Colors only appear for filament that is really loaded.
void HomeScreen::update_slot(int index)
{
    const auto& filament = state_.filament[index];
    const auto& slot = slots_[index];
    const auto present = filament.loaded ? filament.loaded : state_.tools[index].filament;
    const bool empty = present == false;
    const bool named = !filament.material.empty() && filament.material != "NONE";
    make_.set(slot.material, empty ? "Empty" : named ? filament.material : present ? "Unknown" : "--");

    const bool colored = named && !empty;
    const bool striped = colored && filament.band_count > 0;
    const int count = striped ? static_cast<int>(filament.band_count) : 1;
    const int width = make_.x(29);
    uint32_t center = theme::border;
    for (int band = 0; band < static_cast<int>(slot.bands.size()); ++band) {
        auto* stripe = slot.bands[band];
        Widgets::show(stripe, band < count);
        if (band >= count) continue;
        const uint32_t color = striped ? filament.bands[band] : colored ? filament.color.value_or(theme::border) : theme::border;
        lv_obj_set_x(stripe, width * band / count);
        lv_obj_set_width(stripe, width * (band + 1) / count - width * band / count);
        Widgets::set_background(stripe, color);
        if (band == count / 2) center = color;
    }
    Widgets::set_text_color(slot.number, readable_ink(center));
}

// Shows the values from the moment it was opened.
void show_printer_status(Ui& ui)
{
    auto* layer = ui.dialogs().open(LV_OPA_70);
    if (!layer) return;
    const auto& make = ui.widgets();
    const auto& state = ui.state();
    const auto& signals = ui.indicators();
    auto* card = make.panel(layer, 32, 29, 416, 263);
    make.text(card, "Printer status", 16, 15, 384, &lv_font_montserrat_24, theme::ink);
    make.text(card, "Bed " + reading(state.bed, " °C") + "   |   Chamber " + reading(state.chamber, " °C"),
              16, 54, 384, &lv_font_montserrat_16, theme::ink);
    const char* const rows[][2]{
        {"Wi-Fi", signal_text(signals.wifi, "Connected", "Disconnected")},
        {"Cloud", signal_text(signals.cloud, "Connected", "Disconnected")},
        {"Camera", signal_text(camera_signal(state, signals), "Live view or recording", "Idle")}};
    int top = 86;
    for (const auto& row : rows) {
        make.text(card, row[0], 16, top, 94, &lv_font_montserrat_14, theme::subtle);
        make.text(card, row[1], 110, top, 288, &lv_font_montserrat_14, theme::ink);
        top += 24;
    }
    std::string nozzles;
    for (int tool = 0; tool < tool_count; ++tool) {
        if (tool) nozzles += "   ";
        nozzles += "T" + std::to_string(tool + 1) + " " + reading(state.tools[tool].temperature, "°C");
    }
    make.text(card, nozzles, 16, 167, 384, &lv_font_montserrat_14, theme::subtle);
    make.button(card, "Done", 16, 204, 384, 41, [&ui] { ui.dialogs().close(); });
}
