// The screen timeout.

#include "ui/sleeper.hpp"

#include "ui/theme.hpp"
#include "ui/widgets.hpp"

#include <utility>

// `power` can be empty.
Sleeper::Sleeper(lv_display_t* display, const Widgets& widgets, std::function<bool(bool on)> power)
    : display_(display), make_(widgets), power_(std::move(power))
{}

// Never leaves the display dark behind.
Sleeper::~Sleeper()
{
    if (cover_) wake();
}

// Goes by LVGL's own clock for inactivity, which every touch resets.
void Sleeper::update(int timeout_seconds, bool keep_awake)
{
    if (keep_awake) {
        if (cover_) wake();
        lv_display_trigger_activity(display_);
        return;
    }
    if (!cover_ && timeout_seconds &&
        lv_display_get_inactive_time(display_) >= static_cast<uint32_t>(timeout_seconds) * 1000) sleep();
}

// Remote viewers show what is in the framebuffer, even while the panel is off. The text tells them why nothing else is
// there. It goes away again when the panel cannot be switched off, so that the screen is at least black.
void Sleeper::sleep()
{
    // On the top layer, so that a screen change underneath neither removes it nor lights the display.
    cover_ = lv_obj_create(lv_display_get_layer_top(display_));
    lv_obj_remove_style_all(cover_);
    lv_obj_set_size(cover_, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(cover_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(cover_, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(cover_, [](lv_event_t* event) {
        static_cast<Sleeper*>(lv_event_get_user_data(event))->wake();
    }, LV_EVENT_CLICKED, this);
    if (power_) {
        auto* title = make_.text(cover_, "Screen sleeping", 20, 128, 440, &lv_font_montserrat_24, theme::subtle);
        auto* hint = make_.text(cover_, "Tap to wake it", 20, 166, 440, &lv_font_montserrat_16, theme::disabled);
        for (auto* label : {title, hint}) lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        lv_refr_now(display_);
        if (power_(false)) return;
        lv_obj_clean(cover_);
    }
    lv_refr_now(display_);
}

// Counts as activity. Otherwise the display would turn off again right away.
void Sleeper::wake()
{
    lv_display_trigger_activity(display_);
    lv_obj_delete(cover_);
    cover_ = nullptr;
    if (power_) power_(true);
}
