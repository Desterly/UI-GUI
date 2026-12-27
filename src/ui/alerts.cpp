// Pop-ups for problems that the printer reports, with an explanation and a way to deal with them.

#include "ui/alerts.hpp"

#include "ui/screens/calibration.hpp"
#include "ui/screens/device.hpp"
#include "ui/ui.hpp"

// Some problems are already the subject of the open page, or of another question.
bool Alerts::handled_elsewhere(const DeviceMessage& alert) const
{
    // The offer to continue the saved job covers a power loss.
    if (alert.module == 522 && alert.code == 17) return true;
    // A missing plate, and one that should have been removed: these pages ask for it themselves.
    if (alert.module == 530 && alert.code == 10) return ui_.is_open<ScrewsScreen>() || ui_.is_open<CalibrationRunScreen>();
    if (alert.module == 530 && alert.code == 11) return ui_.is_open<OffsetScreen>();
    return false;
}

// Shows the oldest problem that nobody has seen. Keeps it in front of any other dialog.
void Alerts::update()
{
    const auto& state = ui_.state();
    // An update stops parts of the printer on purpose. What they report waits until it has ended.
    if (ui_.indicators().update.state == "upgrading" && !layer_.is_open()) return;
    if (!state.alerts.empty() && !layer_.is_open() && handled_elsewhere(state.alerts.front())) dismiss();
    if (state.alerts.empty()) return;
    const auto& alert = state.alerts.front();
    if (alert.from_monitoring()) {
        if (paused_ && !state.paused()) {
            dismiss();
            return;
        }
        paused_ = state.paused();
    }
    if (!layer_.is_open()) show(alert);
    // A page can open a dialog of its own at any time.
    layer_.bring_to_front();
    if (resume_) Widgets::enable(resume_, state.paused());
}

// Closes the pop-up and removes the problem from the queue. The next one follows with the next update.
void Alerts::dismiss()
{
    layer_.close();
    code_ = resume_ = nullptr;
    paused_ = false;
    ui_.printer().dismiss_alert();
}

// Builds the pop-up: title, code, explanation, a code to scan for help, and the buttons that fit the problem.
void Alerts::show(const DeviceMessage& alert)
{
    auto* layer = layer_.open();
    if (!layer) return;
    code_ = resume_ = nullptr;
    const auto& state = ui_.state();
    const auto known = ui_.translator().explain(alert.number(), ui_.translator().current() == "zh-CN");
    auto* card = make_.panel(layer, 16, 14, 448, 292);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(theme().line), 0);
    const auto title = known.title.empty() ? "Printer message" : known.title;
    make_.text(card, title, 15, 13, 374, theme().strong, theme().ink, 2);
    lv_obj_set_ext_click_area(make_.button(card, LV_SYMBOL_CLOSE, 398, 10, 40, 36, [this] { dismiss(); }), make_.y(8));
    const int width = known.help.empty() ? 418 : 296;
    code_ = make_.text(card, "Error code: " + alert.full_number(), 15, 60, width, theme().small, theme().caution);
    const bool print_paused = alert.from_monitoring() && state.active();
    add_text(card, known.text.empty() ? alert.text : known.text, width, 150);
    if (!known.help.empty()) {
        make_.qr_code(card, known.help, 325, 62, 100);
        auto* caption = make_.text(card, "Fix guide", 318, 177, 122, theme().small, theme().subtle);
        lv_obj_set_style_text_align(caption, LV_TEXT_ALIGN_CENTER, 0);
    }
    if (print_paused) {
        add_print_actions(card);
        return;
    }
    auto fix = remedy(ui_, alert);
    if (!fix) {
        make_.button(card, "Got it", 14, 239, 420, 41, [this] { dismiss(); }, true);
        return;
    }
    make_.button(card, "Got it", 14, 239, 203, 41, [this] { dismiss(); });
    make_.button(card, "Troubleshoot", 227, 239, 207, 41, [this, fix = std::move(fix)] {
        dismiss();
        fix();
    }, true);
}

// Makes the label as tall as its text and lets the area around it scroll.
void Alerts::add_text(lv_obj_t* card, const std::string& text, int width, int height)
{
    // Some explanations are long, and all of it matters.
    auto* area = make_.scroll(card, 82, height, 15, width);
    auto* label = make_.text(area, text, 0, 0, width - 8, theme().body, theme().subtle);
    const auto* font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
    lv_point_t size;
    lv_text_get_size(&size, Widgets::shown_text(label).c_str(), font, 0, 0, make_.x(width - 8), LV_TEXT_FLAG_NONE);
    lv_obj_set_height(label, size.y);
    // Setting the height alone keeps the dots of the one-line version.
    lv_label_set_text(label, Widgets::shown_text(label).c_str());
}

// Resume or stop.
void Alerts::add_print_actions(lv_obj_t* card)
{
    make_.button(card, "Stop print", 14, 239, 143, 41, [this] { stop(); });
    resume_ = make_.button(card, "Resolved, Resume Printing", 167, 239, 267, 41, [this] { resume(); }, true);
}

// Asks first when the chamber is very warm.
void Alerts::resume()
{
    const auto go = [this] {
        if (ui_.printer().print(PrintAction::resume)) {
            dismiss();
            return;
        }
        const auto& reason = ui_.printer().refusal();
        make_.set(code_, reason.empty() ? "Unavailable in the printer's current state" : reason);
    };
    if (!ui_.state().chamber_too_warm()) {
        go();
        return;
    }
    // The alert returns by itself if the answer is no.
    layer_.close();
    code_ = resume_ = nullptr;
    layer_.confirm("Chamber temperature", "The chamber is very warm, which can clog the extruder. Resume?", "Resume", go);
}

// Asks before the print is given up.
void Alerts::stop()
{
    layer_.close();
    code_ = resume_ = nullptr;
    // Not "Keep printing", because the print is paused.
    layer_.warn("Stop print", "The print ends here and cannot be continued.", "Stop print", [this] {
        if (ui_.printer().print(PrintAction::cancel)) dismiss();
    }, "Go back");
}
