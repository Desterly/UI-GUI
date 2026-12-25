// The screen timeout.

#pragma once

#include "lvgl.h"

#include <functional>

class Widgets;

// Turns the display off after a time without touches. The next tap only wakes it.
class Sleeper {
public:
    // power(false) switches the backlight off, and returns whether that worked. If not, the screen is only drawn black.
    Sleeper(lv_display_t* display, const Widgets& widgets, std::function<bool(bool on)> power);
    ~Sleeper();
    Sleeper(const Sleeper&) = delete;
    Sleeper& operator=(const Sleeper&) = delete;

    // 0 seconds keeps the display on. So does `keep_awake`, which also wakes it.
    void update(int timeout_seconds, bool keep_awake = false);
    // The display is off, or black.
    bool asleep() const { return cover_; }

private:
    void sleep();
    void wake();

    lv_display_t* display_;
    const Widgets& make_;
    std::function<bool(bool on)> power_;
    // Covers the page while asleep, and catches the tap that wakes the display.
    lv_obj_t* cover_ = nullptr;
};
