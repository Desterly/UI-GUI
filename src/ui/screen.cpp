// The base class of every page: the header, the notice line, and actions that several pages share.

#include "ui/screen.hpp"

#include "ui/ui.hpp"

#include <utility>

using namespace std::chrono_literals;

// Picks out the parts of Ui that pages use all the time.
Screen::Screen(Ui& ui)
    : ui_(ui), printer_(ui.printer()), state_(ui.state()), make_(ui.widgets()), dialogs_(ui.dialogs())
{}

// Decides which printer messages are news for this page. Older ones are not repeated.
void Screen::open()
{
    page_message_.clear();
    // Keep showing the message of a request that led here.
    const bool recent = state_.message_serial && std::chrono::steady_clock::now() - state_.message_time < 5s;
    seen_serial_ = state_.busy || recent ? state_.message_serial - 1 : state_.message_serial;
}

// The right corner shows a missing connection, a spinner while the printer works, or the emergency stop.
void Screen::header(const std::string& title, bool status)
{
    const int width = make_.width_of(root_);
    // It is used all the time, so it takes taps from the whole corner.
    lv_obj_set_ext_click_area(make_.button(root_, LV_SYMBOL_LEFT, 14, 10, 46, 38, [this] { ui_.back(); }), make_.y(8));
    make_.heading(root_, title, 74, 15, width - 74 - (!status ? 14 : section() == Section::none ? 120 : 50));
    if (!status) return;
    connection_ = make_.text(root_, "", width - 154, 20, 140, theme().small, theme().caution);
    Widgets::align_right(connection_);
    spinner_ = make_.spinner(root_, width - 38, 17, 24);
    Widgets::show(spinner_, false);
    // The menu has its own.
    if (section() != Section::none) return;
    stop_ = make_.button(root_, "E-stop", width - 104, 10, 90, 38, [this] { emergency_stop(); });
    Widgets::warn(stop_);
    lv_obj_set_ext_click_area(stop_, make_.y(8));
    Widgets::show(stop_, false);
}

// Asks first, because it ends the print for good.
void Screen::emergency_stop()
{
    dialogs_.warn("Emergency stop", "Motors and heaters turn off at once. A print cannot be continued after this, and the "
                  "printer has to restart.", "Stop now", [this] { report(printer_.emergency_stop()); });
}

// Creates the notice line. Its text may be cut off, so a tap opens the whole message.
void Screen::notice(int top, int left, int width, int lines)
{
    notice_ = make_.text(root_, "", left, top, width ? width : make_.width_of(root_) - 14 - left, theme().small, theme().caution, lines);
    lv_obj_set_ext_click_area(notice_, make_.y(6));
    Widgets::on_click(notice_, [this] {
        const auto text = notice_text();
        if (!text.empty()) dialogs_.inform("Message", text);
    });
}

// Remembers which printer message was the last, so that a newer one can replace this text.
void Screen::say(std::string message)
{
    page_message_ = std::move(message);
    page_message_serial_ = state_.message_serial;
    show_notice();
}

// Goes with every action: `report(printer_.something())`.
void Screen::report(bool accepted)
{
    if (accepted) say({});
    else if (!printer_.refusal().empty()) say(printer_.refusal());
    else say(state_.ready ? "Unavailable in the printer's current state" : "The printer is not ready");
}

// A message from the page comes first, then a new one from the printer, then the hint.
std::string Screen::notice_text() const
{
    const bool printer_message = shows_printer_messages() && !state_.message.empty();
    if (!page_message_.empty() && (!printer_message || page_message_serial_ == state_.message_serial)) return page_message_;
    if (printer_message && state_.message_serial != seen_serial_) return state_.message;
    return hint();
}

// Hints are quieter than messages, and only something that needs attention gets a color.
void Screen::show_notice()
{
    if (!notice_) return;
    const auto text = notice_text();
    make_.set(notice_, text);
    const bool in_progress = text.size() > 3 && text.compare(text.size() - 3, 3, "...") == 0;
    Widgets::set_text_color(notice_, text == hint() ? theme().subtle : in_progress ? theme().ink : theme().caution);
}

// Widgets are only changed when needed, because every change makes LVGL draw them again.
void Screen::refresh()
{
    if (connection_) make_.set(connection_, state_.ready ? "" : ui_.connection_text());
    const auto toggle = [](lv_obj_t* widget, bool visible) {
        if (widget && lv_obj_has_flag(widget, LV_OBJ_FLAG_HIDDEN) == visible) Widgets::show(widget, visible);
    };
    // They share a place.
    toggle(spinner_, state_.busy && !(stop_ && state_.working()));
    toggle(stop_, state_.working());
    toggle(connection_, !state_.busy && !state_.working());
    show_notice();
    update();
}

// The same keypad wherever the temperature of the bed is shown.
void Screen::heat_bed()
{
    dialogs_.number("Heated bed temperature", {state_.bed_target.value_or(0), 0, 100, 5, " °C", {5, 20}},
                    [this](int value) { report(printer_.set(Control::bed, value)); });
}

// Warns when the chamber is hot enough to soften the filament in the extruder.
void Screen::resume_print()
{
    const auto go = [this] { report(printer_.print(PrintAction::resume)); };
    if (state_.chamber_too_warm()) {
        dialogs_.confirm("Chamber temperature", "The chamber is very warm, which can clog the extruder. Resume?", "Resume", go);
    } else {
        go();
    }
}

// Asks before the print is given up.
void Screen::stop_print()
{
    dialogs_.warn("Stop print", "The print ends here and cannot be continued.", "Stop print",
                  [this] { report(printer_.print(PrintAction::cancel)); }, "Keep printing");
}

// Warns during a print, because the camera needs the light.
void Screen::toggle_light()
{
    if (!state_.light) {
        say("Waiting for chamber light status");
        return;
    }
    const bool on = !*state_.light;
    const auto apply = [this, on] { report(printer_.set(Control::light, on)); };
    // The camera needs the light to see defects.
    if (!on && state_.active() && state_.detector[0] == true) {
        dialogs_.confirm("Chamber light", "AI monitoring sees less without the light. Turn it off?", "Turn off", apply);
    } else {
        apply();
    }
}
