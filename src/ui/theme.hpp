// The colors of the interface, as 0xRRGGBB.

#pragma once

#include <cstdint>

namespace theme {
// Pages, panels and their outlines.
constexpr uint32_t background = 0x101a27;
constexpr uint32_t surface = 0x1d2d40;
constexpr uint32_t surface_disabled = 0x16212f;
constexpr uint32_t border = 0x375069;
constexpr uint32_t border_disabled = 0x233344;
// Text: normal, less important, and on disabled buttons.
constexpr uint32_t ink = 0xf0f5fa;
constexpr uint32_t subtle = 0xaec3d4;
constexpr uint32_t disabled = 0x6b8297;
// Main buttons and good news, warnings, and actions that cannot be taken back.
constexpr uint32_t mint = 0x8ae6ce;
constexpr uint32_t mint_pressed = 0x69cdb5;
constexpr uint32_t amber = 0xffcd80;
constexpr uint32_t red = 0xd6453d;
// Text and bars for things that run out. The red of the buttons is too dark to read on a panel.
constexpr uint32_t coral = 0xff8a80;
constexpr uint32_t red_pressed = 0xa9322b;
}
