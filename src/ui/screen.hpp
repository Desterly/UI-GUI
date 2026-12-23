// The base class of every page.

#pragma once

#include "printer/moonraker.hpp"
#include "ui/widgets.hpp"

#include <optional>
#include <string>

class Dialogs;
class Ui;

// One page of the interface.
//
// A screen object lives while it is on the navigation stack. Its widgets do not: build() creates
// them on an empty root whenever the screen is shown, and update() then keeps them current.
class Screen {
public:
    // Pages are created and opened with Ui::open().
    explicit Screen(Ui& ui);
    virtual ~Screen() = default;
    Screen(const Screen&) = delete;
    Screen& operator=(const Screen&) = delete;

    // Creates the widgets. Every widget pointer kept by the screen must be set again here.
    virtual void build() = 0;
    // Runs several times a second while the screen is shown.
    virtual void update() {}
    // Back was pressed. Return false to stay.
    virtual bool leave() { return true; }
    // The display must not turn off now, because the user is working at the printer.
    virtual bool keep_awake() const { return false; }

    // Actions that several pages offer. They ask first when it matters.
    void resume_print();
    void stop_print();
    void toggle_light();
    void emergency_stop();

protected:
    void header(const std::string& title, bool connection_status = true);
    // Takes a place in the corner of the page while the printer works.
    void stop_button(int left, int top);
    // The line that shows results. Tap it to read a long message in full.
    void notice(int top, int left = 14, int width = 452, int lines = 1);
    // Shows a message from this screen until the printer reports something newer.
    void say(std::string message);
    // Explains why an action was refused. An accepted action reports for itself.
    void report(bool accepted);
    // Shown in the notice line while there is no message.
    virtual std::string hint() const { return {}; }
    virtual bool shows_printer_messages() const { return true; }

    Ui& ui_;
    Moonraker& printer_;
    const PrinterState& state_;
    const Widgets& make_;
    Dialogs& dialogs_;
    lv_obj_t* const root_;

private:
    friend class Ui;
    // Called by Ui when the page comes to the front.
    void open();
    // Updates the common parts of the page, then calls update().
    void refresh();
    // What the notice line shows now.
    std::string notice_text() const;

    // Shows whether the printer is connected.
    lv_obj_t* connection_ = nullptr;
    // Turns while the printer works on a request.
    lv_obj_t* spinner_ = nullptr;
    lv_obj_t* stop_ = nullptr;
    lv_obj_t* notice_ = nullptr;
    std::string page_message_;
    unsigned page_message_serial_ = 0;
    // Printer messages up to this one belong to an earlier screen.
    unsigned seen_serial_ = 0;
    // How far the list of the page was scrolled when its widgets were last deleted.
    int scroll_ = 0;
};
