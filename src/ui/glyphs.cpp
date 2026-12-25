// Icons that are part of the program.

#include "ui/glyphs.hpp"

#include "ui/icons/images.hpp"

namespace {
// Describes an icon to LVGL. It holds only opacity, so that it can have any color.
constexpr lv_image_dsc_t describe(const uint8_t (&pixels)[icons::size * icons::size])
{
    lv_image_dsc_t image{};
    image.header.magic = LV_IMAGE_HEADER_MAGIC;
    image.header.cf = LV_COLOR_FORMAT_A8;
    image.header.w = icons::size;
    image.header.h = icons::size;
    image.header.stride = icons::size;
    image.data_size = sizeof pixels;
    image.data = pixels;
    return image;
}

// LVGL keeps a pointer to the description, so these have to stay.
const lv_image_dsc_t camera = describe(icons::webcam);
const lv_image_dsc_t cloud = describe(icons::cloud_outline);
const lv_image_dsc_t wifi = describe(icons::wifi);
const lv_image_dsc_t home = describe(icons::home_outline);
const lv_image_dsc_t control = describe(icons::tune_vertical);
const lv_image_dsc_t filament = describe(icons::album);
const lv_image_dsc_t settings = describe(icons::cog_outline);
const lv_image_dsc_t files = describe(icons::file_outline);
const lv_image_dsc_t bell = describe(icons::bell_outline);
const lv_image_dsc_t light = describe(icons::lightbulb_outline);
const lv_image_dsc_t power = describe(icons::power);

const lv_image_dsc_t* image_of(Glyph glyph)
{
    switch (glyph) {
    case Glyph::camera: return &camera;
    case Glyph::cloud: return &cloud;
    case Glyph::wifi: return &wifi;
    case Glyph::home: return &home;
    case Glyph::control: return &control;
    case Glyph::filament: return &filament;
    case Glyph::settings: return &settings;
    case Glyph::files: return &files;
    case Glyph::bell: return &bell;
    case Glyph::light: return &light;
    case Glyph::power: return &power;
    }
    return nullptr;
}
}

lv_obj_t* create_glyph(lv_obj_t* parent, Glyph glyph, int left, int top, uint32_t color)
{
    auto* icon = lv_image_create(parent);
    lv_image_set_src(icon, image_of(glyph));
    lv_obj_set_pos(icon, left, top);
    lv_obj_remove_flag(icon, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_image_recolor_opa(icon, LV_OPA_COVER, 0);
    lv_obj_set_style_image_recolor(icon, lv_color_hex(color), 0);
    return icon;
}

void tint_glyph(lv_obj_t* icon, uint32_t color)
{
    const auto value = lv_color_hex(color);
    if (!lv_color_eq(lv_obj_get_style_image_recolor(icon, LV_PART_MAIN), value)) lv_obj_set_style_image_recolor(icon, value, 0);
}
