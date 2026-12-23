// Small icons for the toolbar on Home.

#include "ui/screens/glyphs.hpp"

#include "ui/icons/images.hpp"
#include "ui/theme.hpp"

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
const lv_image_dsc_t bed = describe(icons::radiator);
const lv_image_dsc_t chamber = describe(icons::cube_outline);
const lv_image_dsc_t camera = describe(icons::webcam);
const lv_image_dsc_t cloud = describe(icons::cloud_outline);
const lv_image_dsc_t wifi = describe(icons::wifi);

const lv_image_dsc_t* image_of(Glyph glyph)
{
    switch (glyph) {
    case Glyph::bed: return &bed;
    case Glyph::chamber: return &chamber;
    case Glyph::camera: return &camera;
    case Glyph::cloud: return &cloud;
    case Glyph::wifi: return &wifi;
    }
    return nullptr;
}
}

lv_obj_t* create_glyph(lv_obj_t* parent, Glyph glyph, int left, int top)
{
    auto* icon = lv_image_create(parent);
    lv_image_set_src(icon, image_of(glyph));
    lv_obj_set_pos(icon, left, top);
    lv_obj_remove_flag(icon, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_image_recolor_opa(icon, LV_OPA_COVER, 0);
    lv_obj_set_style_image_recolor(icon, lv_color_hex(theme::subtle), 0);
    return icon;
}

void tint_glyph(lv_obj_t* icon, Signal signal)
{
    const auto color = lv_color_hex(signal == Signal::on ? theme::mint :
                                    signal == Signal::off ? theme::subtle : theme::disabled);
    if (!lv_color_eq(lv_obj_get_style_image_recolor(icon, LV_PART_MAIN), color)) lv_obj_set_style_image_recolor(icon, color, 0);
}
