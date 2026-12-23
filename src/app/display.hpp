// Access to the display hardware: the framebuffer, the power of the panel, and the touch device.

#pragma once

#include "lvgl.h"

#include <string>

namespace app {
// Opens the Linux framebuffer that LVGL draws to. Returns null if it cannot be used.
lv_display_t* open_framebuffer(const std::string& path);

// Switches the panel behind a framebuffer off and on.
class DisplayPower {
public:
    explicit DisplayPower(const std::string& framebuffer);
    ~DisplayPower();
    DisplayPower(const DisplayPower&) = delete;
    DisplayPower& operator=(const DisplayPower&) = delete;
    // Does nothing when the panel is already in that state.
    void set(bool on);

private:
    int fd_;
    bool on_ = true;
};

// The first touch device, or /dev/input/event0 if none is recognized.
std::string find_touch();
// Opens a touch device and scales its coordinates to `display`. Returns null if it cannot be opened.
lv_indev_t* open_touch(const std::string& path, lv_display_t* display);
}
