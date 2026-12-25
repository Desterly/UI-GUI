// The gauges: round dials with a scale, and upright ones for what is left on a spool.

#include "ui/widgets.hpp"

#include <algorithm>
#include <cmath>

namespace {
// The scale runs over three quarters of the circle and is open at the bottom.
constexpr int scale_start = 135;
constexpr int scale_sweep = 270;
constexpr int marks = 30;
// Dials up to this size are too small for marks, and get a thicker ring.
constexpr int small_dial = 90;

struct Dial {
    int low;
    int high;
    bool small;
    // Hundredths of the scale. Empty while the value is not known.
    std::optional<int> value;
    std::optional<int> target;
};

struct Level {
    int percent = 0;
    uint32_t color = 0;
};

// Keeps `T` with the widget and deletes it when the widget goes.
template<class T>
void keep(lv_obj_t* object, T* data)
{
    lv_obj_set_user_data(object, data);
    lv_obj_add_event_cb(object, [](lv_event_t* event) {
        delete static_cast<T*>(lv_obj_get_user_data(static_cast<lv_obj_t*>(lv_event_get_target(event))));
    }, LV_EVENT_DELETE, nullptr);
}

// Where `value` is on the scale. Values beyond the ends stay at the ends.
std::optional<int> place(const Dial& dial, std::optional<int> value)
{
    if (!value) return {};
    return (std::clamp(*value, dial.low, dial.high) - dial.low) * 100 / (dial.high - dial.low);
}

void draw_line(lv_layer_t* layer, float x1, float y1, float x2, float y2, int width, uint32_t color)
{
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.p1 = {static_cast<lv_value_precise_t>(x1), static_cast<lv_value_precise_t>(y1)};
    line.p2 = {static_cast<lv_value_precise_t>(x2), static_cast<lv_value_precise_t>(y2)};
    line.width = width;
    line.color = lv_color_hex(color);
    lv_draw_line(layer, &line);
}

// The ring and the marks. The round background is the widget's own.
void draw_dial(lv_event_t* event)
{
    auto* object = static_cast<lv_obj_t*>(lv_event_get_target(event));
    const auto& dial = *static_cast<const Dial*>(lv_obj_get_user_data(object));
    auto* layer = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(object, &area);
    const int radius = lv_area_get_width(&area) / 2;
    const lv_point_t center{area.x1 + radius, area.y1 + radius};

    // A line towards the center, at an angle in degrees.
    const auto spoke = [&](int angle, int from, int to, int width, uint32_t color) {
        const float turn = static_cast<float>(angle) * 3.14159265F / 180;
        const float across = std::cos(turn);
        const float down = std::sin(turn);
        const float x = static_cast<float>(center.x);
        const float y = static_cast<float>(center.y);
        draw_line(layer, x + across * from, y + down * from, x + across * to, y + down * to, width, color);
    };
    if (!dial.small) {
        for (int mark = 0; mark <= marks; ++mark) {
            const bool major = mark % 5 == 0;
            spoke(scale_start + mark * scale_sweep / marks, radius - 7, radius - (major ? 16 : 11), major ? 2 : 1,
                  major ? theme().ink : theme().disabled);
        }
    }

    lv_draw_arc_dsc_t ring;
    lv_draw_arc_dsc_init(&ring);
    ring.center = center;
    ring.radius = static_cast<uint16_t>(dial.small ? radius * 4 / 5 : radius - 18);
    ring.width = dial.small ? radius / 5 : 5;
    ring.start_angle = scale_start;
    ring.end_angle = scale_start + scale_sweep;
    ring.color = lv_color_hex(theme().track);
    lv_draw_arc(layer, &ring);
    if (dial.value.value_or(0) > 0) {
        ring.end_angle = scale_start + *dial.value * scale_sweep / 100;
        ring.color = lv_color_hex(theme().accent);
        lv_draw_arc(layer, &ring);
    }
    if (dial.target) {
        const int outer = dial.small ? radius * 9 / 10 : radius - 4;
        const int inner = dial.small ? radius / 2 : radius - 26;
        spoke(scale_start + *dial.target * scale_sweep / 100, outer, inner, 3, theme().target);
    }
}

// The bar on the left and the marks next to it.
void draw_level(lv_event_t* event)
{
    auto* object = static_cast<lv_obj_t*>(lv_event_get_target(event));
    const auto& level = *static_cast<const Level*>(lv_obj_get_user_data(object));
    auto* layer = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(object, &area);
    const int height = lv_area_get_height(&area);
    const int width = lv_area_get_width(&area);

    lv_draw_rect_dsc_t bar;
    lv_draw_rect_dsc_init(&bar);
    bar.bg_color = lv_color_hex(theme().track);
    lv_area_t box{area.x1, area.y1, area.x1 + width * 5 / 9, area.y2};
    lv_draw_rect(layer, &bar, &box);
    if (level.percent > 0) {
        bar.bg_color = lv_color_hex(level.color);
        box.y1 = area.y2 - std::max(1, height * level.percent / 100) + 1;
        lv_draw_rect(layer, &bar, &box);
    }
    for (int mark = 0; mark <= 10; ++mark) {
        const bool major = mark % 5 == 0;
        const int thickness = major ? 2 : 1;
        const int top = area.y1 + (height - thickness) * mark / 10;
        lv_draw_rect_dsc_t line;
        lv_draw_rect_dsc_init(&line);
        line.bg_color = lv_color_hex(major ? theme().ink : theme().disabled);
        const lv_area_t place{area.x1 + width * 2 / 3, top, area.x1 + (major ? width : width * 6 / 7) - 1, top + thickness - 1};
        lv_draw_rect(layer, &line, &place);
    }
}
}

lv_obj_t* Widgets::dial(lv_obj_t* parent, int left, int top, int size, int low, int high) const
{
    auto* object = panel(parent, left, top, size, size);
    // Round on every display.
    lv_obj_set_size(object, y(size), y(size));
    lv_obj_remove_flag(object, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(object, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(object, 2, 0);
    lv_obj_set_style_border_color(object, lv_color_hex(theme().line), 0);
    keep(object, new Dial{low, high, size <= small_dial, {}, {}});
    lv_obj_add_event_cb(object, draw_dial, LV_EVENT_DRAW_MAIN_END, nullptr);
    return object;
}

// Only draws again when a hand has really moved.
void Widgets::set_dial(lv_obj_t* object, std::optional<int> value, std::optional<int> target)
{
    auto& dial = *static_cast<Dial*>(lv_obj_get_user_data(object));
    value = place(dial, value);
    target = place(dial, target);
    if (dial.value == value && dial.target == target) return;
    dial.value = value;
    dial.target = target;
    lv_obj_invalidate(object);
}

lv_obj_t* Widgets::level(lv_obj_t* parent, int left, int top, int width, int height) const
{
    auto* object = panel(parent, left, top, width, height);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(object, LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(object, 0, 0);
    keep(object, new Level);
    lv_obj_add_event_cb(object, draw_level, LV_EVENT_DRAW_MAIN_END, nullptr);
    return object;
}

void Widgets::set_level(lv_obj_t* object, int percent, uint32_t color)
{
    auto& level = *static_cast<Level*>(lv_obj_get_user_data(object));
    percent = std::clamp(percent, 0, 100);
    if (level.percent == percent && level.color == color) return;
    level = {percent, color};
    lv_obj_invalidate(object);
}
