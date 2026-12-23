// Small icons for the toolbar on Home.

#pragma once

#include "device/device_indicators.hpp"
#include "lvgl.h"

// The icons that can be drawn.
enum class Glyph { bed, chamber, camera, cloud, wifi };

// Creates a 24 x 24 icon. Taps go to what is behind it.
lv_obj_t* create_glyph(lv_obj_t* parent, Glyph glyph, int left, int top);
// Colors an icon by the state of what it stands for.
void tint_glyph(lv_obj_t* icon, Signal signal);
