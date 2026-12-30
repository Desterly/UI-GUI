// The building blocks of every page: buttons, texts, lists and so on, in one style.

#pragma once

#include "lvgl.h"
#include "ui/theme.hpp"

#include <functional>
#include <optional>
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
                   const Face& face, uint32_t color, int lines = 1) const;
    // A heading: large, or smaller when it would not fit.
    lv_obj_t* heading(lv_obj_t* parent, const std::string& value, int left, int top, int width) const;
    // One line that gets a smaller font when it would not fit, because translations can be much longer. Also when set()
    // changes it.
    lv_obj_t* fitting_text(lv_obj_t* parent, const std::string& value, int left, int top, int width, const Face& face,
                           uint32_t color) const;
    // A button with a text or a symbol. All of them look alike, because one that is filled with a color looks as if
    // it was switched on.
    lv_obj_t* button(lv_obj_t* parent, const std::string& title, int left, int top, int width, int height,
                     Click on_click) const;
    // A button that is one of several options. The chosen one has a frame in the accent color.
    lv_obj_t* option(lv_obj_t* parent, const std::string& title, int left, int top, int width, int height, Click on_click,
                     bool chosen) const;
    // A panel that can be tapped, for lists and cards. `chosen` outlines it.
    lv_obj_t* tile(lv_obj_t* parent, int left, int top, int width, int height, Click on_click, bool chosen = false) const;
    // A place on the page that can be tapped. It only shows while a finger is on it.
    lv_obj_t* hot_spot(lv_obj_t* parent, int left, int top, int width, int height, Click on_click) const;
    // A small patch in the color of a filament. Its outline shows it on any background.
    lv_obj_t* patch(lv_obj_t* parent, int left, int top, int width, int height, uint32_t color) const;
    // Colors a button for something that cannot be taken back.
    static void warn(lv_obj_t* button);
    // A vertically scrolling list. Without a width it goes across the parent, with the usual margins.
    lv_obj_t* scroll(lv_obj_t* parent, int top, int height, int left = 14, int width = 0) const;
    // The width of a page or panel in the design grid.
    int width_of(lv_obj_t* parent) const;
    // The width of the entries of a list. Next to them is room for the scroll bar.
    int entry_width(lv_obj_t* list) const { return width_of(list) - 8; }
    // The first such list directly on `page`, or null.
    static lv_obj_t* find_scroll(lv_obj_t* page);
    // One entry of a list, with an arrow. `index` is its place, counted from 0.
    lv_obj_t* row(lv_obj_t* list, int index, const std::string& title, Click on_click) const;
    // A row that shows a value. Returns the value's label. `opens` adds the arrow.
    lv_obj_t* value_row(lv_obj_t* list, int index, const std::string& title, Click on_click, int value_width = 60,
                        bool opens = false) const;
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
    // A round dial from `low` to `high`. The mark for a target is only shown while there is one.
    lv_obj_t* dial(lv_obj_t* parent, int left, int top, int size, int low, int high) const;
    static void set_dial(lv_obj_t* dial, std::optional<int> value, std::optional<int> target = {});
    // An upright bar with a scale next to it.
    lv_obj_t* level(lv_obj_t* parent, int left, int top, int width, int height) const;
    static void set_level(lv_obj_t* level, int percent, uint32_t color);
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

    // Shows whether something is on, or "--" while that is not known.
    void set_switch(lv_obj_t* label, std::optional<bool> on) const;

    // Changes one property of a widget. A color is only set when it differs, which saves drawing.
    static void enable(lv_obj_t* widget, bool enabled);
    static void show(lv_obj_t* widget, bool visible);
    static void set_background(lv_obj_t* widget, uint32_t color);
    static void set_text_color(lv_obj_t* widget, uint32_t color);
    static void align_right(lv_obj_t* label) { lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_RIGHT, 0); }
    static void align_center(lv_obj_t* label) { lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0); }
    // Runs `action` on every tap. The widget keeps the function and deletes it when it goes.
    static void on_click(lv_obj_t* widget, Click action);
    // The full text of a label, even if the display had to cut it.
    static const std::string& shown_text(lv_obj_t* label);

private:
    // Finds the font for a label of fitting_text(). Returns what to show, which is shorter if no font is small enough.
    std::string fit(lv_obj_t* label) const;
    // Like on_click(), for any other event.
    static void on_event(lv_obj_t* widget, lv_event_code_t code, Click action);

    lv_display_t* display_;
    Translator& translator_;
};
