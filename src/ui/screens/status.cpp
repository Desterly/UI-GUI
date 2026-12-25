// The icons for the camera, the cloud and Wi-Fi, which several pages show.

#include "ui/screens/status.hpp"

#include "ui/screens/format.hpp"
#include "ui/ui.hpp"

namespace {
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
}

void StatusIcons::build(Ui& ui, lv_obj_t* parent, int left, int top)
{
    const auto& make = ui.widgets();
    auto* area = make.panel(parent, left, top - 9, 94, 42);
    lv_obj_set_style_bg_opa(area, LV_OPA_TRANSP, 0);
    Widgets::on_click(area, [&ui] { show_printer_status(ui); });
    constexpr Glyph glyphs[]{Glyph::camera, Glyph::cloud, Glyph::wifi};
    for (int index = 0; index < 3; ++index) {
        icons_[index] = create_glyph(area, glyphs[index], make.x(4 + index * 30), make.y(9), theme().disabled);
    }
}

// Lit while something is on or connected.
void StatusIcons::update(const Ui& ui) const
{
    const auto& signals = ui.indicators();
    const Signal states[]{camera_signal(ui.state(), signals), signals.cloud, signals.wifi};
    for (int index = 0; index < 3; ++index) tint_glyph(icons_[index], states[index] == Signal::on ? theme().good : theme().disabled);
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
    make.text(card, "Printer status", 16, 15, 384, theme().title, theme().ink);
    make.text(card, "Bed " + reading(state.bed, " °C") + "   |   Chamber " + reading(state.chamber, " °C"),
              16, 54, 384, theme().body, theme().ink);
    const char* const rows[][2]{
        {"Wi-Fi", signal_text(signals.wifi, "Connected", "Disconnected")},
        {"Cloud", signal_text(signals.cloud, "Connected", "Disconnected")},
        {"Camera", signal_text(camera_signal(state, signals), "Live view or recording", "Idle")}};
    int top = 86;
    for (const auto& row : rows) {
        make.text(card, row[0], 16, top, 94, theme().small, theme().subtle);
        make.text(card, row[1], 110, top, 288, theme().small, theme().ink);
        top += 24;
    }
    std::string nozzles;
    for (int tool = 0; tool < tool_count; ++tool) {
        if (tool) nozzles += "   ";
        nozzles += "T" + std::to_string(tool + 1) + " " + reading(state.tools[tool].temperature, "°C");
    }
    make.text(card, nozzles, 16, 167, 384, theme().small, theme().subtle);
    make.button(card, "Done", 16, 204, 384, 41, [&ui] { ui.dialogs().close(); });
}
