// The building blocks of every page: buttons, texts, lists and so on, in one style.

#pragma once

#include "lvgl.h"
#include "ui/theme.hpp"

#include <functional>
#include <string>
#include <vector>

class Translator;

// What happens on a tap.
using Click = std::function<void()>;

// Builds the interface's widgets. Positions and sizes are in the 480 x 320 design grid and are
// scaled to the display. Text is translated on the way in.
class Widgets {
public:
    Widgets(lv_display_t* display, Translator& translator) : display_(display), translator_(translator) {}

    // Positions and sizes are given for a display of 480 x 320 and scaled to the real one.
    int x(int value) const { return value * lv_display_get_horizontal_resolution(display_) / 480; }
    int y(int value) const { return value * lv_display_get_vertical_resolution(display_) / 320; }

    // A rounded box, and the base of most other widgets.
    lv_obj_t* panel(lv_obj_t* parent, int left, int top, int width, int height) const;
    // One line, or `lines` lines. Text that does not fit ends in dots.
    lv_obj_t* text(lv_obj_t* parent, const std::string& value, int left, int top, int width,
                   const lv_font_t* font, uint32_t color, int lines = 1) const;
    // A heading: large, or smaller when it would not fit.
    lv_obj_t* heading(lv_obj_t* parent, const std::string& value, int left, int top, int width) const;
    // A button with a text or a symbol. `primary` is for the main action of a page.
    lv_obj_t* button(lv_obj_t* parent, const std::string& title, int left, int top, int width, int height,
                     Click on_click, bool primary = false) const;
    // Colors a button for something that cannot be taken back.
    static void warn(lv_obj_t* button);
    // A vertically scrolling list across the page.
    lv_obj_t* scroll(lv_obj_t* parent, int top, int height) const;
    // The first such list directly on `page`, or null.
    static lv_obj_t* find_scroll(lv_obj_t* page);
    // One entry of a list, with an arrow. `index` is its place, counted from 0.
    lv_obj_t* row(lv_obj_t* list, int index, const std::string& title, Click on_click) const;
    // A row that shows a value instead of an arrow. Returns the value's label.
    lv_obj_t* value_row(lv_obj_t* list, int index, const std::string& title, Click on_click, int value_width = 52) const;
    // A text field with one line.
    lv_obj_t* entry(lv_obj_t* parent, const std::string& placeholder, int left, int top, int width, int height,
                    int max_length) const;
    // `options` are separated by line breaks.
    lv_obj_t* dropdown(lv_obj_t* parent, const char* options, int left, int top, int width, int height) const;
    // Calls `on_change` while the slider is moved.
    lv_obj_t* slider(lv_obj_t* parent, int left, int top, int width, int low, int high, int value,
                     std::function<void(int)> on_change) const;
    // Shows a choice. The row around it takes the tap.
    lv_obj_t* check_box(lv_obj_t* parent, int left, int top, bool on) const;
    // A bar whose first child is the filled part. Set it with set_meter().
    lv_obj_t* meter(lv_obj_t* parent, int left, int top, int width, int height) const;
    static void set_meter(lv_obj_t* meter, int percent);
    // Turns for as long as it is shown.
    lv_obj_t* spinner(lv_obj_t* parent, int left, int top, int size) const;
    // A code to scan with a phone, with a white margin.
    lv_obj_t* qr_code(lv_obj_t* parent, const std::string& content, int left, int top, int size) const;
    // Types into the first of `fields`, or into the one that was tapped. Its check mark goes to the next
    // field, and after the last one it calls `accept`.
    lv_obj_t* keyboard(lv_obj_t* parent, int top, int height, std::vector<lv_obj_t*> fields, Click accept) const;

    // Changes a label made by text(). Does nothing when the text is already shown.
    void set(lv_obj_t* label, const std::string& value) const;
    // The same for the text of a button.
    void set_caption(lv_obj_t* button, const std::string& value) const { set(lv_obj_get_child(button, 0), value); }

    // Changes one property of a widget. A color is only set when it differs, which saves drawing.
    static void enable(lv_obj_t* widget, bool enabled);
    static void show(lv_obj_t* widget, bool visible);
    static void set_background(lv_obj_t* widget, uint32_t color);
    static void set_text_color(lv_obj_t* widget, uint32_t color);
    // Runs `action` on every tap. The widget keeps the function and deletes it when it goes.
    static void on_click(lv_obj_t* widget, Click action);
    // The full text of a label, even if the display had to cut it.
    static const std::string& shown_text(lv_obj_t* label);

private:
    // Like on_click(), for any other event.
    static void on_event(lv_obj_t* widget, lv_event_code_t code, Click action);

    lv_display_t* display_;
    Translator& translator_;
};
