// Entry point of the touchscreen application. Reads the command line, opens the display and the touch panel, and runs
// the main loop until the program is told to stop.

#include "app/display.hpp"
#include "app/gallery.hpp"
#include "device/device_indicators.hpp"
#include "device/storage.hpp"
#include "device/system.hpp"
#include "device/wifi.hpp"
#include "notices.hpp"
#include "printer/moonraker.hpp"
#include "ui/ui.hpp"

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <string>
#include <thread>

namespace {
// The main loop polls the printer and refreshes the page this often. LVGL itself runs more often.
using Clock = std::chrono::steady_clock;
constexpr auto refresh_interval = std::chrono::milliseconds(80);
// Set by SIGINT and SIGTERM to end the main loop.
volatile std::sig_atomic_t stopped = 0;

// Where to find the devices and files, with the defaults for the printer.
struct Arguments {
    std::string framebuffer = "/dev/fb0";
    std::string touch;
    std::string socket = "/home/lava/printer_data/comms/moonraker.sock";
    std::string preferences = "/home/lava/printer_data/config/u1-gui-timeout";
    std::string gallery;
    bool power_down = true;
};

// Prints the command line options.
void print_usage()
{
    std::cout << "u1-gui [--fb PATH] [--touch PATH] [--socket PATH] [--preferences PATH] [--no-power-down]\n"
                 "u1-gui --preview DIRECTORY | --licenses | --version | --help\n";
}

// Fills `arguments` from the environment and then from the command line, which wins. Returns an exit status when the
// program should end here, for example after --help.
std::optional<int> parse(int argc, char** argv, Arguments& arguments)
{
    const auto environment = [](const char* key, std::string& target) {
        const char* value = std::getenv(key);
        if (value && *value) target = value;
    };
    environment("LV_LINUX_FBDEV_DEVICE", arguments.framebuffer);
    environment("U1_GUI_TOUCH", arguments.touch);
    for (int index = 1; index < argc; ++index) {
        const std::string option = argv[index];
        if (option == "--help") {
            print_usage();
            return 0;
        }
        if (option == "--licenses") {
            std::cout << license_notices;
            return 0;
        }
        if (option == "--version") {
            std::cout << "u1-gui " U1_GUI_VERSION "\n";
            return 0;
        }
        if (option == "--no-power-down") {
            arguments.power_down = false;
            continue;
        }
        std::string* target = option == "--fb" ? &arguments.framebuffer : option == "--touch" ? &arguments.touch :
                              option == "--socket" ? &arguments.socket : option == "--preferences" ? &arguments.preferences :
                              option == "--preview" ? &arguments.gallery : nullptr;
        if (!target || index + 1 == argc || !argv[index + 1][0]) {
            print_usage();
            return 2;
        }
        *target = argv[++index];
    }
    return {};
}

// Opens the display and the touch panel, creates everything the interface needs, and runs the main loop. LVGL and the
// printer connection share this one thread. Slow work happens in threads of its own.
int run(const Arguments& arguments)
{
    auto* display = app::open_framebuffer(arguments.framebuffer);
    if (!display) {
        std::cerr << "Could not initialize framebuffer " << arguments.framebuffer << "\n";
        return 1;
    }
    lv_indev_t* pointer = nullptr;
    // Also used by the loop below, to get the touch panel back after it dropped out.
    const auto open_touch = [&] {
        pointer = app::open_touch(arguments.touch.empty() ? app::find_touch() : arguments.touch, display);
        if (!pointer) return false;
        // LVGL deletes the device itself when it can no longer be read.
        lv_indev_add_event_cb(pointer, [](lv_event_t* event) {
            *static_cast<lv_indev_t**>(lv_event_get_user_data(event)) = nullptr;
        }, LV_EVENT_DELETE, &pointer);
        return true;
    };
    if (!open_touch()) {
        std::cerr << "Could not open the touch device\n";
        lv_display_delete(display);
        return 1;
    }
    {
        app::DisplayPower power(arguments.framebuffer);
        Moonraker printer(arguments.socket);
        DeviceIndicators indicators;
        Wifi wifi;
        Storage storage;
        System system;
        Ui::Options options;
        options.preferences = arguments.preferences;
        options.wifi = &wifi;
        options.storage = &storage;
        options.system = &system;
        if (arguments.power_down) options.display_power = [&power](bool on) { return power.set(on); };
        Ui ui(display, printer, printer.state(), std::move(options));
        ui.start();
        auto refresh_at = Clock::now();
        auto reopen_at = Clock::now();
        while (!stopped) {
            if (Clock::now() >= refresh_at) {
                printer.poll();
                ui.set_indicators(indicators.snapshot());
                ui.refresh();
                refresh_at = Clock::now() + refresh_interval;
                if (!pointer && Clock::now() >= reopen_at) {
                    open_touch();
                    reopen_at = Clock::now() + std::chrono::seconds(1);
                }
            }
            const auto delay = std::clamp(lv_timer_handler(), 1U, 16U);
            std::this_thread::sleep_for(std::chrono::milliseconds(delay));
        }
    }
    if (pointer) lv_indev_delete(pointer);
    lv_display_delete(display);
    return 0;
}
}

// Sets up LVGL and its clock, then either draws the preview pictures or starts the interface.
int main(int argc, char** argv)
{
    Arguments arguments;
    if (const auto status = parse(argc, argv, arguments)) return *status;
    lv_init();
    lv_tick_set_cb([] {
        return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            Clock::now().time_since_epoch()).count());
    });
    if (!arguments.gallery.empty()) return app::write_gallery(arguments.gallery);
    std::signal(SIGINT, [](int) { stopped = 1; });
    std::signal(SIGTERM, [](int) { stopped = 1; });
    return run(arguments);
}
