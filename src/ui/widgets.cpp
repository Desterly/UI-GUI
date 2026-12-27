// The building blocks of every page.

#include "ui/widgets.hpp"

#include "ui/translator.hpp"

#include <utility>

namespace {
// How wide a line of UTF-8 text is in a font. LVGL has a function for this, but not for use by programs.
int32_t text_width(const std::string& text, const lv_font_t* font)
{
    int32_t width = 0;
    const auto next = [&text](std::size_t& at) -> uint32_t {
        if (at >= text.size()) return 0;
        const auto lead = static_cast<unsigned char>(text[at++]);
        if (lead < 0x80) return lead;
        uint32_t code = lead & (lead >= 0xF0 ? 7 : lead >= 0xE0 ? 15 : 31);
        while (at < text.size() && (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80) code = code << 6 | (text[at++] & 63);
        return code;
    };
    std::size_t at = 0;
    for (uint32_t letter = next(at); letter;) {
        const auto following = next(at);
        width += lv_font_get_glyph_width(font, letter, following);
        letter = following;
    }
    return width;
}

// The same, measured by LVGL, for text whose letters are one pixel closer together.
int32_t tight_width(const std::string& text, const lv_font_t* font)
{
    lv_point_t size;
    lv_text_get_size(&size, text.c_str(), font, -1, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x;
}

// Leaves letters out of a name before a number, as in "Toolhead 2" or "Toolhead 2: PLA". The number has to stay, because
// it is all that tells the toolheads apart. Other text is not changed, and LVGL ends it with dots.
std::string shorten(const std::string& text, const lv_font_t* font, int32_t room)
{
    if (tight_width(text, font) <= room) return text;
    const auto number = text.find_first_of("0123456789");
    const auto rest = text.find_first_not_of("0123456789", number);
    if (number == 0 || number == std::string::npos || (rest != std::string::npos && text[rest] != ':' && text[rest] != ',')) return text;
    std::string name = text.substr(0, number);
    // Some languages have no space before the number.
    const bool spaced = name.back() == ' ';
    if (spaced) name.pop_back();
    const auto tail = (spaced ? ". " : ".") + text.substr(number);
    // At least this much of the name stays. If that is still too wide, the text after the number is cut.
    constexpr std::size_t shortest = 3;
    std::string shown = name + tail;
    while (tight_width(shown, font) > room) {
        // A letter can have several bytes. All but the first have these two bits.
        while (name.size() > 1 && (name.back() & 0xC0) == 0x80) name.pop_back();
        name.pop_back();
        if (name.size() < shortest) return rest == std::string::npos ? "T" + text.substr(number) : shown;
        shown = name + tail;
    }
    return shown;
}

// What belongs to a label.
struct LabelData {
    // LVGL writes dots into the label's own text, so the full text is kept here for comparison.
    std::string text;
    // The largest font of a label that adapts to its text.
    std::optional<Face> largest;
};
LabelData& data_of(lv_obj_t* label) { return *static_cast<LabelData*>(lv_obj_get_user_data(label)); }

// Tells the lists of a page from other widgets that can scroll, such as a text field.
constexpr auto list_mark = LV_OBJ_FLAG_USER_1;
// The height of a list entry, and the distance to the next one.
constexpr int row_height = 46;
constexpr int row_pitch = 50;
}

// Starts without any LVGL style, so that nothing has to be undone.
lv_obj_t* Widgets::panel(lv_obj_t* parent, int left, int top, int width, int height) const
{
    auto* object = lv_obj_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_set_pos(object, x(left), y(top));
    lv_obj_set_size(object, x(width), y(height));
    lv_obj_set_style_bg_color(object, lv_color_hex(theme().card), 0);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(object, theme().radius, 0);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    return object;
}

// Creates a label of a fixed size. The original text is stored with it, for set() to compare.
lv_obj_t* Widgets::text(lv_obj_t* parent, const std::string& value, int left, int top, int width,
                        const Face& face, uint32_t color, int lines) const
{
    const auto* font = translator_.font(face);
    auto* label = lv_label_create(parent);
    lv_obj_set_pos(label, x(left), y(top));
    lv_obj_set_width(label, x(width));
    // Without a height LVGL grows the label instead of shortening the text.
    lv_obj_set_height(label, lv_font_get_line_height(font) * lines);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_obj_set_user_data(label, new LabelData);
    lv_obj_add_event_cb(label, [](lv_event_t* event) {
        delete static_cast<LabelData*>(lv_obj_get_user_data(static_cast<lv_obj_t*>(lv_event_get_target(event))));
    }, LV_EVENT_DELETE, nullptr);
    lv_label_set_text(label, "");
    set(label, value);
    return label;
}

// Tries the large font first. If the text is too wide, it becomes one line or two in a smaller font.
lv_obj_t* Widgets::heading(lv_obj_t* parent, const std::string& value, int left, int top, int width) const
{
    auto* label = text(parent, value, left, top, width, theme().title, theme().ink);
    const std::string shown = shown_text(label);
    const auto* font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
    if (text_width(shown, font) <= x(width)) return label;
    lv_obj_delete(label);
    // One smaller line, or two in the same place.
    const auto smaller = text_width(shown, translator_.font(theme().strong));
    return text(parent, value, left, smaller <= x(width) ? top + 3 : top - 8, width, theme().strong, theme().ink, 2);
}

// The label gets its text last, when it is known that it adapts.
lv_obj_t* Widgets::fitting_text(lv_obj_t* parent, const std::string& value, int left, int top, int width, const Face& face,
                                uint32_t color) const
{
    auto* label = text(parent, "", left, top, width, face, color);
    data_of(label).largest = face;
    set(label, value);
    return label;
}

// Tries one font after the other, and then moves the letters closer together. The last resort is to leave letters out.
std::string Widgets::fit(lv_obj_t* label) const
{
    const auto& data = data_of(label);
    const int room = lv_obj_get_style_width(label, LV_PART_MAIN);
    const auto* largest = translator_.font(*data.largest);
    const auto* font = largest;
    for (const auto* face : {&theme().title, &theme().strong, &theme().body, &theme().small}) {
        if (text_width(data.text, font) <= room) break;
        if (face->pixels < data.largest->pixels) font = translator_.font(*face);
    }
    const bool tight = text_width(data.text, font) > room;
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_letter_space(label, tight ? -1 : 0, 0);
    // The label keeps its height, and the text stays in the middle of it.
    lv_obj_set_style_pad_top(label, (lv_font_get_line_height(largest) - lv_font_get_line_height(font)) / 2, 0);
    return tight ? shorten(data.text, font, room) : data.text;
}

// Only for labels that were made by text().
const std::string& Widgets::shown_text(lv_obj_t* label)
{
    return data_of(label).text;
}

// Translates the text, and leaves the label alone if it says that already. Pages can therefore call this on every
// update.
void Widgets::set(lv_obj_t* label, const std::string& value) const
{
    if (!label) return;
    const auto& translated = translator_.translate(value);
    auto& data = data_of(label);
    if (data.text == translated) return;
    data.text = translated;
    const auto shown = data.largest ? fit(label) : data.text;
    lv_label_set_text(label, shown.c_str());
}

// "On" stands out, so that a list of switches can be read at a glance.
void Widgets::set_switch(lv_obj_t* label, std::optional<bool> on) const
{
    set(label, !on ? "--" : *on ? "On" : "Off");
    set_text_color(label, on == true ? theme().accent : theme().subtle);
}

// A panel with a centered label. Colors for the pressed and disabled states are set here too.
lv_obj_t* Widgets::button(lv_obj_t* parent, const std::string& title, int left, int top, int width, int height,
                          Click action, bool primary) const
{
    auto* object = panel(parent, left, top, width, height);
    set_background(object, primary ? theme().accent : theme().button);
    lv_obj_set_style_bg_color(object, lv_color_hex(primary ? theme().accent_pressed : theme().button_pressed), LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(object, lv_color_hex(theme().button), LV_STATE_DISABLED);
    lv_obj_set_style_border_color(object, lv_color_hex(theme().button_line), 0);
    lv_obj_set_style_border_color(object, lv_color_hex(theme().button_line_disabled), LV_STATE_DISABLED);
    lv_obj_set_style_border_width(object, primary ? 0 : 1, 0);
    lv_obj_set_style_border_width(object, 1, LV_STATE_DISABLED);
    lv_obj_set_style_text_color(object, lv_color_hex(primary ? theme().on_accent : theme().ink), 0);
    lv_obj_set_style_text_color(object, lv_color_hex(theme().disabled), LV_STATE_DISABLED);
    auto* caption = fitting_text(object, title, 4, 0, width - 8, theme().strong, theme().ink);
    // Take the color from the button, so that the caption dims with it.
    lv_obj_remove_local_style_prop(caption, LV_STYLE_TEXT_COLOR, 0);
    lv_obj_set_style_text_align(caption, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(caption);
    // Fingers are not exact. The next button is further away than this.
    if (height < 46) lv_obj_set_ext_click_area(object, y(3));
    on_click(object, std::move(action));
    return object;
}

// The frame takes the place of the button's thin line, so nothing moves when the choice changes.
lv_obj_t* Widgets::option(lv_obj_t* parent, const std::string& title, int left, int top, int width, int height,
                          Click action, bool chosen) const
{
    auto* object = button(parent, title, left, top, width, height, std::move(action));
    if (!chosen) return object;
    set_background(object, theme().chosen);
    lv_obj_set_style_border_color(object, lv_color_hex(theme().accent), 0);
    lv_obj_set_style_border_width(object, 2, 0);
    return object;
}

// Looks like a panel, not like a button, because everything on it belongs together.
lv_obj_t* Widgets::tile(lv_obj_t* parent, int left, int top, int width, int height, Click action, bool chosen) const
{
    auto* object = panel(parent, left, top, width, height);
    lv_obj_set_style_bg_color(object, lv_color_hex(theme().card_pressed), LV_STATE_PRESSED);
    // Unlike a border, an outline does not move what is on the tile.
    lv_obj_set_style_outline_color(object, lv_color_hex(theme().accent), 0);
    lv_obj_set_style_outline_width(object, chosen ? 2 : 0, 0);
    lv_obj_set_style_outline_pad(object, -2, 0);
    on_click(object, std::move(action));
    return object;
}

lv_obj_t* Widgets::hot_spot(lv_obj_t* parent, int left, int top, int width, int height, Click action) const
{
    auto* object = tile(parent, left, top, width, height, std::move(action));
    lv_obj_set_style_bg_opa(object, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, LV_STATE_PRESSED);
    return object;
}

// Taps go to what is behind it.
lv_obj_t* Widgets::patch(lv_obj_t* parent, int left, int top, int width, int height, uint32_t color) const
{
    auto* object = panel(parent, left, top, width, height);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(object, theme().patch_radius, 0);
    lv_obj_set_style_border_width(object, 1, 0);
    lv_obj_set_style_border_color(object, lv_color_hex(theme().button_line), 0);
    // Above the stripes of a spool with several colors.
    lv_obj_set_style_border_post(object, true, 0);
    set_background(object, color);
    return object;
}

// Only a picture of the state.
lv_obj_t* Widgets::check_box(lv_obj_t* parent, int left, int top, bool on) const
{
    auto* box = panel(parent, left, top, 21, 21);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(box, theme().patch_radius, 0);
    set_background(box, on ? theme().accent : theme().track);
    if (on) text(box, LV_SYMBOL_OK, 3, 1, 18, theme().small, theme().on_accent);
    return box;
}

// Turns a button red.
void Widgets::warn(lv_obj_t* button)
{
    set_background(button, theme().danger);
    lv_obj_set_style_bg_color(button, lv_color_hex(theme().danger_pressed), LV_STATE_PRESSED);
    lv_obj_set_style_text_color(button, lv_color_hex(theme().on_danger), 0);
    lv_obj_set_style_border_width(button, 0, 0);
}

// Creates an empty list. The rows are placed by row() and value_row().
lv_obj_t* Widgets::scroll(lv_obj_t* parent, int top, int height, int left, int width) const
{
    auto* list = panel(parent, left, top, width ? width : width_of(parent) - 28, height);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(list, 0, 0);
    lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(list, list_mark);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_width(list, 4, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(list, 2, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(list, lv_color_hex(theme().subtle), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(list, LV_OPA_COVER, LV_PART_SCROLLBAR);
    return list;
}

// Every panel gets its width from panel(), so it is known before LVGL has laid out the page.
int Widgets::width_of(lv_obj_t* parent) const
{
    const int full = lv_display_get_horizontal_resolution(display_);
    return (lv_obj_get_style_width(parent, LV_PART_MAIN) * 480 + full / 2) / full;
}

// Looks for the mark that scroll() leaves.
lv_obj_t* Widgets::find_scroll(lv_obj_t* page)
{
    for (uint32_t index = 0; index < lv_obj_get_child_count(page); ++index) {
        auto* child = lv_obj_get_child(page, static_cast<int32_t>(index));
        if (lv_obj_has_flag(child, list_mark)) return child;
    }
    return nullptr;
}

// A tile across the list with its title on the left.
lv_obj_t* Widgets::row(lv_obj_t* list, int index, const std::string& title, Click action) const
{
    const int width = entry_width(list);
    auto* item = tile(list, 0, index * row_pitch, width, row_height, std::move(action));
    fitting_text(item, title, 14, 12, width - 50, theme().strong, theme().ink);
    text(item, LV_SYMBOL_RIGHT, width - 28, 14, 20, theme().small, theme().subtle);
    return item;
}

// Like row(), with room for a value on the right.
lv_obj_t* Widgets::value_row(lv_obj_t* list, int index, const std::string& title, Click action, int value_width, bool opens) const
{
    const int width = entry_width(list);
    const int right = width - (opens ? 34 : 14);
    auto* item = tile(list, 0, index * row_pitch, width, row_height, std::move(action));
    fitting_text(item, title, 14, 12, right - value_width - 22, theme().strong, theme().ink);
    auto* value = fitting_text(item, "", right - value_width, 12, value_width, theme().body, theme().subtle);
    align_right(value);
    if (opens) text(item, LV_SYMBOL_RIGHT, width - 28, 14, 20, theme().small, theme().subtle);
    return value;
}

// Centers the text in the field, which LVGL does not do by itself.
lv_obj_t* Widgets::entry(lv_obj_t* parent, const std::string& placeholder, int left, int top, int width, int height,
                         int max_length) const
{
    auto* field = lv_textarea_create(parent);
    // One-line mode shrinks the field to its text, so the size comes after it.
    lv_textarea_set_one_line(field, true);
    lv_obj_set_pos(field, x(left), y(top));
    lv_obj_set_size(field, x(width), y(height));
    const auto* font = translator_.font(theme().body);
    lv_obj_set_style_text_font(field, font, 0);
    lv_obj_set_style_pad_hor(field, x(10), 0);
    lv_obj_set_style_pad_ver(field, (y(height) - lv_font_get_line_height(font)) / 2, 0);
    set_background(field, theme().card);
    lv_obj_set_style_bg_opa(field, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(field, theme().radius, 0);
    lv_obj_set_style_border_width(field, 1, 0);
    lv_obj_set_style_border_color(field, lv_color_hex(theme().button_line), 0);
    lv_obj_set_style_border_color(field, lv_color_hex(theme().accent), LV_STATE_FOCUSED);
    set_text_color(field, theme().ink);
    lv_obj_set_style_text_color(field, lv_color_hex(theme().subtle), LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_border_side(field, LV_BORDER_SIDE_LEFT, LV_PART_CURSOR | LV_STATE_FOCUSED);
    lv_obj_set_style_border_width(field, 2, LV_PART_CURSOR | LV_STATE_FOCUSED);
    lv_obj_set_style_border_color(field, lv_color_hex(theme().accent), LV_PART_CURSOR | LV_STATE_FOCUSED);
    lv_textarea_set_max_length(field, max_length);
    lv_textarea_set_placeholder_text(field, translator_.translate(placeholder).c_str());
    return field;
}

// The closed field and the opened list are separate widgets that need the same style.
lv_obj_t* Widgets::dropdown(lv_obj_t* parent, const char* options, int left, int top, int width, int height) const
{
    auto* object = lv_dropdown_create(parent);
    lv_dropdown_set_options(object, options);
    lv_obj_set_pos(object, x(left), y(top));
    lv_obj_set_size(object, x(width), y(height));
    for (auto* part : {object, lv_dropdown_get_list(object)}) {
        lv_obj_set_style_text_font(part, translator_.font(theme().body), 0);
        set_background(part, theme().card);
        lv_obj_set_style_bg_opa(part, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(part, theme().radius, 0);
        lv_obj_set_style_border_width(part, 1, 0);
        lv_obj_set_style_border_color(part, lv_color_hex(theme().button_line), 0);
        lv_obj_set_style_pad_hor(part, x(10), 0);
        lv_obj_set_style_pad_ver(part, y(11), 0);
        set_text_color(part, theme().ink);
    }
    auto* list = lv_dropdown_get_list(object);
    lv_obj_set_style_text_line_space(list, y(20), 0);
    lv_obj_set_style_bg_opa(list, LV_OPA_COVER, LV_PART_SELECTED);
    lv_obj_set_style_bg_color(list, lv_color_hex(theme().card_pressed), LV_PART_SELECTED);
    return object;
}

// Can also be grabbed a little above and below, because it is thin.
lv_obj_t* Widgets::slider(lv_obj_t* parent, int left, int top, int width, int low, int high, int value,
                          std::function<void(int)> on_change) const
{
    auto* object = lv_slider_create(parent);
    lv_obj_set_pos(object, x(left), y(top));
    lv_obj_set_size(object, x(width), y(10));
    lv_obj_set_ext_click_area(object, y(14));
    lv_slider_set_range(object, low, high);
    lv_slider_set_value(object, value, LV_ANIM_OFF);
    for (const auto part : {LV_PART_MAIN, LV_PART_INDICATOR, LV_PART_KNOB}) {
        lv_obj_set_style_radius(object, LV_RADIUS_CIRCLE, part);
        lv_obj_set_style_bg_opa(object, LV_OPA_COVER, part);
        lv_obj_set_style_bg_color(object, lv_color_hex(part == LV_PART_MAIN ? theme().track : theme().accent), part);
    }
    lv_obj_set_style_pad_all(object, y(7), LV_PART_KNOB);
    using Change = std::function<void(int)>;
    lv_obj_add_event_cb(object, [](lv_event_t* event) {
        auto* change = static_cast<Change*>(lv_event_get_user_data(event));
        if (lv_event_get_code(event) == LV_EVENT_DELETE) delete change;
        else if (lv_event_get_code(event) == LV_EVENT_VALUE_CHANGED) {
            (*change)(lv_slider_get_value(static_cast<lv_obj_t*>(lv_event_get_target(event))));
        }
    }, LV_EVENT_ALL, new Change(std::move(on_change)));
    return object;
}

// A bar inside a bar.
lv_obj_t* Widgets::meter(lv_obj_t* parent, int left, int top, int width, int height) const
{
    auto* track = panel(parent, left, top, width, height);
    lv_obj_remove_flag(track, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(track, height / 2, 0);
    set_background(track, theme().track);
    auto* filled = panel(track, 0, 0, 1, height);
    lv_obj_remove_flag(filled, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(filled, height / 2, 0);
    set_background(filled, theme().accent);
    set_meter(track, 0);
    return track;
}

// From 0 to 100.
void Widgets::set_meter(lv_obj_t* meter, int percent)
{
    lv_obj_set_width(lv_obj_get_child(meter, 0), lv_pct(percent < 0 ? 0 : percent > 100 ? 100 : percent));
}

// Large ones get a thicker line.
lv_obj_t* Widgets::spinner(lv_obj_t* parent, int left, int top, int size) const
{
    auto* object = lv_spinner_create(parent);
    lv_spinner_set_anim_params(object, 1200, 80);
    lv_obj_set_pos(object, x(left), y(top));
    lv_obj_set_size(object, y(size), y(size));
    lv_obj_remove_flag(object, LV_OBJ_FLAG_CLICKABLE);
    for (const auto part : {LV_PART_MAIN, LV_PART_INDICATOR}) {
        lv_obj_set_style_arc_width(object, y(size > 30 ? 5 : 3), part);
        lv_obj_set_style_arc_color(object, lv_color_hex(part == LV_PART_MAIN ? theme().track : theme().accent), part);
    }
    return object;
}

// The border is part of the code: phones need the empty space around it.
lv_obj_t* Widgets::qr_code(lv_obj_t* parent, const std::string& content, int left, int top, int size) const
{
    auto* code = lv_qrcode_create(parent);
    lv_qrcode_set_size(code, y(size));
    lv_qrcode_set_dark_color(code, lv_color_black());
    lv_qrcode_set_light_color(code, lv_color_white());
    lv_obj_set_style_border_color(code, lv_color_white(), 0);
    lv_obj_set_style_border_width(code, 5, 0);
    lv_obj_set_pos(code, x(left), y(top));
    lv_qrcode_update(code, content.c_str(), content.size());
    return code;
}

// Connects the keyboard to its fields, so that the check mark, the hide key and a tap on a field all do what people
// expect.
lv_obj_t* Widgets::keyboard(lv_obj_t* parent, int top, int height, std::vector<lv_obj_t*> fields, Click accept) const
{
    auto* keys = lv_keyboard_create(parent);
    // LVGL aligns a keyboard to the bottom, which would add to the position and push it off the screen.
    lv_obj_set_align(keys, LV_ALIGN_TOP_LEFT);
    lv_obj_set_pos(keys, x(14), y(top));
    lv_obj_set_size(keys, x(452), y(height));
    set_background(keys, theme().page);
    lv_obj_set_style_bg_opa(keys, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(keys, lv_color_hex(theme().card), LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(keys, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_text_color(keys, lv_color_hex(theme().ink), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(keys, lv_color_hex(theme().button_pressed), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_set_style_radius(keys, theme().radius, LV_PART_ITEMS);
    lv_obj_set_style_text_font(keys, translator_.font(theme().strong), LV_PART_ITEMS);
    lv_obj_set_style_pad_gap(keys, 3, 0);
    lv_keyboard_set_textarea(keys, fields.front());
    const auto use = [keys](lv_obj_t* field) {
        lv_keyboard_set_textarea(keys, field);
        show(keys, true);
    };
    for (std::size_t index = 0; index < fields.size(); ++index) {
        on_event(fields[index], LV_EVENT_CLICKED, [use, field = fields[index]] { use(field); });
        on_event(fields[index], LV_EVENT_READY, index + 1 < fields.size() ? Click([use, next = fields[index + 1]] { use(next); }) : accept);
    }
    // The key that puts the keyboard away. Tapping a field brings it back.
    on_event(keys, LV_EVENT_CANCEL, [keys] { show(keys, false); });
    return keys;
}

// Disabled widgets look faded and ignore taps.
void Widgets::enable(lv_obj_t* widget, bool enabled)
{
    if (enabled) lv_obj_remove_state(widget, LV_STATE_DISABLED);
    else lv_obj_add_state(widget, LV_STATE_DISABLED);
}

// Hidden widgets take no taps either.
void Widgets::show(lv_obj_t* widget, bool visible)
{
    if (visible) lv_obj_remove_flag(widget, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(widget, LV_OBJ_FLAG_HIDDEN);
}

// Setting a style draws the widget again even when nothing changes, so compare first.
void Widgets::set_background(lv_obj_t* widget, uint32_t color)
{
    const auto value = lv_color_hex(color);
    if (!lv_color_eq(lv_obj_get_style_bg_color(widget, LV_PART_MAIN), value)) lv_obj_set_style_bg_color(widget, value, 0);
}

// Compares first, for the same reason.
void Widgets::set_text_color(lv_obj_t* widget, uint32_t color)
{
    const auto value = lv_color_hex(color);
    if (!lv_color_eq(lv_obj_get_style_text_color(widget, LV_PART_MAIN), value)) lv_obj_set_style_text_color(widget, value, 0);
}

// Also makes the widget react to taps, which labels and panels do not by default.
void Widgets::on_click(lv_obj_t* widget, Click action)
{
    lv_obj_add_flag(widget, LV_OBJ_FLAG_CLICKABLE);
    on_event(widget, LV_EVENT_CLICKED, std::move(action));
}

// Stores the function with the widget. It is copied before it runs, because it may delete the widget it belongs to.
void Widgets::on_event(lv_obj_t* widget, lv_event_code_t code, Click action)
{
    // What to run, and for which event.
    struct Handler {
        lv_event_code_t code;
        Click action;
    };
    lv_obj_add_event_cb(widget, [](lv_event_t* event) {
        auto* handler = static_cast<Handler*>(lv_event_get_user_data(event));
        if (lv_event_get_code(event) == LV_EVENT_DELETE) {
            delete handler;
        } else if (lv_event_get_code(event) == handler->code) {
            // The action may delete this widget, and the handler with it.
            const auto current = handler->action;
            current();
        }
    }, LV_EVENT_ALL, new Handler{code, std::move(action)});
}
