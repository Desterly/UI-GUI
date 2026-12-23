// Draws the main screens into memory, with sample data in place of a printer, and saves them as pictures.

#include "app/gallery.hpp"

#include "ui/screens/calibration.hpp"
#include "ui/screens/controls.hpp"
#include "ui/screens/device.hpp"
#include "ui/screens/filament.hpp"
#include "ui/screens/files.hpp"
#include "ui/screens/job.hpp"
#include "ui/screens/network.hpp"
#include "ui/screens/settings.hpp"
#include "ui/ui.hpp"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <vector>

namespace {
// The size of the printer's display.
constexpr int width = 480;
constexpr int height = 320;

// An idle printer with four loaded filaments and two files.
PrinterState sample_printer()
{
    PrinterState state;
    state.ready = state.connected = true;
    state.machine_state = MachineState::idle;
    state.bed = 26;
    state.bed_target = 0;
    state.chamber = 28;
    state.speed = 100;
    state.fan = 0;
    state.light = true;
    constexpr uint32_t colors[]{0x151b22, 0xdcc89c, 0xf4f3eb, 0xcb8759};
    for (int index = 0; index < tool_count; ++index) {
        state.tools[index].temperature = 25 + index;
        state.filament[index].material = "PLA";
        state.filament[index].loaded = true;
        state.filament[index].color = colors[index];
    }
    state.files = {{"Calibration Cube.gcode", 524288}, {"Spool Adapter.gcode", 1024000}};
    state.files_generation = 1;
    state.preferences = {true, false, false, true};
    return state;
}

// Writes the pixels as a binary PPM picture, which needs no library.
bool write_image(const std::filesystem::path& path, const std::vector<uint32_t>& pixels)
{
    std::ofstream image(path, std::ios::binary);
    image << "P6\n" << width << " " << height << "\n255\n";
    for (const auto pixel : pixels) {
        const char rgb[]{static_cast<char>(pixel >> 16), static_cast<char>(pixel >> 8), static_cast<char>(pixel)};
        image.write(rgb, sizeof rgb);
    }
    return image.good();
}
}

// Sets up a display that only exists in memory, opens one screen after another and saves what it shows.
int app::write_gallery(const std::filesystem::path& directory)
{
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error) {
        std::cerr << "Could not create preview directory: " << error.message() << "\n";
        return 1;
    }
    std::vector<uint32_t> pixels(width * height);
    auto* display = lv_display_create(width, height);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_XRGB8888);
    lv_display_set_buffers(display, pixels.data(), nullptr, pixels.size() * sizeof(uint32_t), LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, [](lv_display_t* target, const lv_area_t*, uint8_t*) { lv_display_flush_ready(target); });
    bool written = true;
    {
        Moonraker offline("");
        PrinterState state = sample_printer();
        Ui ui(display, offline, state, {});
        ui.start();
        ui.set_indicators({Signal::on, Signal::on, Signal::off});
        const auto capture = [&](const char* name) {
            ui.refresh();
            lv_refr_now(display);
            written = write_image(directory / name, pixels) && written;
            ui.home();
        };
        capture("home.ppm");
        ui.open<SettingsScreen>(); capture("settings.ppm");
        ui.open<ControlsScreen>(); capture("options.ppm");
        ui.open<FilesScreen>(); capture("files.ppm");
        ui.open<FilamentScreen>(); capture("filament.ppm");
        ui.open<PreferencesScreen>(); capture("preferences.ppm");
        ui.open<CalibrationScreen>(); capture("calibration.ppm");
        ui.open<MessagesScreen>(); capture("assistant.ppm");
        ui.open<NetworkScreen>(); capture("wifi.ppm");
        ui.open<OffsetScreen>(); capture("offset.ppm");
        state.machine_state = MachineState::printing;
        state.job = "printing";
        state.filename = "Spool Adapter.gcode";
        state.progress = 43;
        state.elapsed = 1420;
        state.layer = 57;
        state.total_layers = 132;
        ui.open<PrintScreen>(); capture("print.ppm");
    }
    lv_display_delete(display);
    return written ? 0 : 1;
}
