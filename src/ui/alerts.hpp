// Pop-ups for problems that the printer reports.

#pragma once

#include "ui/dialogs.hpp"

struct DeviceMessage;
class Ui;

// Problems that the printer reports while it is on. They come up over any page and any other dialog,
// one after another, and wait for an answer.
class Alerts {
public:
    Alerts(Ui& ui, lv_obj_t* root, const Widgets& widgets) : ui_(ui), make_(widgets), layer_(root, widgets) {}

    // Call on every refresh.
    void update();
    bool is_open() const { return layer_.is_open(); }
    // The screen was rebuilt, which deleted the alert. It comes back with the next update.
    void forget() { layer_.forget(); }

private:
    // Whether the page that is open, or something else, already deals with this problem.
    bool handled_elsewhere(const DeviceMessage& alert) const;
    // Opens the pop-up.
    void show(const DeviceMessage& alert);
    // The explanation, in an area that scrolls.
    void add_text(lv_obj_t* card, const std::string& text, int width, int height);
    // AI monitoring paused the print, and somebody has to look at it.
    void add_print_actions(lv_obj_t* card);
    // Closes the pop-up, which counts as read.
    void dismiss();
    // The buttons for a paused print.
    void resume();
    void stop();

    Ui& ui_;
    const Widgets& make_;
    Dialogs layer_;
    // The print was seen paused for this alert, so going on elsewhere answers it.
    bool paused_ = false;
    // The line with the error code, which also shows why an action was refused.
    lv_obj_t* code_ = nullptr;
    lv_obj_t* resume_ = nullptr;
};
