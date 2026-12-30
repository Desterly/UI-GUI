// Draws every screen into memory, with sample data in place of a printer, and saves them as pictures.

#include "app/gallery.hpp"

#include "device/system.hpp"
#include "device/wifi.hpp"
#include "ui/print_draft.hpp"
#include "ui/screens/calibration.hpp"
#include "ui/screens/controls.hpp"
#include "ui/screens/device.hpp"
#include "ui/screens/filament.hpp"
#include "ui/screens/files.hpp"
#include "ui/screens/job.hpp"
#include "ui/screens/network.hpp"
#include "ui/screens/service.hpp"
#include "ui/screens/settings.hpp"
#include "ui/screens/spools.hpp"
#include "ui/screens/status.hpp"
#include "ui/screens/timelapse.hpp"
#include "ui/ui.hpp"

// Its C++ part does not compile inside of LVGL. The C functions are enough.
#define LODEPNG_NO_COMPILE_CPP
#include <src/libs/lodepng/lodepng.h>

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {
// The size of the printer's display.
constexpr int width = 480;
constexpr int height = 320;

constexpr const char* sample_file = "Desk Organizer.gcode";

// The spools on the toolheads, and two more on the shelf.
SpoolmanState sample_spools()
{
    SpoolmanState spoolman;
    spoolman.available = spoolman.link_component = spoolman.link_command = true;
    spoolman.connected = true;
    spoolman.generation = 1;
    const auto add = [&spoolman](int id, const char* name, const char* brand, const char* material, uint32_t color, double grams,
                                 const char* last_used) {
        Spool spool;
        spool.id = id;
        spool.name = name;
        spool.brand = brand;
        spool.material = material;
        spool.location = "Shelf 2";
        spool.last_used = spool.touched = last_used;
        spool.color = color;
        spool.grams = grams;
        spool.full_grams = 1000;
        spool.meters = grams / 2.98;
        spool.diameter = 1.75;
        spoolman.spools.push_back(spool);
        spoolman.details[id] = spool;
    };
    add(12, "Galaxy Black", "Prusament", "PLA", 0x23262b, 742, "2026-03-14");
    add(7, "Sand", "Polymaker", "PLA", 0xdcc89c, 268, "2026-03-12");
    add(21, "Cotton White", "Polymaker", "PLA", 0xf4f3eb, 154, "2026-03-09");
    add(16, "Copper", "eSun", "PLA", 0xcb8759, 610, "2026-02-27");
    add(18, "Signal Orange", "Prusament", "PETG", 0xe8641b, 905, "2026-02-20");
    spoolman.details[12].tags = {"04A1B2C3D4E5F6"};
    return spoolman;
}

// An idle printer with four loaded filaments and a few files.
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
    state.homed = "xyz";
    state.position = {135., 135., 40.};
    state.axis_min = {0., 0., 0.};
    state.axis_max = {270., 270., 270.};
    constexpr uint32_t colors[]{0x23262b, 0xdcc89c, 0xf4f3eb, 0xcb8759};
    constexpr const char* vendors[]{"Prusament", "Polymaker", "Polymaker", "eSun"};
    constexpr int spools[]{12, 7, 21, 16};
    for (int index = 0; index < tool_count; ++index) {
        auto& tool = state.tools[index];
        tool.temperature = 25 + index;
        tool.target = 0;
        tool.filament = true;
        tool.nozzle_diameter = .4;
        tool.nozzle_type = "standard";
        tool.place = ToolState::Place::dock;
        tool.pickups = 1840 - 310 * index;
        tool.serviced_pickups = 0;
        auto& filament = state.filament[index];
        filament.material = "PLA";
        filament.vendor = vendors[index];
        filament.loaded = true;
        filament.color = colors[index];
        filament.spool = spools[index];
        state.feeders[index].present = state.feeders[index].automatic = true;
        state.feeders[index].error = "ok";
    }
    state.spoolman = sample_spools();

    state.files = {{sample_file, 18874368, 1773500000}, {"Calibration Cube.gcode", 524288, 1773400000},
                   {"Cable Clips.gcode", 2411724, 1773300000}, {"Spool Adapter.gcode", 1024000, 1773200000},
                   {"Plant Labels.gcode", 3145728, 1773100000}, {".udisk/Phone Stand.gcode", 7340032, 1773000000},
                   {".udisk/Hinge Test.gcode", 1258291, 1772900000}};
    state.files_generation = 1;
    state.file.path = sample_file;
    state.file.slicer = "OrcaSlicer";
    state.file.material = "PLA";
    state.file.seconds = 15120;
    state.file.grams = 86;
    state.file.bed_temperature = 60;
    state.file.used_slots = {0, 1, 3};
    state.file.materials = {"PLA", "PLA", "PLA", "PLA"};
    state.file.colors = {0x202020, 0xd8c8a0, 0xffffff, 0xc98050};
    state.file.nozzles = {.4, .4, .4, .4};
    state.file.nozzle_types = {"standard", "standard", "standard", "standard"};

    state.preferences = {true, false, false, true};
    state.detector = {true, true, true, true};
    state.sensitivity = {"high", "low", "medium", "medium"};
    state.motor_calibration = true;
    state.motor_compensation = true;
    state.maintenance_mode = false;
    state.calibrations[static_cast<int>(Calibration::bed)].state = CalibrationResult::State::passed;
    state.messages = {{31, "Filament ran out on toolhead 2", 525, 1, 2}, {9, "The printer is running out of storage", 531, 0, 1}};
    state.messages_generation = 1;
    state.lan_mode = false;
    state.access_code = "12345678";
    state.clients = 2;
    state.capacity = "21.4 GB free of 28.9 GB";
    state.total_jobs = 128;
    state.total_print_seconds = 1504800;
    state.filter_seconds = 412200;
    state.device_name = "Workshop U1";
    state.firmware_version = "1.1.0";
    state.serial_number = "SAMPLE0001";
    state.timelapses = {{"3", sample_file, "2026-03-14 18:22", "00:24", "", ""}, {"2", "Cable Clips.gcode", "2026-03-12 09:05", "00:11", "", ""},
                        {"1", "Spool Adapter.gcode", "2026-03-09 20:47", "00:15", "", ""}};
    state.timelapses_generation = 1;
    return state;
}

// The same printer in the middle of a print.
void start_printing(PrinterState& state)
{
    state.machine_state = MachineState::printing;
    state.job = "printing";
    state.filename = sample_file;
    state.progress = 43;
    state.elapsed = 6480;
    state.layer = 57;
    state.total_layers = 132;
    state.bed = state.bed_target = 60;
    state.chamber = 36;
    state.fan = 80;
    state.active_tool = extruder_name(1);
    state.tools[0].temperature = 176;
    state.tools[0].target = 175;
    state.tools[1].temperature = 219;
    state.tools[1].target = 220;
    state.tools[1].place = ToolState::Place::carriage;
    const auto object = [&state](const char* name, float left, float front, float right, float back) {
        state.objects.push_back({name, {{left, front}, {right, front}, {right, back}, {left, back}}});
    };
    object("Tray", 30, 40, 150, 130);
    object("Divider 1", 30, 160, 70, 240);
    object("Divider 2", 90, 160, 130, 240);
    object("Pen cup", 180, 90, 240, 150);
    state.current_object = "Tray";
}

// Loading or unloading two toolheads, with the first one done.
void start_feeding(PrinterState& state, FeedingJob::State result, bool unload)
{
    state.feeding.state = result;
    state.feeding.unload = unload;
    state.feeding.tools = {0, 2};
    state.feeding.current = 1;
    state.feeders[2].step = unload ? "unload_doing" : "load_heating";
}

WifiStatus sample_wifi()
{
    WifiStatus status;
    status.available = status.enabled = true;
    status.connected = "Workshop";
    status.compatible = false;
    status.networks = {{"Workshop", WifiSecurity::wpa, -48}, {"Office", WifiSecurity::sae, -61}, {"Guests", WifiSecurity::open, -74}};
    status.saved = {{"Workshop", WifiSecurity::wpa, 0}, {"Home", WifiSecurity::wpa, 0}};
    status.revision = 1;
    return status;
}

// Stands in for the printer's file system: a firmware file and the address of the network interface.
class SampleFiles {
public:
    SampleFiles()
    {
        std::error_code error;
        auto name = (std::filesystem::temp_directory_path(error) / "u1-gui-preview-XXXXXX").string();
        if (error || !mkdtemp(name.data())) return;
        root_ = name;
        const auto firmware = root_ / "userdata/gcodes/firmware";
        std::filesystem::create_directories(firmware, error);
        // The page only lists files that start like this. The size is only claimed, so it takes no space.
        std::ofstream(firmware / "U1_1.2.0.bin", std::ios::binary) << "\x88\x1a\x47\xdf";
        std::filesystem::resize_file(firmware / "U1_1.2.0.bin", 304087040, error);
        std::ofstream(mac_address()) << "02:00:00:12:34:56\n";
    }
    ~SampleFiles()
    {
        std::error_code error;
        if (ready()) std::filesystem::remove_all(root_, error);
    }
    SampleFiles(const SampleFiles&) = delete;
    SampleFiles& operator=(const SampleFiles&) = delete;

    bool ready() const { return !root_.empty(); }
    std::string root() const { return root_.string(); }
    std::string mac_address() const { return (root_ / "address").string(); }

private:
    std::filesystem::path root_;
};

// The topmost label with this text, or null.
lv_obj_t* find_label(lv_obj_t* object, const std::string& text)
{
    for (auto index = static_cast<int32_t>(lv_obj_get_child_count(object)) - 1; index >= 0; --index) {
        if (auto* found = find_label(lv_obj_get_child(object, index), text)) return found;
    }
    // Labels inside LVGL's own widgets have no stored text.
    const bool named = lv_obj_check_type(object, &lv_label_class) && lv_obj_get_user_data(object);
    return named && Widgets::shown_text(object) == text ? object : nullptr;
}

// Saves one picture after another. Each one starts with a new interface and the same printer.
class Gallery {
public:
    // Prepares what the picture shows.
    using Scene = std::function<void(Ui& ui, PrinterState& state)>;

    explicit Gallery(std::filesystem::path directory) : directory_(std::move(directory)), pixels_(width * height)
    {
        display_ = lv_display_create(width, height);
        lv_display_set_color_format(display_, LV_COLOR_FORMAT_XRGB8888);
        lv_display_set_buffers(display_, pixels_.data(), nullptr, pixels_.size() * sizeof(uint32_t), LV_DISPLAY_RENDER_MODE_FULL);
        lv_display_set_flush_cb(display_, [](lv_display_t* target, const lv_area_t*, uint8_t*) { lv_display_flush_ready(target); });
    }
    ~Gallery() { lv_display_delete(display_); }
    Gallery(const Gallery&) = delete;
    Gallery& operator=(const Gallery&) = delete;

    void save(const std::string& name, const Scene& scene)
    {
        PrinterState state = sample_printer();
        Moonraker printer(state);
        Wifi wifi(sample_wifi());
        System system(files_.root());
        Ui::Options options;
        options.wifi = &wifi;
        // Without its own directory it would look at this computer.
        if (files_.ready()) options.system = &system;
        options.mac_address = files_.mac_address();
        Ui ui(display_, printer, state, options);
        ui.start();
        ui.set_indicators({Signal::on, Signal::on, Signal::off});
        scene(ui, state);
        // Once for what the scene changed, and once more for a page or pop-up that this opened.
        for (int pass = 0; pass < 2; ++pass) ui.refresh();
        lv_refr_now(display_);
        if (write(directory_ / (name + ".png"))) return;
        std::cerr << "Could not write " << name << "\n";
        complete_ = false;
    }

    // Taps the button or row with this text, as a finger would.
    void tap(Ui& ui, const std::string& text)
    {
        ui.refresh();
        auto* target = find_label(ui.root(), text);
        while (target && !lv_obj_is_clickable(target)) target = lv_obj_get_parent(target);
        if (target && target != ui.root() && !lv_obj_has_state(target, LV_STATE_DISABLED)) {
            lv_obj_send_event(target, LV_EVENT_CLICKED, nullptr);
            return;
        }
        std::cerr << "There is no \"" << text << "\" to tap\n";
        complete_ = false;
    }

    // Everything was found and written.
    bool complete() const { return complete_; }

private:
    // Uses the PNG library that is a part of LVGL.
    bool write(const std::filesystem::path& path) const
    {
        std::vector<unsigned char> rgb;
        rgb.reserve(pixels_.size() * 3);
        for (const auto pixel : pixels_) {
            for (const int shift : {16, 8, 0}) rgb.push_back(static_cast<unsigned char>(pixel >> shift));
        }
        unsigned char* data = nullptr;
        std::size_t size = 0;
        const bool encoded = lodepng_encode24(&data, &size, rgb.data(), width, height) == 0;
        const std::unique_ptr<unsigned char, decltype(&lv_free)> owner(data, lv_free);
        if (!encoded) return false;
        std::ofstream image(path, std::ios::binary);
        image.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
        image.close();
        return image.good();
    }

    const std::filesystem::path directory_;
    std::vector<uint32_t> pixels_;
    lv_display_t* display_;
    SampleFiles files_;
    bool complete_ = true;
};

// A page that needs no preparation.
template<class Page, class... Args>
Gallery::Scene page(Args... args)
{
    return [args...](Ui& ui, PrinterState&) { ui.open<Page>(args...); };
}

// The same page during a print.
template<class Page, class... Args>
Gallery::Scene page_while_printing(Args... args)
{
    return [args...](Ui& ui, PrinterState& state) {
        start_printing(state);
        ui.open<Page>(args...);
    };
}

std::shared_ptr<PrintDraft> sample_draft(Ui& ui)
{
    auto draft = std::make_shared<PrintDraft>(sample_file, ui.state(), ui.printer());
    draft->update();
    return draft;
}

void save_home(Gallery& gallery)
{
    gallery.save("home", [](Ui&, PrinterState&) {});
    gallery.save("home-messages", page<MessagesScreen>());
    gallery.save("home-messages-none", [](Ui& ui, PrinterState& state) {
        state.messages.clear();
        ui.open<MessagesScreen>();
    });
    gallery.save("home-message", [](Ui& ui, PrinterState& state) { ui.open<MessageScreen>(state.messages.front()); });
    gallery.save("home-printer-status", [](Ui& ui, PrinterState&) { show_printer_status(ui); });
    gallery.save("home-top-cover", [](Ui& ui, PrinterState& state) {
        state.purifier = true;
        ui.open<CoverGuideScreen>();
    });
}

void save_print(Gallery& gallery)
{
    gallery.save("print", page_while_printing<PrintScreen>());
    gallery.save("print-paused", [](Ui& ui, PrinterState& state) {
        start_printing(state);
        state.job = "paused";
        ui.open<PrintScreen>();
    });
    gallery.save("print-complete", [](Ui& ui, PrinterState& state) {
        start_printing(state);
        state.job = "complete";
        state.machine_state = MachineState::idle;
        state.progress = 100;
        state.layer = state.total_layers;
        ui.open<PrintScreen>();
    });
    gallery.save("print-recovery", [&gallery](Ui& ui, PrinterState& state) {
        state.recovery = true;
        state.filename = sample_file;
        gallery.tap(ui, "Not now");
        ui.open<PrintScreen>();
    });
    gallery.save("print-objects", [&gallery](Ui& ui, PrinterState& state) {
        start_printing(state);
        state.excluded = {"Divider 2"};
        ui.open<ObjectsScreen>();
        gallery.tap(ui, "4  Pen cup");
    });
    gallery.save("print-stop", [&gallery](Ui& ui, PrinterState& state) {
        start_printing(state);
        ui.open<PrintScreen>();
        gallery.tap(ui, "Stop");
    });
    gallery.save("print-emergency-stop", [&gallery](Ui& ui, PrinterState& state) {
        start_printing(state);
        ui.open<PrintScreen>();
        gallery.tap(ui, "E-stop");
    });
}

void save_controls(Gallery& gallery)
{
    using Tab = ControlsScreen::Tab;
    gallery.save("control", page<ControlsScreen>());
    gallery.save("control-printing", page_while_printing<ControlsScreen>());
    gallery.save("control-toolheads", page_while_printing<ControlsScreen>(Tab::toolheads));
    gallery.save("control-movement", page<ControlsScreen>(Tab::movement));
    gallery.save("control-toolhead", page<ToolScreen>(0));
    gallery.save("control-toolhead-printing", page_while_printing<ToolScreen>(1));
    gallery.save("control-nozzle", page<NozzleScreen>(0));
    gallery.save("control-fans", page_while_printing<FanScreen>());
    gallery.save("control-fans-top-cover", [](Ui& ui, PrinterState& state) {
        start_printing(state);
        state.assist_fan = 30;
        state.purifier = true;
        state.purifier_inner = 60;
        state.purifier_exhaust = 40;
        state.purifier_mode = 1;
        ui.open<FanScreen>();
    });
    // Two ways to enter a number.
    gallery.save("control-bed-temperature", [&gallery](Ui& ui, PrinterState&) {
        ui.open<ControlsScreen>();
        gallery.tap(ui, "Heated bed");
    });
    gallery.save("control-speed", [&gallery](Ui& ui, PrinterState&) {
        ui.open<ControlsScreen>();
        gallery.tap(ui, "Print speed");
    });
}

void save_filament(Gallery& gallery)
{
    gallery.save("filament", page<FilamentScreen>());
    gallery.save("filament-without-spoolman", [](Ui& ui, PrinterState& state) {
        state.spoolman = {};
        for (auto& filament : state.filament) filament.spool = 0;
        state.filament[2] = {};
        state.filament[2].loaded = false;
        ui.open<FilamentScreen>();
    });
    gallery.save("filament-profile", page<ProfileScreen>(1));
    gallery.save("filament-profile-type", [&gallery](Ui& ui, PrinterState&) {
        ui.open<ProfileScreen>(1);
        gallery.tap(ui, "PLA");
    });
    gallery.save("filament-color", [](Ui& ui, PrinterState&) { ui.open<ColorScreen>(0xcb8759U, [](uint32_t) {}); });
    gallery.save("filament-spoolman", page<SpoolmanScreen>());
    gallery.save("filament-spoolman-new-tag", [](Ui& ui, PrinterState& state) {
        state.filament[3].spool = 0;
        state.filament[3].tag = "04FFEEDDCCBBAA";
        ui.open<SpoolmanScreen>();
    });
    gallery.save("filament-spoolman-unreachable", [](Ui& ui, PrinterState& state) {
        state.spoolman.connected = false;
        ui.open<SpoolmanScreen>();
    });
    gallery.save("filament-spools", page<SpoolsScreen>());
    gallery.save("filament-spool-choice", page<SpoolsScreen>(3));
    gallery.save("filament-spool", page<SpoolScreen>(12, 0));
    gallery.save("filament-load", [&gallery](Ui& ui, PrinterState&) {
        ui.open<FeederScreen>(false);
        gallery.tap(ui, "Toolhead 1");
        gallery.tap(ui, "Toolhead 3");
    });
    gallery.save("filament-unload", page<FeederScreen>(true));
    using State = FeedingJob::State;
    const auto feeding = [&gallery](const char* name, State result, bool unload) {
        gallery.save(name, [result, unload](Ui& ui, PrinterState& state) {
            start_feeding(state, result, unload);
            if (result == State::failed) state.feeding.error = "The filament did not reach the toolhead. Check that it is not stuck.";
            ui.open<FeedingScreen>();
        });
    };
    feeding("filament-loading", State::running, false);
    feeding("filament-loading-failed", State::failed, false);
    feeding("filament-unloading-by-hand", State::waiting_for_hand, true);
    const auto by_hand = [&gallery](const char* name, const char* step) {
        gallery.save(name, [step](Ui& ui, PrinterState& state) {
            if (*step) {
                state.machine_state = MachineState::manual_loading;
                state.feeders[0].step = step;
            }
            ui.open<ManualLoadScreen>();
        });
    };
    by_hand("filament-by-hand-1-prepare", "");
    by_hand("filament-by-hand-2-insert", "manual_sta_prepare_finish");
    by_hand("filament-by-hand-3-extrude", "manual_sta_extrude_finish");
    by_hand("filament-by-hand-4-purge", "manual_sta_flush_finish");
}

// From choosing a file to starting the print.
void save_files(Gallery& gallery)
{
    gallery.save("files", page<FilesScreen>());
    gallery.save("files-usb", page<FilesScreen>(true));
    gallery.save("files-none", [](Ui& ui, PrinterState& state) {
        state.files.clear();
        ui.open<FilesScreen>();
    });
    gallery.save("files-select", [&gallery](Ui& ui, PrinterState&) {
        ui.open<FilesScreen>();
        gallery.tap(ui, "Select");
        gallery.tap(ui, "Cable Clips.gcode");
    });
    gallery.save("files-delete", [&gallery](Ui& ui, PrinterState&) {
        ui.open<FilesScreen>();
        gallery.tap(ui, "Select");
        gallery.tap(ui, "Cable Clips.gcode");
        gallery.tap(ui, "Delete");
    });
    gallery.save("files-job-1-file", page<FileScreen>(std::string(sample_file)));
    gallery.save("files-job-2-filament", [](Ui& ui, PrinterState&) { ui.open<JobFilamentScreen>(sample_draft(ui)); });
    gallery.save("files-job-3-toolheads", [](Ui& ui, PrinterState&) { ui.open<MappingScreen>(sample_draft(ui)); });
    gallery.save("files-job-3-toolheads-choice", [&gallery](Ui& ui, PrinterState&) {
        ui.open<MappingScreen>(sample_draft(ui));
        gallery.tap(ui, "Toolhead 2: PLA");
    });
    gallery.save("files-job-4-options-advanced", [&gallery](Ui& ui, PrinterState&) {
        ui.open<JobOptionsScreen>(sample_draft(ui));
        gallery.tap(ui, "Advanced options");
    });
    gallery.save("files-job-4-options", [](Ui& ui, PrinterState&) { ui.open<JobOptionsScreen>(sample_draft(ui)); });
    gallery.save("files-job-5-question", [&gallery](Ui& ui, PrinterState& state) {
        for (auto& filament : state.filament) filament.material = "PETG";
        ui.open<JobOptionsScreen>(sample_draft(ui));
        gallery.tap(ui, "Print");
    });
}

void save_settings(Gallery& gallery)
{
    gallery.save("settings", page<SettingsScreen>());
    gallery.save("settings-about", page<AboutScreen>());
    gallery.save("settings-certifications", page<CertificationScreen>());
    gallery.save("settings-device-name", page<IdentityScreen>());
    gallery.save("settings-language", page<LanguageScreen>());
    gallery.save("settings-screen-timeout", page<TimeoutScreen>());
    gallery.save("settings-return-to-home", page<ReturnHomeScreen>());
    gallery.save("settings-storage", page<StorageScreen>());
    gallery.save("settings-time-lapse", page<TimelapseScreen>());
    gallery.save("settings-preferences", page<PreferencesScreen>());
    gallery.save("settings-preferences-monitoring", page<MonitoringScreen>());
    gallery.save("settings-lan", page<LanScreen>());

    using Kind = JoinNetworkScreen::Kind;
    gallery.save("settings-wifi", page<NetworkScreen>());
    gallery.save("settings-wifi-saved", page<SavedNetworksScreen>());
    gallery.save("settings-wifi-saved-network", page<JoinNetworkScreen>(Kind::saved, WifiNetwork{"Home", WifiSecurity::wpa, 0}));
    gallery.save("settings-wifi-join", page<JoinNetworkScreen>(Kind::nearby, WifiNetwork{"Office", WifiSecurity::sae, -61}));
    gallery.save("settings-wifi-join-open", page<JoinNetworkScreen>(Kind::nearby, WifiNetwork{"Guests", WifiSecurity::open, -74}));
    gallery.save("settings-wifi-hidden", page<JoinNetworkScreen>(Kind::hidden, WifiNetwork{}));

    gallery.save("settings-firmware", page<FirmwareScreen>());
    gallery.save("settings-firmware-files", [](Ui& ui, PrinterState&) {
        ui.open<FirmwareFilesScreen>([](const std::string&) { return false; });
    });
    gallery.save("settings-firmware-installing", [](Ui& ui, PrinterState& state) {
        state.machine_state = MachineState::upgrading;
        ui.open<FirmwareScreen>();
        Indicators indicators = ui.indicators();
        indicators.update.state = "upgrading";
        indicators.update.percent = 62;
        ui.set_indicators(indicators);
    });

    gallery.save("settings-maintenance", page<MaintenanceScreen>());
    gallery.save("settings-maintenance-usage", page<UsageScreen>());
    gallery.save("settings-maintenance-feeder", page<FeederServiceScreen>());
    gallery.save("settings-maintenance-filter", [](Ui& ui, PrinterState&) { open_filter_guide(ui); });
    gallery.save("settings-maintenance-toolheads-1", [](Ui& ui, PrinterState&) { open_toolhead_guide(ui); });
    gallery.save("settings-maintenance-toolheads-2", [&gallery](Ui& ui, PrinterState&) {
        open_toolhead_guide(ui);
        gallery.tap(ui, "Next");
    });
}

void save_calibration(Gallery& gallery)
{
    using Tasks = std::vector<CalibrationTask>;
    gallery.save("settings-calibration", page<CalibrationScreen>());
    // The bed is probed while the vibration waits.
    const auto run = [](Ui& ui, PrinterState& state) {
        state.calibrations[static_cast<int>(Calibration::bed)].state = CalibrationResult::State::running;
        ui.open<CalibrationRunScreen>(Tasks{CalibrationTask::bed, CalibrationTask::vibration});
        ui.refresh();
        state.machine_state = MachineState::bed_leveling;
        state.bed_probe_state = "probing";
        state.bed_point = 31;
        state.bed_points = 49;
    };
    gallery.save("settings-calibration-running", run);
    gallery.save("settings-calibration-failed", [run](Ui& ui, PrinterState& state) {
        run(ui, state);
        ui.refresh();
        state.machine_state = MachineState::idle;
        state.calibrations[static_cast<int>(Calibration::bed)] = {CalibrationResult::State::failed, "Build plate not detected"};
    });

    const auto offset = [&gallery](const char* name, int cleaned, const char* step) {
        gallery.save(name, [cleaned, step](Ui& ui, PrinterState& state) {
            state.machine_state = MachineState::offset_calibration;
            state.offset_homed = true;
            state.offset_step = step;
            for (int tool = 0; tool < cleaned; ++tool) state.offset_tools[tool].clean = true;
            ui.open<OffsetScreen>();
        });
    };
    gallery.save("settings-calibration-offset-1-start", page<OffsetScreen>());
    offset("settings-calibration-offset-2-clean", 0, "prehoming_completed");
    offset("settings-calibration-offset-3-wipe", 1, "extruder_nozzle_clean");
    offset("settings-calibration-offset-4-measure", 4, "nozzle_clean_completed");
    offset("settings-calibration-offset-5-done", 4, "save_result_completed");

    const auto screws = [&gallery](const char* name, const char* step) {
        gallery.save(name, [step](Ui& ui, PrinterState& state) {
            state.machine_state = MachineState::screw_leveling;
            state.screw_step = step;
            state.screw_point = 2;
            state.screw_adjust = .12;
            ui.open<ScrewsScreen>();
        });
    };
    gallery.save("settings-calibration-leveling-1-start", page<ScrewsScreen>());
    screws("settings-calibration-leveling-2-home", "adjust_start");
    screws("settings-calibration-leveling-3-plate", "adjust_homing_done");
    screws("settings-calibration-leveling-4-reset", "adjust_plate_detected");
    screws("settings-calibration-leveling-5-probe", "adjust_reset_to_initial");
    screws("settings-calibration-leveling-6-tune", "adjust_refpoint_done");
    screws("settings-calibration-leveling-7-adjust", "adjust_wait_manual");
    screws("settings-calibration-leveling-8-done", "adjust_complete");
}

// What can come up over any page.
void save_prompts(Gallery& gallery)
{
    gallery.save("prompt-starting", [](Ui&, PrinterState& state) { state.ready = false; });
    gallery.save("prompt-printer-stopped", [](Ui&, PrinterState& state) {
        state.ready = false;
        state.fault = "Lost communication with MCU 'mcu'";
    });
    gallery.save("prompt-connection-request", [](Ui&, PrinterState& state) {
        state.access_requests = {{"192.168.1.20", "Snapmaker Orca", "Workshop PC"}};
    });
    gallery.save("prompt-recovery", [](Ui&, PrinterState& state) { state.recovery = true; });
    gallery.save("prompt-problem", [](Ui&, PrinterState& state) { state.alerts = {state.messages.front()}; });
    gallery.save("prompt-monitoring", [](Ui& ui, PrinterState& state) {
        start_printing(state);
        state.job = "paused";
        state.alerts = {{1, "Spaghetti was detected. Check the print.", 532, 0, 2}};
        ui.open<PrintScreen>();
    });
    gallery.save("prompt-top-cover", [](Ui& ui, PrinterState& state) {
        // It is there first, and then it is not. Without the introduction for a new one.
        state.purifier = true;
        ui.open<FanScreen>();
        ui.refresh();
        state.purifier = false;
    });
}
}

// Goes through the parts of the menu in turn.
int app::write_gallery(const std::filesystem::path& directory)
{
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error) {
        std::cerr << "Could not create preview directory: " << error.message() << "\n";
        return 1;
    }
    Gallery gallery(directory);
    save_home(gallery);
    save_print(gallery);
    save_controls(gallery);
    save_filament(gallery);
    save_files(gallery);
    save_settings(gallery);
    save_calibration(gallery);
    save_prompts(gallery);
    return gallery.complete() ? 0 : 1;
}
