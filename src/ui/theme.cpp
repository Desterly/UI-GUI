// The list of themes, and the one in use.

#include "ui/theme.hpp"

extern const Theme gauges_theme;

namespace {
// Pages are drawn by one thread, so this needs no protection.
const Theme* current = &gauges_theme;
}

const Theme& theme() { return *current; }

void use_theme(const Theme& next) { current = &next; }

const std::vector<const Theme*>& themes()
{
    static const std::vector<const Theme*> all{&gauges_theme};
    return all;
}

// Weighs the channels by how bright they look.
uint32_t readable_on(uint32_t color)
{
    const auto red = (color >> 16) & 255;
    const auto green = (color >> 8) & 255;
    const auto blue = color & 255;
    return red * 299 + green * 587 + blue * 114 >= 145000 ? 0x141414 : 0xffffff;
}
