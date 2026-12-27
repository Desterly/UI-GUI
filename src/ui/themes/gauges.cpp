// The "Gauges" theme: cream and amber on warm brown, like an instrument panel.

#include "ui/theme.hpp"

LV_FONT_DECLARE(font_gauges_small)
LV_FONT_DECLARE(font_gauges_body)
LV_FONT_DECLARE(font_gauges_strong)
LV_FONT_DECLARE(font_gauges_title)
LV_FONT_DECLARE(font_gauges_large)
LV_FONT_DECLARE(font_gauges_huge)

namespace {
Theme describe()
{
    Theme look{};
    look.name = "Gauges";

    look.page = 0x30282a;
    look.menu = 0x1f191b;
    look.card = 0x1f191b;
    look.card_pressed = 0x453a3b;
    look.line = 0x5a4c4c;
    look.track = 0x453a3b;
    look.button = 0x30282a;
    look.button_pressed = 0x54484a;
    look.button_line = 0x8b7a72;
    look.button_line_disabled = 0x54484a;

    look.ink = 0xf6ead6;
    look.subtle = 0xcbb9a4;
    look.disabled = 0x8b7a72;

    look.accent = 0xf2ae3d;
    look.accent_pressed = 0xd18f22;
    look.on_accent = 0x2a1d08;
    look.chosen = 0x4a3820;
    look.menu_chosen = 0x3d3234;
    look.danger = 0xc22f28;
    look.danger_pressed = 0x96211b;
    look.on_danger = 0xffffff;
    look.good = 0x97d7a2;
    look.caution = 0xffdb70;
    look.bad = 0xff9a85;
    look.target = 0xff7a5c;

    look.small = {&font_gauges_small, 15};
    look.body = {&font_gauges_body, 17};
    look.strong = {&font_gauges_strong, 18};
    look.title = {&font_gauges_title, 23};
    look.large = {&font_gauges_large, 33};
    look.huge = {&font_gauges_huge, 42};

    look.radius = 4;
    look.patch_radius = 3;
    return look;
}
}

extern const Theme gauges_theme;
const Theme gauges_theme = describe();
