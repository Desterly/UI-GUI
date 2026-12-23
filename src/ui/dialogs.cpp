// Dialogs: messages, questions, and ways to enter a value.

#include "ui/dialogs.hpp"

#include <algorithm>
#include <memory>
#include <utility>

// Covers the whole page, so that nothing behind the dialog can be tapped.
lv_obj_t* Dialogs::open(lv_opa_t opacity)
{
    if (layer_) return nullptr;
    layer_ = make_.panel(root_, 0, 0, 480, 320);
    Widgets::set_background(layer_, theme::background);
    lv_obj_set_style_bg_opa(layer_, opacity, 0);
    lv_obj_set_style_radius(layer_, 0, 0);
    lv_obj_add_flag(layer_, LV_OBJ_FLAG_CLICKABLE);
    return layer_;
}

// Deletes the dialog with everything in it.
void Dialogs::close()
{
    if (layer_) lv_obj_delete(layer_);
    layer_ = nullptr;
}

// Only moves it when it is not in front already, because moving means drawing it again.
void Dialogs::bring_to_front()
{
    if (layer_ && lv_obj_get_index(layer_) + 1 != static_cast<int32_t>(lv_obj_get_child_count(root_))) {
        lv_obj_move_foreground(layer_);
    }
}

// A darkened page with a titled panel on it.
lv_obj_t* Dialogs::card(const std::string& title, int top, int height)
{
    auto* layer = open();
    if (!layer) return nullptr;
    auto* dialog = make_.panel(layer, 24, top, 432, height);
    make_.heading(dialog, title, 15, 13, 398);
    return dialog;
}

// Closes with a single button.
void Dialogs::inform(const std::string& title, const std::string& message)
{
    auto* dialog = card(title, 40, 240);
    if (!dialog) return;
    make_.text(dialog, message, 15, 54, 398, &lv_font_montserrat_16, theme::subtle, 6);
    make_.button(dialog, "Got it", 14, 184, 404, 43, [this] { close(); }, true);
}

// Declining does nothing.
void Dialogs::confirm(const std::string& title, const std::string& message, const std::string& yes_label, Click yes,
                      const std::string& no_label)
{
    ask(title, message, no_label, [] {}, yes_label, std::move(yes));
}

// Two buttons side by side. The dialog closes before the action runs, so that the action can open another one.
void Dialogs::ask(const std::string& title, const std::string& message, const std::string& no_label, Click no,
                  const std::string& yes_label, Click yes)
{
    auto* dialog = card(title, 50, 220);
    if (!dialog) return;
    make_.text(dialog, message, 15, 54, 398, &lv_font_montserrat_16, theme::subtle, 5);
    make_.button(dialog, no_label, 14, 164, 193, 43, [this, no = std::move(no)] {
        close();
        no();
    });
    make_.button(dialog, yes_label, 219, 164, 199, 43, [this, yes = std::move(yes)] {
        close();
        yes();
    }, true);
}

// Colors the confirming button red, which is the last one on the panel.
void Dialogs::warn(const std::string& title, const std::string& message, const std::string& yes_label, Click yes,
                   const std::string& no_label)
{
    if (layer_) return;
    ask(title, message, no_label, [] {}, yes_label, std::move(yes));
    auto* dialog = lv_obj_get_child(layer_, 0);
    Widgets::warn(lv_obj_get_child(dialog, -1));
}

// A keypad on the right and step buttons on the left. Apply stays disabled while the number is out of range.
void Dialogs::number(const std::string& title, Range range, std::function<void(int)> apply)
{
    auto* dialog = card(title, 14, 292);
    if (!dialog) return;
    // The number as it is typed.
    struct Entry {
        int value;
        // The first key replaces the shown value, like on a calculator.
        bool typing = false;
    };
    const auto entry = std::make_shared<Entry>(Entry{std::clamp(range.value, range.low, range.high)});
    auto* readout = make_.text(dialog, "", 14, 60, 190, &lv_font_montserrat_24, theme::mint);
    const auto limits = std::to_string(range.low) + " - " + std::to_string(range.high) + range.unit;
    auto* limit = make_.text(dialog, limits, 14, 90, 190, &lv_font_montserrat_14, theme::subtle);
    auto* accept = make_.button(dialog, "Apply", 219, 236, 199, 43, [this, entry, apply = std::move(apply)] {
        close();
        apply(entry->value);
    }, true);
    const auto show = [this, entry, readout, limit, accept, range] {
        make_.set(readout, std::to_string(entry->value) + range.unit);
        const bool valid = entry->value >= range.low && entry->value <= range.high;
        Widgets::set_text_color(limit, valid ? theme::subtle : theme::amber);
        Widgets::enable(accept, valid);
    };
    show();
    int row = 0;
    for (const int step : range.steps) {
        for (const int sign : {-1, 1}) {
            const int delta = sign * step;
            make_.button(dialog, (delta > 0 ? "+" : "") + std::to_string(delta), sign < 0 ? 14 : 113, 116 + row * 38, 93, 33,
                         [entry, show, delta, range] {
                *entry = {std::clamp(entry->value + delta, range.low, range.high)};
                show();
            });
        }
        ++row;
    }
    constexpr const char* keys[]{"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", LV_SYMBOL_BACKSPACE};
    for (int key = 0; key < 11; ++key) {
        const int digit = (key + 1) % 10;
        const bool wide = key == 9;
        make_.button(dialog, keys[key], 219 + (key == 10 ? 2 : key % 3) * 67, 50 + key / 3 * 46, wide ? 132 : 65, 41,
                     [entry, show, key, digit] {
            if (key == 10) entry->value /= 10;
            else if (!entry->typing) entry->value = digit;
            else if (entry->value < 1000) entry->value = entry->value * 10 + digit;
            entry->typing = true;
            show();
        });
    }
    make_.button(dialog, "Cancel", 14, 236, 192, 43, [this] { close(); });
}

// A slider with buttons for single steps and common values.
void Dialogs::slide(const std::string& title, Range range, std::function<void(int)> apply)
{
    auto* dialog = card(title, 40, 240);
    if (!dialog) return;
    const auto value = std::make_shared<int>(std::clamp(range.value, range.low, range.high));
    auto* readout = make_.text(dialog, "", 123, 56, 187, &lv_font_montserrat_24, theme::mint);
    lv_obj_set_style_text_align(readout, LV_TEXT_ALIGN_CENTER, 0);
    auto* slider = make_.slider(dialog, 30, 104, 372, range.low, range.high, *value, [this, value, readout, range](int moved) {
        // The ends stay reachable when the range is not a multiple of the step.
        const int stepped = range.low + (moved - range.low + range.step / 2) / range.step * range.step;
        *value = moved >= range.high ? range.high : std::clamp(stepped, range.low, range.high);
        make_.set(readout, std::to_string(*value) + range.unit);
    });
    const auto jump = [this, value, readout, slider, range](int target) {
        *value = std::clamp(target, range.low, range.high);
        lv_slider_set_value(slider, *value, LV_ANIM_OFF);
        make_.set(readout, std::to_string(*value) + range.unit);
    };
    jump(*value);
    make_.button(dialog, "-", 14, 46, 98, 40, [jump, value, range] { jump(*value - range.step); });
    make_.button(dialog, "+", 320, 46, 98, 40, [jump, value, range] { jump(*value + range.step); });
    const int count = static_cast<int>(range.presets.size());
    for (int index = 0; index < count; ++index) {
        const int preset = range.presets[index];
        const int width = (404 - 8 * (count - 1)) / count;
        make_.button(dialog, std::to_string(preset) + range.unit, 14 + index * (width + 8), 133, width, 36,
                     [jump, preset] { jump(preset); });
    }
    make_.button(dialog, "Cancel", 14, 184, 193, 43, [this] { close(); });
    make_.button(dialog, "Apply", 219, 184, 199, 43, [this, value, apply = std::move(apply)] {
        close();
        apply(*value);
    }, true);
}

// Marks the current choice. Long lists scroll.
void Dialogs::choose(const std::string& title, std::vector<Choice> choices)
{
    auto* dialog = card(title, 20, 280);
    if (!dialog) return;
    auto* list = make_.scroll(dialog, 52, 170);
    lv_obj_set_width(list, make_.x(408));
    int index = 0;
    for (auto& choice : choices) {
        auto* item = make_.button(list, "", 0, index++ * 46, 401, 41, [this, pick = std::move(choice.pick)] {
            close();
            pick();
        });
        if (choice.color) {
            auto* swatch = make_.panel(item, 10, 9, 23, 23);
            lv_obj_remove_flag(swatch, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_style_radius(swatch, 6, 0);
            Widgets::set_background(swatch, *choice.color);
        }
        make_.text(item, choice.title, choice.color ? 44 : 12, 11, choice.color ? 316 : 348, &lv_font_montserrat_16,
                   choice.selected ? theme::mint : theme::ink);
        if (choice.selected) make_.text(item, LV_SYMBOL_OK, 370, 12, 24, &lv_font_montserrat_14, theme::mint);
    }
    make_.button(dialog, "Cancel", 14, 228, 404, 40, [this] { close(); });
}
