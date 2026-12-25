// Opens the framebuffer and the touch panel through LVGL's Linux drivers.

#include "app/display.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <vector>
#include <fcntl.h>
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

// Uses the first backlight there is. Switches it on, in case an earlier program was closed while it was off.
DisplayPower::DisplayPower(const std::string& backlights)
{
    std::error_code error;
    for (std::filesystem::directory_iterator it(backlights, error), end; !error && it != end; it.increment(error)) {
        const auto path = it->path() / "bl_power";
        if (std::filesystem::exists(path, error)) switch_ = path.string();
        if (!switch_.empty()) break;
    }
    if (!write(true)) std::fputs("There is no backlight to switch off. A sleeping screen is only drawn black.\n", stderr);
}

// Never leaves the screen dark behind.
DisplayPower::~DisplayPower() { set(true); }

bool DisplayPower::set(bool on)
{
    if (on == on_) return true;
    if (!write(on)) return false;
    on_ = on;
    return true;
}

// The kernel's values are 0 for on and 4 for off. The driver can refuse the value, which only shows after flushing.
bool DisplayPower::write(bool on) const
{
    if (switch_.empty()) return false;
    std::ofstream file(switch_);
    file << (on ? 0 : 4) << std::flush;
    return file.good();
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
