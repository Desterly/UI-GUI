// The menu on the left of most pages.

#include "ui/menu.hpp"

namespace {
constexpr int item_height = 64;
}

void Menu::build(lv_obj_t* parent, Section current)
{
    auto* bar = make_.panel(parent, 0, 0, width, 320);
    lv_obj_set_style_radius(bar, 0, 0);
    Widgets::set_background(bar, theme().menu);

    struct Entry {
        Section section;
        Glyph glyph;
        const char* title;
    };
    constexpr Entry entries[]{{Section::home, Glyph::home, "Home"}, {Section::control, Glyph::control, "Control"},
                              {Section::filament, Glyph::filament, "Filament"}, {Section::settings, Glyph::settings, "Settings"},
                              {Section::files, Glyph::files, "Files"}};
    int place = 0;
    for (const auto& entry : entries) {
        files_ = add(bar, place++, entry.glyph, entry.title, [this, section = entry.section] { open_(section); });
        const bool open = entry.section == current;
        paint(files_, open ? theme().menu_chosen : theme().menu, theme().card_pressed, open ? theme().ink : theme().subtle);
        if (!open) continue;
        tint_glyph(lv_obj_get_child(files_, 0), theme().accent);
        // Like the hand of a gauge, it points at the open page. It is only as high as the icon, because names can be long.
        auto* hand = make_.panel(files_, 0, 8, 4, 26);
        lv_obj_remove_flag(hand, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_radius(hand, 0, 0);
        Widgets::set_background(hand, theme().accent);
    }
    // In the same place as the files, which are the last entry.
    stop_ = add(bar, place - 1, Glyph::power, "E-stop", emergency_stop_);
    paint(stop_, theme().danger, theme().danger_pressed, theme().on_danger);
    Widgets::show(stop_, false);
}

void Menu::update(bool working)
{
    if (lv_obj_has_flag(stop_, LV_OBJ_FLAG_HIDDEN) != working) return;
    Widgets::show(stop_, working);
    Widgets::show(files_, !working);
}

// An icon with its name below.
lv_obj_t* Menu::add(lv_obj_t* parent, int place, Glyph glyph, const char* title, Click action)
{
    auto* button = make_.panel(parent, 0, place * item_height, width, item_height);
    lv_obj_set_style_radius(button, 0, 0);
    create_glyph(button, glyph, (make_.x(width) - 24) / 2, make_.y(9), theme().subtle);
    auto* label = make_.fitting_text(button, title, 1, 37, width - 2, theme().small, theme().subtle);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    Widgets::on_click(button, std::move(action));
    return button;
}

void Menu::paint(lv_obj_t* button, uint32_t background, uint32_t pressed, uint32_t ink)
{
    Widgets::set_background(button, background);
    lv_obj_set_style_bg_color(button, lv_color_hex(pressed), LV_STATE_PRESSED);
    tint_glyph(lv_obj_get_child(button, 0), ink);
    Widgets::set_text_color(lv_obj_get_child(button, 1), ink);
}
