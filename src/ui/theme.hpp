// What a theme decides: colors, fonts and corners. Pages only name the role of a color or font, such as "accent" or
// "title", so that they look right in every theme.
//
// To add a theme, describe it in a file like themes/gauges.cpp, and list it in theme.cpp and CMakeLists.txt.

#pragma once

#include "lvgl.h"

#include <cstdint>
#include <vector>

// A font in one size. The size is needed to find a font that looks the same for other alphabets.
struct Face {
    const lv_font_t* font;
    int pixels;
};

// Colors are 0xRRGGBB.
struct Theme {
    const char* name;

    // The page, the menu next to it, and the panels on it.
    uint32_t page;
    uint32_t menu;
    uint32_t card;
    uint32_t card_pressed;
    // Outlines of dials and dialogs, and the empty part of dials and bars.
    uint32_t line;
    uint32_t track;
    // Buttons that are not the main one.
    uint32_t button;
    uint32_t button_pressed;
    uint32_t button_line;
    uint32_t button_line_disabled;

    // Text: normal, less important, and on what cannot be used now.
    uint32_t ink;
    uint32_t subtle;
    uint32_t disabled;

    // The main button and the hand of a dial. `on_accent` is for text on it. A page is easiest to read when only one
    // thing on it is filled with this color.
    uint32_t accent;
    uint32_t accent_pressed;
    uint32_t on_accent;
    // Behind the chosen one of several options, and behind the open page in the menu. Both are also marked with a line
    // in the accent color, so that they do not look like something to press.
    uint32_t chosen;
    uint32_t menu_chosen;
    // Actions that cannot be taken back.
    uint32_t danger;
    uint32_t danger_pressed;
    uint32_t on_danger;
    // Text about something that is fine, that needs attention, and that is almost used up.
    uint32_t good;
    uint32_t caution;
    uint32_t bad;
    // The mark on a dial that shows where a heater should get to.
    uint32_t target;

    // From small to large. The first four need the letters of all languages with a Latin alphabet, and the symbols
    // of LVGL as their fallback. The last two only show numbers and units.
    Face small;
    Face body;
    Face strong;
    Face title;
    Face large;
    Face huge;

    // How round the corners of panels and buttons are, and those of small patches of color.
    int radius;
    int patch_radius;
};

// The theme in use.
const Theme& theme();
// Takes effect for everything that is drawn from now on. Ui::rebuild() draws the open page again.
void use_theme(const Theme& next);
// All themes there are. The first one is the default.
const std::vector<const Theme*>& themes();

// Black or white, whichever is easier to read on this color. For filament colors, which no theme decides.
uint32_t readable_on(uint32_t color);
