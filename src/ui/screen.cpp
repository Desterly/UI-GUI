// The base class of every page: the header, the notice line, and actions that several pages share.

#include "ui/screen.hpp"

#include "ui/ui.hpp"

#include <utility>

using namespace std::chrono_literals;

// Picks out the parts of Ui that pages use all the time.
Screen::Screen(Ui& ui)
    : ui_(ui), printer_(ui.printer()), state_(ui.state()), make_(ui.widgets()), dialogs_(ui.dialogs()), root_(ui.root())
{}

// Decides which printer messages are news for this page. Older ones are not repeated.
void Screen::open()
{
    page_message_.clear();
    // Keep showing the message of a request that led here.
    const bool recent = state_.message_serial && std::chrono::steady_clock::now() - state_.message_time < 5s;
    seen_serial_ = state_.busy || recent ? state_.message_serial - 1 : state_.message_serial;
}

// The back button and the title. The right corner shows the connection, a spinner while the printer works, or the
// emergency stop.
void Screen::header(const std::string& title, bool connection_status)
{
    make_.button(root_, LV_SYMBOL_LEFT, 14, 10, 44, 36, [this] { ui_.back(); });
    make_.heading(root_, title, 70, 14, connection_status ? 252 : 396);
    if (!connection_status) return;
    connection_ = make_.text(root_, "", 326, 20, 140, &lv_font_montserrat_14, theme::mint);
    lv_obj_set_style_text_align(connection_, LV_TEXT_ALIGN_RIGHT, 0);
    spinner_ = make_.spinner(root_, 390, 17, 22);
    Widgets::show(spinner_, false);
    stop_button(422, 10);
}

// Hidden until the printer does something.
void Screen::stop_button(int left, int top)
{
    stop_ = make_.button(root_, LV_SYMBOL_POWER, left, top, 44, 36, [this] { emergency_stop(); });
    Widgets::warn(stop_);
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
    notice_ = make_.text(root_, "", left, top, width, &lv_font_montserrat_14, theme::amber, lines);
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
    make_.set(notice_, notice_text());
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

// Widgets are only changed when needed, because every change makes LVGL draw them again.
void Screen::refresh()
{
    if (connection_) {
        make_.set(connection_, ui_.connection_text());
        Widgets::set_text_color(connection_, state_.ready ? theme::mint : theme::amber);
    }
    const auto toggle = [](lv_obj_t* widget, bool visible) {
        if (widget && lv_obj_has_flag(widget, LV_OBJ_FLAG_HIDDEN) == visible) Widgets::show(widget, visible);
    };
    // These take the place of "Connected", which is evident then.
    toggle(spinner_, state_.busy);
    toggle(stop_, state_.working());
    toggle(connection_, !state_.busy && !state_.working());
    make_.set(notice_, notice_text());
    update();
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
    dialogs_.warn("Stop print", "The print ends here and cannot be continued.", "Stop Print",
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
