// Access to the display hardware: the framebuffer, the backlight, and the touch device.

#pragma once

#include "lvgl.h"

#include <string>

namespace app {
// Opens the Linux framebuffer that LVGL draws to. Returns null if it cannot be used.
lv_display_t* open_framebuffer(const std::string& path);

// Switches the backlight off and on. The panel itself stays powered, because the touch controller can go to sleep
// together with it, and then no tap would ever wake the screen again.
class DisplayPower {
public:
    // `backlights` is the directory in which the kernel lists them.
    explicit DisplayPower(const std::string& backlights = "/sys/class/backlight");
    ~DisplayPower();
    DisplayPower(const DisplayPower&) = delete;
    DisplayPower& operator=(const DisplayPower&) = delete;
    // Returns whether the backlight is in that state now.
    bool set(bool on);

private:
    bool write(bool on) const;

    // The file that switches the backlight. Empty if there is none.
    std::string switch_;
    bool on_ = true;
};

// The first touch device, or /dev/input/event0 if none is recognized.
std::string find_touch();
// Opens a touch device and scales its coordinates to `display`. Returns null if it cannot be opened.
lv_indev_t* open_touch(const std::string& path, lv_display_t* display);
}
