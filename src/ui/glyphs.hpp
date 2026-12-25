// The icons that LVGL's own fonts do not have.

#pragma once

#include "lvgl.h"

#include <cstdint>

// The icons that can be drawn.
enum class Glyph { camera, cloud, wifi, home, control, filament, settings, files, bell, light, power };

// Creates a 24 x 24 icon in this color. Taps go to what is behind it.
lv_obj_t* create_glyph(lv_obj_t* parent, Glyph glyph, int left, int top, uint32_t color);
// Changes the color, if it is another one.
void tint_glyph(lv_obj_t* icon, uint32_t color);
