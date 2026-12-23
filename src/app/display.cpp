// Opens the framebuffer and the touch panel through LVGL's Linux drivers.

#include "app/display.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <vector>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace {
// The lowest and highest coordinates that a touch device can report.
struct TouchRange {
    input_absinfo horizontal{};
    input_absinfo vertical{};
};

// Asks a device for its coordinate range. Returns nothing for devices that are not a touch panel, which is also how
// find_touch() recognizes one.
std::optional<TouchRange> touch_range(const std::string& path)
{
    const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return {};
    TouchRange range;
    const auto read = [fd, &range](int x, int y) {
        return ioctl(fd, EVIOCGABS(x), &range.horizontal) >= 0 && ioctl(fd, EVIOCGABS(y), &range.vertical) >= 0;
    };
    const bool found = read(ABS_MT_POSITION_X, ABS_MT_POSITION_Y) || read(ABS_X, ABS_Y);
    close(fd);
    return found ? std::optional<TouchRange>{range} : std::nullopt;
}
}

namespace app {
// Creates the LVGL display and connects it to the framebuffer. The display is deleted again if that fails.
lv_display_t* open_framebuffer(const std::string& path)
{
    auto* display = lv_linux_fbdev_create();
    if (!display) return nullptr;
    if (lv_linux_fbdev_set_file(display, path.c_str()) == LV_RESULT_OK) return display;
    lv_display_delete(display);
    return nullptr;
}

// Keeps the framebuffer open for as long as its power may have to change.
DisplayPower::DisplayPower(const std::string& framebuffer) : fd_(open(framebuffer.c_str(), O_RDWR | O_CLOEXEC)) {}

// Never leaves the panel dark behind.
DisplayPower::~DisplayPower()
{
    set(true);
    if (fd_ >= 0) close(fd_);
}

// Uses the framebuffer's blanking call. `on_` only changes when the driver accepted it.
void DisplayPower::set(bool on)
{
    if (on == on_ || fd_ < 0) return;
    if (ioctl(fd_, FBIOBLANK, on ? FB_BLANK_UNBLANK : FB_BLANK_POWERDOWN) == 0) {
        on_ = on;
        return;
    }
    // Drivers without blanking keep the black screen that is already drawn.
    std::perror("Could not switch the display");
}

// Goes through the input devices in order and picks the first that reports touch coordinates.
std::string find_touch()
{
    std::vector<std::string> paths;
    std::error_code error;
    for (std::filesystem::directory_iterator it("/dev/input", error), end; !error && it != end; it.increment(error)) {
        if (it->path().filename().string().rfind("event", 0) == 0) paths.push_back(it->path().string());
    }
    std::sort(paths.begin(), paths.end());
    const auto found = std::find_if(paths.begin(), paths.end(), [](const auto& path) { return touch_range(path).has_value(); });
    return found == paths.end() ? "/dev/input/event0" : *found;
}

// Creates the LVGL input device and tells it the panel's coordinate range.
lv_indev_t* open_touch(const std::string& path, lv_display_t* display)
{
    auto* pointer = lv_evdev_create(LV_INDEV_TYPE_POINTER, path.c_str());
    if (!pointer) return nullptr;
    lv_indev_set_display(pointer, display);
    // The LVGL driver reads multi-touch events but only detects the range of ABS_X and ABS_Y.
    if (const auto range = touch_range(path)) {
        lv_evdev_set_calibration(pointer, range->horizontal.minimum, range->vertical.minimum,
                                 range->horizontal.maximum, range->vertical.maximum);
    }
    return pointer;
}
}
