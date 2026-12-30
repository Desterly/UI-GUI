// Tests of the pages. They open real pages on a display that only exists in memory, tap their buttons by name, and
// look at what is shown and what is sent.

#include "app/gallery.hpp"
#include "check.hpp"
#include "device/storage.hpp"
#include "fake_root.hpp"
#include "mock_printer.hpp"
#include "ui/screens/calibration.hpp"
#include "ui/screens/controls.hpp"
#include "ui/screens/device.hpp"
#include "ui/screens/filament.hpp"
#include "ui/screens/files.hpp"
#include "ui/screens/home.hpp"
#include "ui/screens/job.hpp"
#include "ui/screens/network.hpp"
#include "ui/screens/service.hpp"
#include "ui/screens/settings.hpp"
#include "ui/screens/spools.hpp"
#include "ui/screens/timelapse.hpp"
#include "ui/ui.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <unistd.h>

namespace {
constexpr int width = 480;
constexpr int height = 320;
// What is on the display.
std::vector<uint32_t> pixels(width * height);

// The text of a label. Empty for any other widget.
std::string label_text(lv_obj_t* object)
{
    // Labels inside LVGL's own widgets have no stored text.
    return lv_obj_check_type(object, &lv_label_class) && lv_obj_get_user_data(object) ? Widgets::shown_text(object) : "";
}

// Calls `action` for a widget and everything inside it.
void visit(lv_obj_t* object, const std::function<void(lv_obj_t*)>& action)
{
    action(object);
    for (uint32_t index = 0; index < lv_obj_get_child_count(object); ++index) visit(lv_obj_get_child(object, index), action);
}

// The whole interface, connected to a printer that is played by the test.
struct Fixture {
    MockPrinter mock;
    Moonraker printer{mock.path()};
    lv_display_t* display;
    std::unique_ptr<Ui> ui;
    std::vector<bool> power;
    // Whether the panel can be switched off and on.
    bool power_works = true;

    // `connect` waits until the printer is ready. Paths of a real printer are taken out, so that a test never reads
    // them.
    explicit Fixture(Ui::Options options = {}, bool connect = true)
    {
        display = lv_display_create(width, height);
        lv_display_set_color_format(display, LV_COLOR_FORMAT_XRGB8888);
        lv_display_set_buffers(display, pixels.data(), nullptr, pixels.size() * 4, LV_DISPLAY_RENDER_MODE_FULL);
        lv_display_set_flush_cb(display, [](lv_display_t* target, const lv_area_t*, uint8_t*) { lv_display_flush_ready(target); });
        if (options.translations.find("/home/lava") == 0) options.translations.clear();
        options.display_power = [this](bool on) { power.push_back(on); return power_works; };
        ui = std::make_unique<Ui>(display, printer, printer.state(), std::move(options));
        ui->start();
        if (connect && !run_until(mock, printer, [this] { return printer.state().ready; }, 5, [this] { ui->refresh(); })) {
            throw std::runtime_error("The printer never became ready");
        }
        settle();
        mock.mark();
    }
    // The interface goes before the display that it draws on.
    ~Fixture()
    {
        ui.reset();
        lv_display_delete(display);
    }
    // Lets everything run for a moment, and draws the page.
    void settle(double seconds = .05)
    {
        run_for(mock, printer, seconds, [this] { ui->refresh(); });
        lv_refr_now(display);
    }
    // Sends a status update and shows its effect.
    void status(const std::string& json)
    {
        mock.status(json);
        settle();
    }
    // The topmost label with this text. A `*` at the end matches the start only.
    lv_obj_t* find(const std::string& text)
    {
        const bool prefix = text.back() == '*';
        const auto wanted = prefix ? text.substr(0, text.size() - 1) : text;
        lv_obj_t* found = nullptr;
        visit(ui->root(), [&](lv_obj_t* object) {
            const auto shown = label_text(object);
            if (!shown.empty() && (prefix ? shown.rfind(wanted, 0) == 0 : shown == wanted)) found = object;
        });
        return found;
    }
    // The page says this somewhere.
    bool shows(const std::string& text) { return find(text) != nullptr; }
    // The button with this text cannot be tapped.
    bool disabled(const std::string& text) { return lv_obj_has_state(lv_obj_get_parent(find(text)), LV_STATE_DISABLED); }
    // Taps the button with this text. Fails the test if there is none, or if it is disabled.
    void tap(const std::string& text)
    {
        auto* label = find(text);
        if (!label) throw std::runtime_error("Nothing says \"" + text + "\" on:\n" + dump());
        auto* button = lv_obj_get_parent(label);
        if (lv_obj_has_state(button, LV_STATE_DISABLED)) throw std::runtime_error("\"" + text + "\" is disabled");
        lv_obj_send_event(button, LV_EVENT_CLICKED, nullptr);
        settle(.02);
    }
    // Answers yes in the open dialog, whatever its button says.
    void accept()
    {
        auto* layer = lv_obj_get_child(ui->root(), -1);
        auto* card = lv_obj_get_child(layer, 0);
        CHECK(lv_obj_get_width(layer) == width && card);
        lv_obj_send_event(lv_obj_get_child(card, -1), LV_EVENT_CLICKED, nullptr);
        settle(.02);
    }
    // The back button, which is in the first row of the page. The main pages have none, so there it is the way home.
    void back()
    {
        lv_obj_t* arrow = nullptr;
        lv_obj_update_layout(ui->root());
        visit(ui->root(), [&](lv_obj_t* object) {
            if (label_text(object) != LV_SYMBOL_LEFT) return;
            lv_area_t area;
            lv_obj_get_coords(object, &area);
            if (area.y2 < 50) arrow = object;
        });
        if (arrow) lv_obj_send_event(lv_obj_get_parent(arrow), LV_EVENT_CLICKED, nullptr);
        else menu("Home");
        settle(.02);
    }
    // Taps an entry of the menu, which is the first thing on the display.
    void menu(const std::string& title)
    {
        lv_obj_t* entry = nullptr;
        visit(lv_obj_get_child(ui->root(), 0), [&](lv_obj_t* object) {
            if (label_text(object) == title) entry = lv_obj_get_parent(object);
        });
        CHECK(entry && !lv_obj_is_hidden(entry));
        lv_obj_send_event(entry, LV_EVENT_CLICKED, nullptr);
        settle(.02);
    }
    // Whether the menu offers this now.
    bool offers(const std::string& title) { return !lv_obj_is_hidden(lv_obj_get_parent(find(title))); }
    // Every text on the page, for the message of a failed test.
    std::string dump()
    {
        std::string all;
        visit(ui->root(), [&](lv_obj_t* object) {
            if (const auto text = label_text(object); !text.empty()) all += "  [" + text + "]\n";
        });
        return all;
    }
    // Opens the file list and picks a file.
    void open_file(const std::string& name = "a.gcode")
    {
        ui->open<FilesScreen>();
        settle();
        tap(name);
        settle();
    }
    // Saves the page as a picture, if U1_GUI_SCREENSHOTS names a directory.
    void screenshot(const std::string& name)
    {
        const char* directory = std::getenv("U1_GUI_SCREENSHOTS");
        if (!directory) return;
        lv_refr_now(display);
        std::ofstream image(std::string(directory) + "/" + name + ".ppm", std::ios::binary);
        image << "P6\n" << width << " " << height << "\n255\n";
        for (const auto pixel : pixels) {
            const char rgb[]{static_cast<char>(pixel >> 16), static_cast<char>(pixel >> 8), static_cast<char>(pixel)};
            image.write(rgb, sizeof rgb);
        }
    }
};
}

TEST(tool_mapping_survives_going_back)
{
    Fixture f;
    f.open_file();
    f.tap("Next");
    CHECK(f.shows("Toolhead 1: PLA Matte"));
    f.tap("Filament 1");
    f.tap("Toolhead 3: PA-CF");
    CHECK(f.shows("Toolhead 3: PA-CF"));
    CHECK(!f.shows("Sending request..."));
    f.tap("Next");
    CHECK(f.shows("Print preferences"));
    f.back();
    f.back();
    f.tap("Next");
    CHECK(f.shows("Toolhead 3: PA-CF"));
}

TEST(filaments_are_matched_and_checked)
{
    Fixture f;
    f.status(R"({"extruder1": {"nozzle_diameter": 0.6, "nozzle_volume_type": "high_flow"}, "print_task_config": {"filament_exist": [true, true, true, false]}})");
    f.mock.answer("server.files.metadata", R"({"slicer": "Orca", "filament_used_mm": [100, 200, 5], "filament_type": "PETG;PLA;ASA",
        "filament_colour": "#F5F4EB;#112233;#FF0000", "nozzle_diameter_list": [0.4, 0.4, 0.4, 0.4], "filament_volume_type": ["Standard", "Standard", "Standard"],
        "filament_weight_total": 12.4, "estimated_time": 5000})");
    f.open_file();
    CHECK(f.shows("Takes about 1 h 23 min"));
    f.screenshot("file-detail");
    f.tap("Next");
    // The loaded PETG is in the second toolhead and the PLA in the first.
    CHECK(f.shows("Toolhead 2: PETG"));
    CHECK(f.shows("Toolhead 1: PLA Matte"));
    CHECK(f.shows("Sliced for a 0.4 mm nozzle, installed 0.6 mm"));
    CHECK(f.shows("Sliced for ASA, loaded PA-CF"));
    f.screenshot("mapping");
    f.tap("Filament 3: ASA");
    f.screenshot("mapping-choose");
    f.tap("Toolhead 4: No filament loaded");
    f.tap("Next");
    f.tap("Print");
    CHECK(f.shows("Cannot print yet"));
    CHECK(f.shows("Filament 3: No filament loaded"));
    f.tap("Got it");
    f.back();
    f.tap("Filament 3: ASA");
    f.tap("Toolhead 3: PA-CF");
    f.tap("Next");
    f.tap("Print");
    CHECK(f.shows("Print anyway?"));
    f.screenshot("print-anyway");
    f.tap("Print anyway");
    f.settle();
    CHECK_EQUAL(f.mock.count("server.files.start_local_print"), 1U);
}

TEST(unknown_filament_is_named_before_printing)
{
    Fixture f;
    f.status(R"({"print_task_config": {"filament_exist": [true, true, true, true], "filament_type": ["PLA", "NONE", "PA-CF", "PLA"],
                 "filament_vendor": ["PolyTerra", "NONE", "Bambu", "Snapmaker"], "filament_sub_type": ["Matte", "NONE", "NONE", "Silk"]}})");
    f.mock.answer("server.files.metadata", R"({"filament_used_mm": [100, 200], "filament_type": "PLA;ASA"})");
    f.open_file();
    f.tap("Next");
    CHECK(f.shows("Filament not recognized"));
    f.screenshot("filament-unknown");
    f.tap("Edit now");
    CHECK(f.shows("Unknown") && f.shows("Tap to edit"));
    f.screenshot("job-filament");
    f.tap("Toolhead 2");
    CHECK(f.shows("Filament details"));
    f.tap("PLA");
    f.tap("ASA");
    f.tap("Save");
    f.settle();
    CHECK(f.mock.scripts().back().find("CONFIG_EXTRUDER=1 VENDOR='Generic' FILAMENT_TYPE='ASA'") != std::string::npos);
    f.status(R"({"print_task_config": {"filament_type": ["PLA", "ASA", "PA-CF", "PLA"]}})");
    f.back();
    f.tap("Next");
    CHECK(f.shows("Toolhead 2: ASA"));
    f.screenshot("mapping-edit");
    // A choice by hand survives another visit, and the other filaments follow what is loaded.
    f.tap("Filament 1: PLA");
    f.tap("Toolhead 4: PLA Silk");
    f.tap("Edit filament");
    CHECK(f.shows("Edit filament"));
    f.status(R"({"print_task_config": {"filament_type": ["ASA", "PETG", "PA-CF", "PLA"]}})");
    f.tap("Next");
    CHECK(f.shows("Toolhead 4: PLA Silk"));
    CHECK(f.shows("Toolhead 1: ASA Matte"));
    // Skipping is possible too.
    f.status(R"({"print_task_config": {"filament_type": ["ASA", "NONE", "PA-CF", "PLA"]}})");
    f.ui->home();
    f.settle();
    f.open_file();
    f.tap("Next");
    f.tap("Skip");
    CHECK(f.ui->is_open<MappingScreen>() && !f.ui->is_open<JobFilamentScreen>());
}

TEST(a_new_top_cover_is_introduced_once)
{
    const std::string preferences = "/tmp/u1-gui-test-cover";
    std::filesystem::remove(preferences + ".options");
    const auto options = [&] {
        Ui::Options result;
        result.preferences = preferences;
        return result;
    };
    const auto cover = [](Fixture& f, bool on) {
        f.status(std::string(R"({"purifier": {"power_detected": )") + (on ? "true" : "false") + R"(, "mode": 0, "inner_fan": {"speed": 0}, "exhaust_fan": {"speed": 0}}})");
        f.settle();
    };
    {
        Fixture f(options());
        // Not over another page, and not during a job.
        f.ui->open<SettingsScreen>();
        cover(f, true);
        CHECK(!f.ui->is_open<CoverGuideScreen>());
        f.ui->home();
        f.settle();
        CHECK(f.ui->is_open<CoverGuideScreen>());
        // Taking it off again closes the guide without marking it as seen.
        cover(f, false);
        CHECK(!f.ui->is_open<CoverGuideScreen>());
        CHECK(f.shows("The top cover was disconnected. Connect it again before you go on, for the best print quality."));
        f.tap("Got it");
        cover(f, true);
        f.screenshot("cover-guide");
        f.tap("Open top cover");
        CHECK(f.ui->is_open<FanScreen>());
        f.back();
        CHECK(f.shows("Calibrate now"));
        f.screenshot("cover-calibrate");
        f.tap("Calibrate now");
        f.settle();
        CHECK(f.ui->is_open<CalibrationRunScreen>());
        CHECK_EQUAL(f.printer.state().calibrations[1].state == CalibrationResult::State::running ||
                    f.printer.state().calibrations[1].state == CalibrationResult::State::passed, true);
    }
    {
        Fixture f(options());
        cover(f, true);
        CHECK(!f.ui->is_open<CoverGuideScreen>());
        // A plain visit does not ask for a calibration.
        f.ui->open<FanScreen>();
        f.settle();
        f.back();
        CHECK(!f.ui->is_open<FanScreen>());
        // Klipper going away is not the cover going away.
        f.mock.notify("notify_klippy_disconnected");
        f.settle();
        CHECK(!f.shows("The top cover was disconnected*"));
    }
    std::filesystem::remove(preferences + ".options");
}

TEST(flow_calibration_starts_with_the_used_toolheads)
{
    Fixture f;
    f.status(R"({"print_task_config": {"filament_soft": [false, false, true, false]}})");
    f.open_file();
    f.tap("Next");
    f.tap("Next");
    f.tap("Advanced options");
    f.tap("Dynamic flow calibration");
    f.tap("Unload toolhead 3 after print");
    CHECK(f.shows("Flexible filament has to be unloaded by hand"));
    f.tap("Print");
    f.settle();
    bool sent = false;
    for (const auto& request : f.mock.requests) {
        sent = sent || request.params.find(R"("flow_calibrate_extruders":[0,1])") != std::string::npos;
    }
    CHECK(sent);
}

TEST(old_results_do_not_appear_on_other_screens)
{
    Fixture f;
    f.ui->open<ControlsScreen>(ControlsScreen::Tab::movement);
    f.tap("Home XY");
    f.settle();
    CHECK(f.shows("Homed"));
    run_for(f.mock, f.printer, 5.2);
    f.ui->home();
    f.ui->open<PreferencesScreen>();
    f.settle();
    CHECK(!f.shows("Homed"));
}

TEST(a_print_can_be_started_and_stopped)
{
    Fixture f;
    f.mock.hold("server.files.start_local_print");
    f.open_file();
    f.tap("Next");
    f.tap("Next");
    f.tap("Print");
    CHECK(f.shows("Starting print"));
    f.status(R"({"print_stats": {"state": "printing", "filename": "a.gcode"}, "machine_state_manager": {"main_state": 1}})");
    f.tap("Stop");
    f.accept();
    f.settle();
    CHECK_EQUAL(f.mock.count("printer.print.cancel"), 1U);
    f.status(R"({"print_stats": {"state": "cancelled"}, "machine_state_manager": {"main_state": 0}})");
    f.tap("Done");
    CHECK(f.ui->is_open<HomeScreen>() && !f.ui->is_open<PrintScreen>());
}

TEST(a_new_job_opens_the_print_screen)
{
    Fixture f;
    f.status(R"({"print_stats": {"state": "printing", "filename": "a.gcode"}, "machine_state_manager": {"main_state": 1}})");
    CHECK(f.ui->is_open<PrintScreen>());
    // The running print stands in for the start page.
    f.menu("Settings");
    CHECK(!f.ui->is_open<PrintScreen>());
    f.menu("Home");
    f.settle();
    CHECK(f.ui->is_open<PrintScreen>());
}

TEST(the_print_page_shows_the_temperatures_and_the_toolhead)
{
    Fixture f;
    f.status(R"({"print_stats": {"state": "printing", "filename": "a.gcode"}, "machine_state_manager": {"main_state": 1},
                 "virtual_sdcard": {"progress": 0.42},
                 "heater_bed": {"temperature": 58.7, "target": 60}, "temperature_sensor cavity": {"temperature": 31},
                 "toolhead": {"extruder": "extruder2"}, "extruder2": {"temperature": 219, "target": 220},
                 "extruder": {"temperature": 150, "target": 0}})");
    CHECK(f.ui->is_open<PrintScreen>());
    f.screenshot("print-temperatures");
    CHECK(f.shows("59°") && f.shows("31°"));
    CHECK(f.shows("Toolhead 3") && f.shows("219°"));
    f.status(R"({"toolhead": {"extruder": "extruder"}})");
    CHECK(f.shows("Toolhead 1") && f.shows("150°"));
    // The longest values still have to fit.
    f.status(R"({"heater_bed": {"temperature": 100, "target": 100}, "extruder": {"temperature": 285, "target": 285},
                 "virtual_sdcard": {"progress": 0.5},
                 "print_stats": {"filename": "Christmas_Door_frame_-_Door_Corner_Decoration_0.2mm.gcode", "print_duration": 44700,
                                 "info": {"current_layer": 1234, "total_layer": 2468}}})");
    CHECK(f.shows("50%") && f.shows("Layer 1234 of 2468") && f.shows("12 h 25 min elapsed"));
    f.screenshot("print-temperatures-high");
    // The slicer's estimate says how long it still takes, unless the printer waits.
    f.mock.answer("server.files.metadata", R"({"estimated_time": 90000})");
    f.status(R"({"print_stats": {"filename": "b.gcode"}})");
    f.settle();
    CHECK(f.shows("12 h 30 min left"));
    f.screenshot("print-time");
    f.status(R"({"print_stats": {"state": "paused"}})");
    CHECK(f.shows("Paused") && f.shows("Resume"));
}

TEST(a_recording_shows_as_camera_in_use)
{
    Fixture f;
    f.status(R"({"timelapse": {"is_active": true}})");
    show_printer_status(*f.ui);
    CHECK(f.shows("Live view or recording"));
}

TEST(deleting_a_file_returns_to_the_list)
{
    Fixture f;
    f.open_file();
    f.mock.answer("server.files.list", R"([{"path": "b.gcode", "size": 20}])");
    f.tap("Delete");
    f.accept();
    f.settle(.2);
    CHECK(!f.ui->is_open<FileScreen>());
    CHECK(f.shows("b.gcode") && !f.shows("a.gcode"));
    CHECK(f.shows("File deleted"));
}

TEST(files_come_back_after_a_klipper_restart)
{
    Fixture f;
    f.ui->open<FilesScreen>();
    f.settle();
    CHECK(f.shows("a.gcode"));
    f.mock.answer("server.info", R"({"klippy_state": "startup"})");
    f.mock.notify("notify_klippy_disconnected");
    f.settle();
    f.mock.notify("notify_klippy_ready");
    f.settle();
    CHECK(f.shows("a.gcode"));
    CHECK(!f.shows("Disconnected") && !f.shows("Waiting for Klipper"));
}

TEST(reprint_keeps_the_file_list_available)
{
    Fixture f;
    f.status(R"({"print_stats": {"state": "complete", "filename": "a.gcode"}})");
    f.ui->open<PrintScreen>();
    f.tap("Print again");
    CHECK(f.ui->is_open<FileScreen>());
    f.back();
    // With the earlier choices at hand, one confirmation is enough.
    f.status(R"({"print_task_config": {"reprint_info": {"auto_bed_leveling": true, "flow_calibrate": false, "time_lapse_camera": true,
        "flow_calib_extruders": [false, false, false, false], "end_unload_filament": [false, true, false, false],
        "extruder_map_table": [2, 1, 0, 3]}}})");
    f.tap("Print again");
    f.screenshot("reprint");
    f.tap("Print again");
    f.settle();
    CHECK_EQUAL(f.mock.count("server.files.start_local_print"), 1U);
    for (const auto& request : f.mock.requests) {
        if (request.method == "server.files.start_local_print") CHECK(request.params.find("[[0,2],[1,1],[2,0],[3,3]]") != std::string::npos);
    }
    f.ui->home();
    f.ui->open<FilesScreen>();
    f.settle();
    CHECK(f.shows("a.gcode"));
}

TEST(objects_are_picked_on_the_map_and_skipped)
{
    Fixture f;
    f.status(R"({"print_stats": {"state": "printing"}, "machine_state_manager": {"main_state": 1}, "exclude_object": {"objects": [
        {"name": "CUBE_1", "polygon": [[40, 40], [90, 40], [90, 90], [40, 90]]},
        {"name": "CUBE_2", "polygon": [[150, 60], [220, 60], [185, 130]]},
        {"name": "CUBE_3", "polygon": [[60, 180], [110, 180], [110, 230], [60, 230]]}], "excluded_objects": [], "current_object": "CUBE_2"}})");
    f.tap("Skip objects");
    CHECK(f.shows("Printing now"));
    CHECK(f.disabled("Skip object"));
    f.tap("1  CUBE_1");
    // The number on the map belongs to the third object.
    f.tap("3");
    f.settle();
    f.screenshot("objects-chosen");
    f.tap("Skip 2 objects");
    f.accept();
    f.settle();
    CHECK_EQUAL(f.mock.scripts().back(), "EXCLUDE_OBJECT NAME=CUBE_1\nEXCLUDE_OBJECT NAME=CUBE_3");
    f.status(R"({"exclude_object": {"excluded_objects": ["CUBE_1", "CUBE_3"], "current_object": null}})");
    CHECK(f.shows("Skipped"));
    CHECK(!f.shows("Printing now"));
    CHECK(f.shows("2  CUBE_2"));
    f.screenshot("objects");
}

TEST(long_text_stays_on_its_line)
{
    Fixture f;
    const std::string name = "Snapmaker_U1_toolhead_cover_v12_final_PETG_0.2mm_4h32m_plate1_with_extra_brim.gcode";
    f.mock.answer("server.files.list", "[{\"path\": \"" + name + "\", \"size\": 1}]");
    f.status("{\"print_stats\": {\"state\": \"complete\", \"filename\": \"" + name + "\"}}");
    f.screenshot("home-long");
    const auto one_line = [](lv_obj_t* label) {
        lv_obj_update_layout(label);
        return lv_obj_get_height(label) == lv_font_get_line_height(lv_obj_get_style_text_font(label, LV_PART_MAIN));
    };
    f.tap("Details");
    CHECK(one_line(f.find(name.substr(0, name.size() - 6))));
    f.screenshot("print-long");
    f.ui->home();
    f.ui->open<FilesScreen>();
    f.settle();
    CHECK(one_line(f.find(name)));
    f.screenshot("files-long");
    f.tap(name);
    f.settle();
    f.screenshot("file-long");
}

TEST(disabled_buttons_look_disabled)
{
    Fixture f;
    f.mock.hold("server.files.metadata");
    f.open_file();
    CHECK(f.disabled("Next"));
    auto* caption = f.find("Next");
    CHECK(lv_color_eq(lv_obj_get_style_text_color(caption, LV_PART_MAIN), lv_color_hex(theme().disabled)));
    f.screenshot("file-disabled");
    f.mock.reply(R"({"slicer": "Orca", "filament_used_mm": [1]})");
    f.settle();
    CHECK(!f.disabled("Next"));
    CHECK(lv_color_eq(lv_obj_get_style_text_color(caption, LV_PART_MAIN), lv_color_hex(theme().ink)));
}

TEST(large_thumbnails_are_drawn)
{
    const std::filesystem::path root = "/tmp/u1-gui-test-gcodes";
    std::filesystem::create_directories(root);
    const auto make = [](int size) {
        return "python3 -c \"import zlib,struct,base64\nn=" + std::to_string(size) +
               "\ndef c(t,d): return struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))\n"
               "raw=(b'\\x00'+b'\\xff\\x40\\x20\\xff'*n)*n\n"
               "p=b'\\x89PNG\\r\\n\\x1a\\n'+c(b'IHDR',struct.pack('>IIBBBBB',n,n,8,6,0,0,0))+c(b'IDAT',zlib.compress(raw))+c(b'IEND',b'')\n"
               "e=base64.b64encode(p).decode()\n"
               "open('/tmp/u1-gui-test-gcodes/a.gcode','w').write('; thumbnail begin %dx%d %d\\n'%(n,n,len(e))+"
               "''.join('; '+e[i:i+78]+'\\n' for i in range(0,len(e),78))+'; thumbnail end\\n')\"";
    };
    for (const int size : {300, 800, 1024}) {
        CHECK_EQUAL(std::system(make(size).c_str()), 0);
        Fixture f;
        f.open_file();
        bool drawn = false;
        for (int turn = 0; turn < 40 && !drawn; ++turn) {
            f.settle(.1);
            drawn = (pixels[128 * width + 97] & 0xffffff) == 0xff4020;
        }
        if (!drawn) throw std::runtime_error("The " + std::to_string(size) + " pixel thumbnail was not drawn");
        f.screenshot("thumbnail-" + std::to_string(size));
    }
    std::filesystem::remove_all(root);
}

TEST(the_keyboard_is_on_the_screen_and_types)
{
    Fixture f;
    const auto check = [&f] {
        f.settle();
        lv_obj_t* keyboard = nullptr;
        std::vector<lv_obj_t*> fields;
        visit(f.ui->root(), [&](lv_obj_t* object) {
            if (lv_obj_check_type(object, &lv_keyboard_class)) keyboard = object;
            if (lv_obj_check_type(object, &lv_textarea_class)) fields.push_back(object);
        });
        CHECK(keyboard);
        // The colors come from this project, not from a theme that LVGL picked.
        CHECK(!lv_display_get_theme(lv_obj_get_display(keyboard)));
        lv_obj_update_layout(f.ui->root());
        lv_area_t area;
        lv_obj_get_coords(keyboard, &area);
        CHECK(area.x1 >= 0 && area.x2 < width && area.y1 >= 0 && area.y2 < height);
        for (auto* field : fields) CHECK(lv_obj_get_height(field) > 40);
        // Tap the first field, then the letter q.
        lv_obj_send_event(fields.front(), LV_EVENT_CLICKED, nullptr);
        lv_buttonmatrix_set_selected_button(keyboard, 1);
        lv_obj_send_event(keyboard, LV_EVENT_VALUE_CHANGED, nullptr);
        CHECK_EQUAL(std::string(lv_textarea_get_text(fields.front())), "q");
    };
    f.ui->open<JoinNetworkScreen>(JoinNetworkScreen::Kind::hidden);
    check();
    f.screenshot("join-hidden");
    f.ui->open<IdentityScreen>();
    check();
    f.screenshot("name");
}

TEST(unloading_follows_the_feeders)
{
    Fixture f;
    f.status(R"({"print_task_config": {"filament_soft": [false, true, false, false]}})");
    f.ui->open<FeederScreen>(true);
    f.settle();
    CHECK(f.disabled("Unload"));
    f.tap("Toolhead 1");
    f.tap("Toolhead 2");
    f.screenshot("unload-choose");
    f.mock.hold("printer.gcode.script");
    f.tap("Unload");
    f.accept();
    f.settle();
    CHECK(f.ui->is_open<FeedingScreen>());
    f.mock.reply();
    f.status(R"({"filament_feed left": {"extruder0": {"module_exist": true, "channel_state": "unload_heating"}}})");
    CHECK(f.shows("Heating nozzle"));
    f.screenshot("unload-heating");
    f.mock.reply();
    f.settle();
    f.mock.reply();
    f.settle();
    f.mock.reply();
    f.settle();
    CHECK(f.shows("Your help is needed"));
    f.screenshot("unload-by-hand");
    f.tap("Continue");
    CHECK(f.mock.scripts().back().find("EXTRUDER=1 STAGE=doing") != std::string::npos);
    f.back();
    CHECK(f.shows("Stop unloading?"));
    f.tap("Keep going");
    f.mock.fail("The filament is stuck");
    f.settle();
    f.mock.reply();
    f.settle();
    CHECK(f.shows("The filament is stuck"));
    f.screenshot("unload-failed");
    f.tap("Try again");
    f.settle();
    // Only the second toolhead is left.
    CHECK_EQUAL(f.mock.scripts().back(), "SET_FILAMENT_SENSOR SENSOR=e1_filament ENABLE=1\nAUTO_FEEDING_BATCH ACTION=START");
    f.tap("Stop");
    f.mock.reply();
    f.settle();
    f.mock.reply();
    f.settle();
    CHECK(f.shows("Stopped"));
    f.back();
    CHECK(!f.ui->is_open<FeedingScreen>());
    CHECK(f.ui->is_open<FeederScreen>());
}

TEST(manual_loading_offers_the_next_stage)
{
    Fixture f;
    f.ui->open<ManualLoadScreen>();
    const auto step = [&f](const char* state) {
        f.status(std::string(R"({"machine_state_manager": {"main_state": 11}, "filament_feed left": {"extruder0": {"channel_state": ")") + state + "\"}}}");
    };
    f.tap("Prepare");
    f.settle();
    CHECK_EQUAL(f.mock.scripts().back(), "MANUAL_FEEDING EXTRUDER=0 STAGE=prepare");
    step("manual_sta_prepare_finish");
    CHECK(f.disabled("Toolhead 2"));
    f.screenshot("manual-insert");
    f.tap("Extrude");
    step("manual_sta_extrude_finish");
    f.tap("Purge");
    step("manual_sta_flush_fail");
    CHECK(f.shows("Purging failed"));
    step("manual_sta_flush_finish");
    CHECK(f.shows("Finish"));
    // Going back releases the toolhead first.
    f.back();
    CHECK(f.ui->is_open<ManualLoadScreen>());
    f.accept();
    f.settle();
    CHECK_EQUAL(f.mock.scripts().back(), "MANUAL_FEEDING EXTRUDER=0 STAGE=cancel");
    f.status(R"({"machine_state_manager": {"main_state": 0}, "filament_feed left": {"extruder0": {"channel_state": "none"}}})");
    CHECK(!f.ui->is_open<ManualLoadScreen>());
}

TEST(refusals_say_why)
{
    Fixture f;
    f.ui->open<ToolScreen>(0);
    f.tap("Extrude");
    CHECK(f.shows("Heat the nozzle first"));
    f.settle(.3);
    CHECK(f.shows("Heat the nozzle first"));
    f.ui->open<ProfileScreen>(3);
    f.settle();
    CHECK(f.shows("Snapmaker") && f.shows("PLA") && f.shows("Silk"));
    CHECK(f.shows("This spool was read from its tag and cannot be edited."));
    f.screenshot("profile-tagged");
}

TEST(long_messages_open_in_full)
{
    Fixture f;
    f.ui->open<ToolScreen>(0);
    const std::string error = "Must home axis first: 120.000 80.000 0.200 [0.000] while executing G1 X10 F1800 from the console";
    f.mock.refuse_once("printer.control.extruder_temp", error);
    f.tap("Set temperature");
    f.screenshot("keypad");
    f.tap("2");
    f.tap("1");
    f.tap("0");
    CHECK(f.shows("210 °C"));
    f.tap("0");
    CHECK(f.disabled("Apply"));
    f.tap(LV_SYMBOL_BACKSPACE);
    f.tap("+5");
    f.tap("Apply");
    CHECK(f.mock.requests.back().params.find("\"temp\":215") != std::string::npos);
    f.settle();
    lv_obj_send_event(f.find(error), LV_EVENT_CLICKED, nullptr);
    CHECK(f.shows("Message"));
    f.screenshot("message");
    f.tap("Got it");
    CHECK(!f.shows("Message"));
}

TEST(guided_offset_calibration_offers_one_step_at_a_time)
{
    Fixture f;
    f.ui->open<OffsetScreen>();
    f.settle();
    CHECK(f.shows("Start calibration"));
    f.status(R"({"machine_state_manager": {"main_state": 2}, "extruder_offset_calibration":
                 {"calibration_step": "prehoming_done", "is_prehoming": true}})");
    CHECK(f.shows("Heat and clean toolhead 1"));
    CHECK(!f.shows("Measure the toolheads"));
    f.screenshot("offset-clean");
    f.status(R"({"extruder_offset_calibration": {"calibration_step": "extruder_nozzle_clean", "extruder_nozzle_clean": true}})");
    CHECK(f.shows("Toolhead 1 is clean"));
    // Leaving the page leaves the mode first.
    f.back();
    f.accept();
    f.settle();
    CHECK_EQUAL(f.mock.scripts().back(), "EXTRUDER_OFFSET_ACTION_EXIT");
    f.status(R"({"machine_state_manager": {"main_state": 0}})");
    CHECK(!f.ui->is_open<OffsetScreen>());
}

TEST(the_display_powers_down_and_wakes)
{
    Fixture f;
    // Wind the inactivity clock forward by moving LVGL's last activity back.
    lv_display_trigger_activity(f.display);
    static uint32_t offset = 0;
    lv_tick_set_cb([] {
        return offset + static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    });
    f.ui->refresh();
    offset += 901 * 1000;
    f.settle();
    CHECK(f.ui->asleep());
    CHECK_EQUAL(f.power.size(), 1U);
    CHECK(!f.power[0]);
    // Remote viewers can read why there is no page.
    f.screenshot("sleeping");
    const auto lit = [] { return std::any_of(pixels.begin(), pixels.end(), [](uint32_t pixel) { return pixel & 0xffffff; }); };
    CHECK(lit());
    // A job that starts now changes the screen underneath, and must not light the display.
    f.status(R"({"print_stats": {"state": "printing"}, "machine_state_manager": {"main_state": 1}})");
    CHECK(f.ui->is_open<PrintScreen>());
    CHECK(f.ui->asleep());
    lv_obj_send_event(lv_obj_get_child(lv_display_get_layer_top(f.display), 0), LV_EVENT_CLICKED, nullptr);
    f.settle();
    CHECK(!f.ui->asleep());
    CHECK_EQUAL(f.power.size(), 2U);
    CHECK(f.power[1]);
    // Without a switch, the page has to turn black.
    f.power_works = false;
    offset += 901 * 1000;
    f.settle();
    CHECK(f.ui->asleep() && !lit());
}

TEST(the_display_can_stay_on_while_printing)
{
    Fixture f;
    static uint32_t offset = 0;
    lv_tick_set_cb([] {
        return offset + static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    });
    const auto wait = [&f](int seconds) {
        offset += static_cast<uint32_t>(seconds) * 1000;
        f.settle();
    };
    lv_display_trigger_activity(f.display);
    f.ui->open<TimeoutScreen>();
    f.settle();
    CHECK(!f.shows(LV_SYMBOL_OK));
    f.tap("Keep on while printing");
    f.settle();
    CHECK(f.ui->is_open<TimeoutScreen>() && f.shows(LV_SYMBOL_OK));
    f.screenshot("timeout-printing");
    // Without a job the timeout works as before.
    wait(901);
    CHECK(f.ui->asleep());
    // A job wakes the display and keeps it on, also during a pause.
    f.status(R"({"print_stats": {"state": "printing"}, "machine_state_manager": {"main_state": 1}})");
    CHECK(!f.ui->asleep() && f.power == std::vector<bool>({false, true}));
    wait(3600);
    CHECK(!f.ui->asleep());
    f.status(R"({"print_stats": {"state": "paused"}})");
    wait(3600);
    CHECK(!f.ui->asleep());
    // The full time starts at the end of the job.
    f.status(R"({"print_stats": {"state": "complete"}, "machine_state_manager": {"main_state": 0}})");
    wait(890);
    CHECK(!f.ui->asleep());
    wait(20);
    CHECK(f.ui->asleep());
    lv_obj_send_event(lv_obj_get_child(lv_display_get_layer_top(f.display), 0), LV_EVENT_CLICKED, nullptr);
    f.settle();
    // It has no use when the display never turns off.
    f.ui->open<TimeoutScreen>();
    f.settle();
    f.tap("Never");
    f.ui->open<TimeoutScreen>();
    f.settle();
    CHECK(f.disabled("Keep on while printing"));
    f.screenshot("timeout-never");
}

TEST(pages_return_to_home_when_nothing_is_left_to_do)
{
    Fixture f;
    static uint32_t offset = 0;
    lv_tick_set_cb([] {
        return offset + static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    });
    const auto wait = [&f](int seconds) {
        offset += static_cast<uint32_t>(seconds) * 1000;
        f.settle();
    };
    const auto touch = [&f] {
        lv_display_trigger_activity(f.display);
        f.settle();
    };
    // Off at first.
    f.ui->open<AboutScreen>();
    touch();
    wait(3600);
    CHECK(f.ui->is_open<AboutScreen>());
    f.ui->home();
    f.ui->open<SettingsScreen>();
    f.settle();
    f.tap("Return to Home");
    f.screenshot("return-home");
    f.tap("2 minutes");
    CHECK_EQUAL(f.ui->settings().home_timeout(), 120);
    CHECK(f.ui->is_open<SettingsScreen>() && !f.ui->is_open<ReturnHomeScreen>());

    // Every touch starts the time again.
    touch();
    wait(110);
    CHECK(f.ui->is_open<SettingsScreen>());
    touch();
    wait(110);
    CHECK(f.ui->is_open<SettingsScreen>());
    wait(20);
    CHECK(!f.ui->is_open<SettingsScreen>());

    // Unloading takes as long as it takes. The time starts when it has ended.
    const auto unload = [&f, &touch] {
        f.ui->open<FeederScreen>(true);
        f.settle();
        f.tap("Toolhead 1");
        f.mock.hold("printer.gcode.script");
        f.tap("Unload");
        f.accept();
        touch();
    };
    unload();
    wait(3600);
    CHECK(f.ui->is_open<FeedingScreen>());
    for (int step = 0; step < 8 && !f.shows("Filament unloaded"); ++step) {
        f.mock.reply();
        f.settle();
    }
    CHECK(f.shows("Filament unloaded"));
    wait(110);
    CHECK(f.ui->is_open<FeedingScreen>());
    wait(20);
    CHECK(!f.ui->is_open<FeedingScreen>() && !f.ui->is_open<FeederScreen>());

    // A failure stays.
    unload();
    f.mock.fail("The filament is stuck");
    f.settle();
    f.mock.reply();
    f.settle();
    CHECK(f.shows("Unloading failed"));
    wait(3600);
    CHECK(f.shows("Unloading failed"));
    f.ui->home();

    // So do messages and questions.
    f.ui->open<MessageScreen>(DeviceMessage{31, "Filament ran out", 525, 1, 2});
    touch();
    wait(3600);
    CHECK(f.ui->is_open<MessageScreen>());
    f.ui->home();
    f.ui->open<AboutScreen>();
    f.ui->dialogs().inform("Problem", "Text");
    touch();
    wait(3600);
    CHECK(f.ui->is_open<AboutScreen>());
    f.ui->dialogs().close();
    wait(130);
    CHECK(!f.ui->is_open<AboutScreen>());

    // Nothing changes during a print. Home is the page of the print during a pause.
    f.status(R"({"print_stats": {"state": "printing"}, "machine_state_manager": {"main_state": 1}})");
    CHECK(f.ui->is_open<PrintScreen>());
    f.ui->restart_at<FilamentScreen>();
    touch();
    wait(3600);
    CHECK(f.ui->is_open<FilamentScreen>());
    f.status(R"({"print_stats": {"state": "paused"}})");
    wait(130);
    CHECK(!f.ui->is_open<FilamentScreen>() && f.ui->is_open<PrintScreen>());
    wait(3600);
    CHECK(f.ui->is_open<PrintScreen>());
    f.status(R"({"print_stats": {"state": "complete"}, "machine_state_manager": {"main_state": 0}})");
    wait(110);
    CHECK(f.ui->is_open<PrintScreen>());
    wait(20);
    CHECK(!f.ui->is_open<PrintScreen>());

    // A failed print waits to be seen.
    f.status(R"({"print_stats": {"state": "error"}})");
    f.ui->open<PrintScreen>();
    touch();
    wait(3600);
    CHECK(f.ui->is_open<PrintScreen>());
}

TEST(text_set_later_is_translated)
{
    const std::filesystem::path root = "/tmp/u1-gui-test-resource";
    std::filesystem::create_directories(root / "locales");
    std::ofstream(root / "locales/en-GB.json") << R"({"a": "Ready to print", "b": "Settings", "c": "Files"})";
    std::ofstream(root / "locales/de-DE.json") << R"({"a": "Druckbereit", "b": "Einstellungen", "c": "Dateien"})";
    std::ofstream(root / "settings.language") << "de-DE\n";
    {
        Ui::Options options;
        options.resources = root.string();
        options.preferences = (root / "settings").string();
        Fixture f(std::move(options));
        CHECK(f.shows("Druckbereit"));
        f.tap("Einstellungen");
        f.ui->open<LanguageScreen>();
        CHECK(!f.shows("French"));
        f.tap("English");
        f.settle();
        CHECK(f.shows("Settings"));
    }
    std::filesystem::remove_all(root);
}

TEST(a_stopped_printer_says_why)
{
    Fixture f;
    f.mock.answer("printer.info", R"({"state_message": "MCU 'e0' shutdown: Timer too close"})");
    f.mock.answer("server.info", R"({"klippy_state": "shutdown"})");
    f.mock.notify("notify_klippy_shutdown");
    f.settle(.2);
    CHECK(f.shows("MCU 'e0' shutdown: Timer too close"));
    f.screenshot("startup-fault");
    f.tap("Restart Klipper");
    CHECK_EQUAL(f.mock.count("printer.firmware_restart"), 1U);
    // Settings such as Wi-Fi stay within reach.
    f.tap("Go on without printer");
    f.settle(.2);
    CHECK(f.shows("Printer stopped"));
    f.screenshot("home-stopped");
    f.tap("Restart Klipper");
    CHECK_EQUAL(f.mock.count("printer.firmware_restart"), 2U);
    f.mock.answer("server.info", R"({"klippy_state": "ready"})");
    f.mock.notify("notify_klippy_ready");
    f.settle(.2);
    CHECK(f.shows("Ready to print"));
}

TEST(access_requests_come_up_anywhere)
{
    Fixture f;
    f.ui->open<SettingsScreen>();
    f.mock.notify("notify_client_access", R"([{"clientid": "orca-1", "app_id": "Snapmaker Orca"}])");
    f.settle();
    CHECK(f.shows("Connection request"));
    f.screenshot("access");
    // The question outlives a change of screen.
    f.ui->home();
    f.settle();
    f.tap("Allow");
    f.settle();
    CHECK_EQUAL(f.mock.count("server.client_manager.approve"), 1U);
    CHECK(!f.shows("Connection request"));
}

TEST(an_interrupted_print_is_offered_once)
{
    Fixture f;
    f.status(R"({"virtual_sdcard": {"pl_env_valid": true}})");
    CHECK(f.shows("Print recovery"));
    f.screenshot("recovery");
    f.tap("Not now");
    f.settle();
    CHECK(!f.shows("Print recovery"));
    f.tap("Continue print");
    f.tap("Continue print");
    f.accept();
    f.settle();
    CHECK_EQUAL(f.mock.scripts().back(), "SDCARD_PRINT_PL_RESTORE");
}

TEST(the_print_page_pauses_and_stops_a_job)
{
    Fixture f;
    f.status(R"({"print_stats": {"state": "printing", "filename": "a.gcode"}, "machine_state_manager": {"main_state": 1}, "virtual_sdcard": {"progress": 0.4}})");
    f.screenshot("print-active");
    f.tap("Pause");
    f.settle();
    CHECK_EQUAL(f.mock.count("printer.print.pause"), 1U);
    f.status(R"({"print_stats": {"state": "paused"}})");
    f.tap("Resume");
    f.settle();
    CHECK_EQUAL(f.mock.count("printer.print.resume"), 1U);
    f.tap("Stop");
    f.accept();
    f.settle();
    CHECK_EQUAL(f.mock.count("printer.print.cancel"), 1U);
}

TEST(files_are_chosen_deleted_and_exported)
{
    const std::filesystem::path root = "/tmp/u1-gui-test-storage";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "home/lava/printer_data/gcodes");
    std::ofstream(root / "home/lava/printer_data/gcodes/a.gcode") << "G28";
    {
        Storage storage(root.string());
        Ui::Options options;
        options.storage = &storage;
        Fixture f(std::move(options));
        f.ui->open<FilesScreen>();
        f.settle();
        f.tap("Select");
        CHECK(f.disabled("Delete"));
        f.tap("a.gcode");
        f.screenshot("files-select");
        f.tap("Export to USB");
        CHECK(f.shows("Insert a USB drive first"));
        std::filesystem::create_directories(root / "mnt/udisk");
        f.tap("Export to USB");
        f.settle(.3);
        CHECK(f.shows("File exported"));
        CHECK(std::filesystem::exists(root / "mnt/udisk/a.gcode"));
        f.tap("Select");
        f.tap("a.gcode");
        f.tap("b.gcode");
        f.tap("Delete");
        f.accept();
        f.settle(.2);
        CHECK_EQUAL(f.mock.count("server.files.delete_file"), 2U);
        CHECK(std::filesystem::exists(root / "mnt/udisk/a.gcode"));
    }
    std::filesystem::remove_all(root);
}

TEST(long_file_lists_have_pages)
{
    Fixture f;
    std::string list = "[";
    for (int index = 100; index < 330; ++index) list += (index > 100 ? "," : "") + ("{\"path\": \"part" + std::to_string(index) + ".gcode\", \"size\": 1}");
    f.mock.answer("server.files.list", list + "]");
    f.ui->open<FilesScreen>();
    f.settle(.2);
    CHECK(f.shows("1 / 5"));
    CHECK(f.shows("part100.gcode") && !f.shows("part150.gcode"));
    f.tap(LV_SYMBOL_RIGHT);
    f.screenshot("files-pages");
    CHECK(f.shows("part150.gcode"));
}

TEST(calibrations_run_in_turn)
{
    Fixture f;
    f.ui->open<CalibrationScreen>();
    f.settle();
    CHECK(f.disabled("Start"));
    f.tap("Heated bed leveling");
    f.tap("Vibration compensation");
    f.screenshot("calibration-choose");
    f.mock.hold("printer.gcode.script");
    f.tap("Start");
    f.accept();
    f.settle();
    f.status(R"({"bed_mesh": {"progress": {"probe_state": "probing", "current_point": 12, "total_points": 49}}})");
    CHECK(f.shows("Probing bed, 12 of 49"));
    f.screenshot("calibration-run");
    f.mock.reply();
    f.settle();
    f.mock.reply();
    f.settle();
    f.mock.fail("The plate has been removed");
    f.settle();
    f.mock.reply();  // The heaters are off.
    f.settle();
    CHECK(f.shows("Failed"));
    f.screenshot("calibration-failed");
    f.tap("Try again");
    f.settle();
    CHECK_EQUAL(f.mock.scripts().back(), "M140 S55");
    f.mock.release("printer.gcode.script");
    f.mock.reply();
    CHECK(run_until(f.mock, f.printer, [&] { return f.shows("Calibration completed"); }, 5, [&] { f.ui->refresh(); }));
    CHECK_EQUAL(f.mock.scripts().back(), "SHAPER_CALIBRATE");
    f.screenshot("calibration-done");
    f.tap("Done");
    // The results are still there on the way back.
    CHECK(f.shows("Passed"));
}

TEST(both_board_versions_offer_motor_calibration)
{
    // The first one also reports whether the result is applied. The second one has null there.
    for (const char* status : {R"({"stepper_resonance_calibrate": {"state": "idle", "auto_enable": false}})",
                               R"({"stepper_resonance_calibrate": {"state": "idle", "auto_enable": null}})"}) {
        Fixture f;
        f.ui->open<CalibrationScreen>();
        f.tap("Motor vibration compensation");
        CHECK(f.shows("Unavailable"));
        CHECK(f.disabled("Start"));
        f.status(status);
        CHECK(!f.shows("Unavailable"));
        f.tap("Start");
        f.accept();
        f.settle();
        CHECK_EQUAL(f.mock.scripts().front(), "STEPPER_RESONANCE_FACTORY_CALIBRATE");
    }
}

TEST(offset_cleaning_can_be_skipped)
{
    Fixture f;
    f.status(R"({"machine_state_manager": {"main_state": 2}, "extruder1": {"target": 140, "temperature": 80},
                 "extruder_offset_calibration": {"calibration_step": "prehoming_done", "is_prehoming": true}})");
    f.ui->open<OffsetScreen>();
    f.settle();
    f.screenshot("offset-clean");
    f.tap("Skip cleaning");
    f.screenshot("offset-skip");
    f.accept();
    f.settle();
    CHECK(f.shows("Waiting until every nozzle is warm..."));
    // Nothing runs that could be stopped, but the page can be left.
    CHECK(!f.shows("Stop"));
    CHECK(f.shows("Exit offset calibration"));
    f.status(R"({"extruder1": {"temperature": 140}})");
    CHECK(f.shows("Measure the toolheads"));
}

TEST(a_file_without_filaments_is_questioned)
{
    Fixture f;
    f.mock.answer("server.files.list", R"([{"path": "a.gcode", "modified": 1, "size": 10}])");
    f.mock.answer("server.files.metadata", R"({"size": 10})");
    f.open_file();
    f.tap("Next");
    CHECK(f.shows("Unknown kind of file"));
    CHECK(!f.ui->is_open<JobOptionsScreen>());
    f.screenshot("file-unknown");
    f.tap("Cancel");
    CHECK(!f.ui->is_open<JobOptionsScreen>());
    f.tap("Next");
    f.accept();
    CHECK(f.ui->is_open<JobOptionsScreen>());
}

TEST(nothing_else_starts_during_an_update)
{
    Fixture f;
    f.status(R"({"machine_state_manager": {"main_state": 0}})");
    Indicators indicators;
    indicators.update.state = "upgrading";
    f.ui->set_indicators(indicators);
    f.settle(.1);
    CHECK_EQUAL(f.mock.scripts().size(), 1U);
    CHECK_EQUAL(f.mock.scripts().back(), "SET_MAIN_STATE MAIN_STATE=6 ACTION=0");
    f.status(R"({"machine_state_manager": {"main_state": 6}})");
    f.settle(.1);
    CHECK_EQUAL(f.mock.scripts().size(), 1U);
    // It failed, so the printer can be used again.
    indicators.update.state = "failed";
    f.ui->set_indicators(indicators);
    f.settle(3.2);
    CHECK_EQUAL(f.mock.scripts().back(), "SET_MAIN_STATE MAIN_STATE=0 ACTION=0");
}

TEST(guides_use_the_pictures_on_the_printer)
{
    const std::filesystem::path root = "/tmp/u1-gui-test-pictures";
    std::filesystem::create_directories(root / "png");
    std::filesystem::create_directories(root / "gif");
    // A blue PNG and a one-color GIF.
    const auto command = "python3 -c \"import zlib,struct,sys\n"
        "def c(t,d): return struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))\n"
        "r=(b'\\x00'+b'\\x20\\x40\\xff\\xff'*436)*222\n"
        "open(sys.argv[1]+'/png/toolhead_add_grease.png','wb').write(b'\\x89PNG\\r\\n\\x1a\\n'+c(b'IHDR',struct.pack('>IIBBBBB',436,222,8,6,0,0,0))+c(b'IDAT',zlib.compress(r))+c(b'IEND',b''))\n"
        "open(sys.argv[1]+'/gif/take_plate.gif','wb').write(bytes.fromhex('47494638396101000100800000ff0000ffffff2c00000000010001000002024401003b'))\n"
        "open(sys.argv[1]+'/gif/place_plate.gif','wb').write(b'broken')\" " + root.string();
    CHECK_EQUAL(std::system(command.c_str()), 0);
    {
        Ui::Options options;
        options.resources = root.string();
        Fixture f(std::move(options));
        open_toolhead_guide(*f.ui);
        f.settle();
        f.screenshot("guide-picture");
        CHECK_EQUAL(pixels[140 * width + 240] & 0xffffff, 0x2040ffU);
        const bool gif = f.ui->picture(f.ui->root(), "gif/take_plate.gif", 0, 0, 100, 50);
        CHECK_EQUAL(gif, LV_USE_GIF != 0);
        CHECK(!f.ui->picture(f.ui->root(), "gif/place_plate.gif", 0, 0, 100, 50));
        CHECK(!f.ui->picture(f.ui->root(), "png/none.png", 0, 0, 100, 50));
    }
    std::filesystem::remove_all(root);
}

TEST(messages_are_explained)
{
    const std::filesystem::path root = "/tmp/u1-gui-test-text";
    std::filesystem::create_directories(root / "text");
    std::ofstream(root / "text/exception_en-GB.json") << R"({"0525-0001-0002": "Filament stuck_Pull it out and load it again."})";
    std::ofstream(root / "text/qr_url_en.json") << R"({"0525-0001-0002": "https://example.com/help"})";
    {
        Ui::Options options;
        options.resources = root.string();
        Fixture f(std::move(options));
        f.mock.answer("server.exception.query", R"({"exceptions": [{"id": 525, "index": 1, "code": 2, "level": 3, "message": "raw"},
                                                                  {"id": 999, "index": 0, "code": 1, "level": 1, "message": "Something else"}]})");
        f.ui->open<MessagesScreen>();
        f.settle();
        CHECK(f.shows("Something else"));
        f.tap("Filament stuck");
        CHECK(f.shows("Pull it out and load it again."));
        CHECK(f.shows("Error code: 0003-0525-0001-0002"));
        f.screenshot("message-detail");
        f.tap("Troubleshoot");
        CHECK(f.ui->is_open<FilamentScreen>());
        f.ui->back();
        f.settle();
        f.tap("Clear");
        f.settle();
        CHECK_EQUAL(f.mock.count("server.exception.clear"), 1U);
        CHECK(!f.ui->is_open<MessageScreen>());
    }
    std::filesystem::remove_all(root);
}

namespace {
// Lets the printer report a problem.
void raise(Fixture& f, int module, int code, const std::string& text)
{
    f.mock.notify("notify_exception_notification", R"([{"id": )" + std::to_string(module) + R"(, "index": 0, "code": )" +
                  std::to_string(code) + R"(, "level": 2, "message": ")" + text + R"("}])");
    f.settle();
}
constexpr char printing[] = R"({"print_stats": {"state": "printing", "filename": "a.gcode"}, "machine_state_manager": {"main_state": 1}})";
constexpr char paused[] = R"({"print_stats": {"state": "paused"}})";
}

TEST(problems_come_up_over_anything)
{
    Ui::Options options;
    // The firmware's own explanations, when a copy is at hand.
    if (const char* resources = std::getenv("U1_GUI_RESOURCES")) options.resources = resources;
    Fixture f(std::move(options));
    f.ui->open<ControlsScreen>();
    f.ui->dialogs().number("Heated bed temperature", {60, 0, 100, 5, " °C", {5, 20, 50}}, [](int) {});
    CHECK(f.shows("Apply"));
    raise(f, 525, 2, "Filament stuck");
    raise(f, 999, 1, "Something else");
    CHECK(f.shows("Error code: 0002-0525-0000-0002"));
    CHECK(!f.shows("Something else"));
    f.screenshot("alert");
    f.tap("Got it");
    f.settle();
    CHECK(f.shows("Something else"));
    CHECK(!f.shows("Troubleshoot"));
    f.screenshot("alert-plain");
    f.tap(LV_SYMBOL_CLOSE);
    f.settle();
    CHECK(f.printer.state().alerts.empty());
    // What the user was doing is still there.
    CHECK(f.shows("Apply"));
    f.tap("Cancel");
    raise(f, 525, 2, "Filament stuck");
    f.tap("Troubleshoot");
    CHECK(f.ui->is_open<FilamentScreen>());
    f.settle();
    CHECK(!f.shows("Troubleshoot"));
}

TEST(problems_stay_when_the_page_changes)
{
    Fixture f;
    raise(f, 999, 0, std::string(700, 'x') + " the end");
    // Long explanations scroll instead of ending in dots.
    auto* text = f.find("xxx*");
    CHECK(std::string(lv_label_get_text(text)).find("the end") != std::string::npos);
    CHECK(lv_obj_get_scroll_bottom(lv_obj_get_parent(text)) > 0);
    f.tap("Got it");
    raise(f, 999, 1, "Something else");
    f.ui->open<ControlsScreen>();
    f.settle();
    CHECK(f.shows("Something else"));
    // A stopped printer has its own page, after the problem that may have caused it.
    f.mock.answer("printer.info", R"({"state_message": "Shutdown"})");
    f.mock.answer("server.info", R"({"klippy_state": "shutdown"})");
    f.mock.notify("notify_klippy_shutdown");
    f.settle(.2);
    CHECK(!f.shows("Restart Klipper"));
    f.tap("Got it");
    f.settle(.2);
    CHECK(f.shows("Restart Klipper"));
    // And over that page.
    raise(f, 999, 2, "One more");
    CHECK(f.shows("One more"));
    f.tap("Got it");
    CHECK(f.shows("Restart Klipper"));
}

TEST(known_situations_do_not_raise_an_alert)
{
    Fixture f;
    raise(f, 522, 17, "Power loss");
    CHECK(f.printer.state().alerts.empty());
    f.ui->open<ScrewsScreen>();
    raise(f, 530, 10, "No plate");
    CHECK(f.printer.state().alerts.empty());
    f.ui->home();
    raise(f, 530, 10, "No plate");
    CHECK_EQUAL(f.printer.state().alerts.size(), 1U);
    f.tap("Got it");
    Indicators signals;
    signals.update.state = "upgrading";
    f.ui->set_indicators(signals);
    raise(f, 999, 1, "Restarting");
    CHECK(!f.shows("Got it"));
}

TEST(ai_monitoring_asks_what_to_do)
{
    Ui::Options options;
    if (const char* resources = std::getenv("U1_GUI_RESOURCES")) options.resources = resources;
    Fixture f(std::move(options));
    f.status(printing);
    raise(f, 532, 5, "detected wraphead");
    // The alert arrives before the pause does.
    CHECK(f.disabled("Resolved, Resume Printing"));
    f.status(paused);
    CHECK(!f.disabled("Resolved, Resume Printing"));
    f.screenshot("alert-ai");
    f.tap("Stop print");
    CHECK(f.shows("The print ends here and cannot be continued."));
    f.tap("Go back");
    f.settle();
    CHECK(f.shows("Resolved, Resume Printing"));
    CHECK_EQUAL(f.mock.count("printer.print.cancel"), 0U);
    f.tap("Resolved, Resume Printing");
    CHECK_EQUAL(f.mock.count("printer.print.resume"), 1U);
    CHECK(f.printer.state().alerts.empty());

    // Somebody else resumes it.
    f.status(printing);
    raise(f, 532, 2, "detected noodle");
    f.status(paused);
    CHECK(f.shows("Stop print"));
    f.status(printing);
    CHECK(f.printer.state().alerts.empty());
    CHECK(!f.shows("Stop print"));

    raise(f, 532, 5, "detected wraphead");
    f.tap("Stop print");
    f.accept();
    CHECK_EQUAL(f.mock.count("printer.print.cancel"), 1U);
    CHECK(f.printer.state().alerts.empty());
}

TEST(ai_monitoring_asks_before_resuming_in_heat)
{
    Fixture f;
    f.status(printing);
    f.status(paused);
    f.status(R"({"purifier": {"critical_chamber_temp": 50}, "temperature_sensor cavity": {"temperature": 60}})");
    raise(f, 532, 5, "detected wraphead");
    f.tap("Resolved, Resume Printing");
    CHECK_EQUAL(f.mock.count("printer.print.resume"), 0U);
    f.accept();
    CHECK_EQUAL(f.mock.count("printer.print.resume"), 1U);
}

TEST(an_emergency_stop_is_offered_while_the_printer_works)
{
    Fixture f;
    CHECK(f.offers("Files") && !f.offers("E-stop"));
    f.status(printing);
    f.screenshot("print-stop-button");
    // It takes the place of the files on every page with a menu.
    f.menu("Control");
    CHECK(!f.offers("Files") && f.offers("E-stop"));
    f.menu("E-stop");
    f.screenshot("emergency-stop");
    f.tap("Cancel");
    CHECK_EQUAL(f.mock.count("printer.emergency_stop"), 0U);
    // Pages without a menu have it at the top.
    f.ui->open<ObjectsScreen>();
    f.settle();
    f.screenshot("objects-stop-button");
    f.tap("E-stop");
    f.tap("Stop now");
    CHECK_EQUAL(f.mock.count("printer.emergency_stop"), 1U);
    CHECK_EQUAL(f.mock.count("printer.print.cancel"), 0U);
}

TEST(a_filament_profile_is_chosen_from_the_catalog)
{
    Fixture f;
    f.ui->open<ProfileScreen>(1);
    f.settle();
    f.tap("Generic");
    f.screenshot("profile-brand");
    f.tap("Snapmaker");
    f.tap("PETG");
    f.tap("TPU");
    f.tap("95A HF");
    f.tap("90A");
    f.screenshot("profile");
    f.tap("Other color");
    f.screenshot("color");
    f.tap("Use this color");
    f.tap("Save");
    f.settle();
    CHECK_EQUAL(f.mock.scripts().back(),
                "SET_PRINT_FILAMENT_CONFIG CONFIG_EXTRUDER=1 VENDOR='Snapmaker' FILAMENT_TYPE='TPU' FILAMENT_SUBTYPE='90A'");
}

TEST(shortened_names_keep_their_number)
{
    Fixture f;
    auto* label = f.ui->widgets().fitting_text(f.ui->root(), "Печатающая головка 3", 0, 0, 78, theme().small, theme().ink);
    const std::string shown = lv_label_get_text(label);
    CHECK(shown.size() > 6 && shown.substr(shown.size() - 3) == ". 3");
    // The whole name is still known.
    CHECK_EQUAL(Widgets::shown_text(label), "Печатающая головка 3");
}

TEST(heaters_can_be_turned_off_together)
{
    Fixture f;
    f.ui->restart_at<ControlsScreen>();
    f.settle();
    const auto offered = [&f] { return !lv_obj_is_hidden(lv_obj_get_parent(f.find("Turn off heaters"))); };
    CHECK(!offered());
    f.status(R"({"extruder1": {"temperature": 90, "target": 200}})");
    CHECK(offered());
    f.screenshot("heaters-on");
    f.tap("Turn off heaters");
    f.settle();
    CHECK_EQUAL(f.mock.scripts().back(), "TURN_OFF_HEATERS");
    // A print needs them.
    f.status(R"({"print_stats": {"state": "printing"}, "machine_state_manager": {"main_state": 1}})");
    CHECK(!offered());
}

TEST(gauges_lead_to_their_settings_from_home_and_during_a_print)
{
    Fixture f;
    f.tap("Bed");
    CHECK(f.shows("Heated bed temperature"));
    f.tap("Cancel");
    f.tap("Toolhead 1");
    CHECK(f.ui->is_open<ToolScreen>());
    f.back();
    f.tap("Chamber");
    CHECK(f.ui->is_open<FanScreen>());
    f.status(R"({"print_stats": {"state": "printing"}, "machine_state_manager": {"main_state": 1}, "toolhead": {"extruder": "extruder"}})");
    f.ui->restart_at<PrintScreen>();
    f.settle();
    f.tap("Bed");
    f.tap("6");
    f.tap("5");
    f.tap("Apply");
    f.settle();
    CHECK_EQUAL(f.mock.count("printer.control.bed_temp"), 1U);
    f.tap("Toolhead 1");
    CHECK(f.ui->is_open<ToolScreen>());
}

TEST(gauges_are_buttons)
{
    Fixture f;
    f.status(R"({"heater_bed": {"temperature": 58.4, "target": 60}})");
    f.ui->restart_at<ControlsScreen>();
    f.settle();
    CHECK(f.shows("of 60°"));
    f.tap("Heated bed");
    CHECK(f.shows("Heated bed temperature"));
    f.tap("Cancel");
    f.tap("Fans");
    CHECK(f.ui->is_open<FanScreen>());
}

TEST(a_toolhead_offers_what_can_be_done_with_it)
{
    Fixture f;
    f.ui->open<ToolScreen>(1);
    f.settle();
    CHECK(f.shows("Attach") && !f.shows("Park"));
    f.tap("Attach");
    f.settle();
    CHECK(f.shows("Filament") && f.shows("Nozzle"));
    // The first one is on the carriage, so it can only go back.
    f.status(R"({"toolhead": {"extruder": "extruder"}, "extruder": {"state": "ACTIVATE", "grab_valid_pin": true, "park_pin": false}})");
    f.ui->open<ToolScreen>(0);
    f.settle();
    CHECK(f.shows("Park") && !f.shows("Attach"));
}

TEST(lowering_a_fan_or_moving_the_bed_asks_first)
{
    Fixture f;
    f.status(R"({"fan": {"speed": 0.8}, "purifier": {"power_detected": true, "mode": 1, "inner_fan": {"speed": 0.5}, "exhaust_fan": {"speed": 0.2}, "inner_fan_work_time": 72000},
                 "print_stats": {"state": "printing"}, "machine_state_manager": {"main_state": 1}})");
    f.ui->open<FanScreen>();
    f.settle();
    f.screenshot("fans-cover");
    f.tap("Recirculation fan speed");
    f.screenshot("slider");
    f.tap("0%");
    f.tap("Apply");
    CHECK(f.shows("Lower the fan speed?"));
    f.tap("Cancel");
    f.status(R"({"print_stats": {"state": "standby"}, "machine_state_manager": {"main_state": 0}})");
    f.ui->restart_at<ControlsScreen>(ControlsScreen::Tab::movement);
    f.settle();
    f.screenshot("movement");
    // The last "+" belongs to Z.
    f.tap("+");
    CHECK(f.shows("Move the bed?"));
    f.accept();
    f.settle();
    CHECK_EQUAL(f.mock.scripts().size(), 1U);
    f.tap("+");
    f.settle();
    CHECK_EQUAL(f.mock.scripts().size(), 2U);
}

TEST(calibration_keeps_the_display_on)
{
    Fixture f;
    static uint32_t offset = 0;
    lv_tick_set_cb([] {
        return offset + static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    });
    f.status(R"({"machine_state_manager": {"main_state": 8}})");
    f.ui->open<ScrewsScreen>();
    f.settle();
    offset += 901 * 1000;
    f.settle();
    CHECK(!f.ui->asleep());
    f.ui->home();
    f.settle();
    offset += 901 * 1000;
    f.settle();
    CHECK(f.ui->asleep());
    // A question wakes it.
    f.mock.notify("notify_client_access", R"([{"clientid": "orca-1"}])");
    f.settle();
    CHECK(!f.ui->asleep());
}

TEST(sensitivity_and_lan_settings_work)
{
    Fixture f;
    f.status(R"({"defect_detection": {"main_enable": true, "noodle": {"enable": true, "sensitivity": "low"}, "clean_bed": {"enable": true, "sensitivity": "low"},
                 "wraphead": {"enable": false, "sensitivity": "medium"}}})");
    f.ui->open<MonitoringScreen>();
    f.settle();
    f.screenshot("monitoring");
    f.tap("    Sensitivity");
    f.tap("High");
    f.settle();
    CHECK(f.mock.requests.back().params.find("wraphead_sensitivity") != std::string::npos);
    f.mock.answer("server.client_manager.info", R"({"state": "success", "link_mode": 0, "access_code": "8421", "client_count": 2})");
    f.ui->open<LanScreen>();
    f.settle();
    CHECK(f.shows("8421"));
    f.screenshot("lan");
}

namespace {
// Fails when something on the page still looks like the first theme although another one is in use.
void check_theme(Fixture& f, const std::string& page)
{
    const auto& first = *themes().front();
    if (&theme() == &first) return;
    const uint32_t colors[]{first.page, first.menu, first.card_pressed, first.line, first.button_line, first.ink, first.subtle,
                            first.accent, first.on_accent, first.danger, first.good, first.caution, first.bad, first.target};
    const auto ours = [&colors](lv_color_t color) {
        return std::any_of(std::begin(colors), std::end(colors), [color](uint32_t own) { return lv_color_eq(color, lv_color_hex(own)); });
    };
    visit(f.ui->root(), [&](lv_obj_t* object) {
        const auto* font = lv_obj_get_style_text_font(object, LV_PART_MAIN);
        const bool found = ours(lv_obj_get_style_bg_color(object, LV_PART_MAIN)) || ours(lv_obj_get_style_text_color(object, LV_PART_MAIN)) ||
                           ours(lv_obj_get_style_border_color(object, LV_PART_MAIN)) ||
                           ours(lv_obj_get_style_image_recolor(object, LV_PART_MAIN)) ||
                           font == first.small.font || font == first.body.font || font == first.strong.font || font == first.title.font;
        if (found) throw std::runtime_error(page + " does not follow the theme: " + label_text(object));
    });
}

// The translated word for a toolhead, while a test looks at how it is shortened.
std::string toolhead_word;

// Every name of a toolhead still shows its number, however much of the name had to go.
void check_toolheads(Fixture& f, const std::string& page)
{
    if (toolhead_word.empty()) return;
    lv_obj_update_layout(f.ui->root());
    visit(f.ui->root(), [&](lv_obj_t* object) {
        const auto full = label_text(object);
        if (full.rfind(toolhead_word, 0) != 0) return;
        const std::string shown = lv_label_get_text(object);
        if (shown.find(full[toolhead_word.size()]) == std::string::npos) throw std::runtime_error(page + " shows \"" + shown + "\" for " + full);
    });
}

// Opens a screen from Home, draws it and goes back.
template<class T, class... Args>
void visit_screen(Fixture& f, const std::string& name, Args&&... args)
{
    f.ui->open<T>(std::forward<Args>(args)...);
    f.settle();
    if (&theme() == themes().front() && toolhead_word.empty()) f.screenshot("all-" + name);
    check_theme(f, name);
    check_toolheads(f, name);
    f.back();
    if (!f.shows("Choose a file")) throw std::runtime_error(name + " did not return home");
}

// A theme that has nothing in common with the first one.
Theme other_theme()
{
    Theme other{};
    other.name = "Other";
    uint32_t color = 0x102030;
    for (auto* role : {&other.page, &other.menu, &other.card, &other.card_pressed, &other.line, &other.track, &other.button,
                       &other.button_pressed, &other.button_line, &other.button_line_disabled, &other.ink, &other.subtle, &other.disabled,
                       &other.accent, &other.on_accent, &other.danger, &other.danger_pressed, &other.on_danger,
                       &other.good, &other.caution, &other.bad, &other.target}) {
        *role = color += 0x040302;
    }
    other.small = {&lv_font_montserrat_14, 14};
    other.body = other.strong = {&lv_font_montserrat_16, 16};
    other.title = other.large = other.huge = {&lv_font_montserrat_24, 24};
    other.radius = 9;
    other.patch_radius = 7;
    return other;
}
}

namespace {
// Waits for work in a background thread.
bool wait_for(Fixture& f, const std::function<bool()>& done, double seconds = 5)
{
    return run_until(f.mock, f.printer, done, seconds, [&f] { f.ui->refresh(); });
}
// Adds the printer's pictures and texts, if U1_GUI_RESOURCES names a directory that has them.
Ui::Options with_resources(Ui::Options options = {})
{
    if (const char* resources = std::getenv("U1_GUI_RESOURCES")) options.resources = resources;
    return options;
}
}

TEST(timelapses_are_chosen_exported_and_deleted)
{
    FakeRoot root("ui-videos");
    root.write("v/1.mp4", "one");
    Storage storage(root.path.string());
    Ui::Options options;
    options.storage = &storage;
    Fixture f(std::move(options));
    f.mock.answer("camera.get_timelapse_instance", R"({"state": "success", "instances": [
        {"date_index": "20261201-1", "gcode_name": "cube", "generate_date": "2026-12-01 10:11", "video_path": "/v/1.mp4", "video_duration": "00:12"},
        {"date_index": "20261203-1", "gcode_name": "vase", "generate_date": "2026-12-03 08:00", "video_path": "/v/3.mp4", "video_duration": "00:31"}]})");
    f.mock.hold("camera.get_timelapse_instance");
    f.ui->open<TimelapseScreen>();
    f.settle();
    CHECK(f.shows("Loading files..."));
    f.mock.release("camera.get_timelapse_instance");
    f.mock.reply(R"({"state": "success", "instances": [
        {"date_index": "20261201-1", "gcode_name": "cube", "generate_date": "2026-12-01 10:11", "video_path": "/v/1.mp4", "video_duration": "00:12"},
        {"date_index": "20261203-1", "gcode_name": "vase", "generate_date": "2026-12-03 08:00", "video_path": "/v/3.mp4", "video_duration": "00:31"}]})");
    f.settle();
    CHECK(f.disabled("Export to USB") && f.disabled("Delete"));
    f.tap("cube");
    f.screenshot("timelapse");
    f.tap("Export to USB");
    CHECK(wait_for(f, [&] { return f.shows("Export successful"); }));
    CHECK(root.has("mnt/udisk/cube-20261201-1.mp4"));
    f.tap("vase");
    f.tap("Delete");
    f.accept();
    f.settle();
    CHECK_EQUAL(f.mock.count("camera.delete_timelapse_instance"), 1U);
    f.status(printing);
    f.tap("vase");
    f.tap("cube");
    f.tap("Export to USB");
    CHECK(f.shows("Export one video at a time during a print"));
    f.mock.answer("camera.get_timelapse_instance", R"({"state": "success", "instances": []})");
    f.printer.query(Query::timelapses);
    f.settle();
    CHECK(f.shows("No timelapse videos available"));
}

TEST(service_switches_ask_first)
{
    FakeRoot root("ui-switches");
    System system(root.path.string());
    Ui::Options options;
    options.system = &system;
    Fixture f(std::move(options));
    f.status(R"({"machine_state_manager": {"main_state": 0, "maintenance_mode": 0}})");
    f.ui->open<MaintenanceScreen>();
    f.settle();
    lv_obj_scroll_to_y(lv_obj_get_parent(lv_obj_get_parent(f.find("Root access"))), 1000, LV_ANIM_OFF);
    f.screenshot("maintenance-switches");
    f.tap("Root access");
    f.screenshot("root-access");
    f.tap("Cancel");
    CHECK(root.calls().empty());
    f.tap("Root access");
    f.tap("Enable");
    CHECK(wait_for(f, [&] { return f.shows("Root access granted"); }));
    CHECK(f.ui->settings().root_access());
    f.tap("Advanced mode");
    f.tap("Enable");
    CHECK(wait_for(f, [&] { return f.shows("Advanced mode enabled"); }));
    f.tap("Maintenance mode");
    f.tap("Enable");
    CHECK_EQUAL(f.mock.scripts().back(), "SET_MAINTENANCE_MODE VALUE=1");
    f.status(R"({"machine_state_manager": {"maintenance_mode": 1}})");
    f.tap("Maintenance mode");
    CHECK_EQUAL(f.mock.scripts().back(), "SET_MAINTENANCE_MODE VALUE=0");
}

TEST(root_access_comes_back_after_a_restart)
{
    FakeRoot root("ui-ssh");
    System system(root.path.string());
    std::ofstream(root.path / "prefs.options") << "root_access 1\n";
    Ui::Options options;
    options.system = &system;
    options.preferences = (root.path / "prefs").string();
    Fixture f(std::move(options));
    CHECK(wait_for(f, [&] { return root.called("S50dropbear start --force"); }));
}

TEST(firmware_is_installed_from_a_file)
{
    FakeRoot root("ui-firmware");
    System system(root.path.string());
    Ui::Options options;
    options.system = &system;
    Fixture f(std::move(options));
    f.ui->open<FirmwareScreen>();
    f.settle();
    f.screenshot("firmware");
    f.tap("Install from a file");
    CHECK(f.shows("No firmware file found"));
    f.screenshot("firmware-files-none");
    root.write("mnt/udisk/U1_2.3.0_upgrade.bin", "\x88\x1a\x47\xdf");
    f.tap("Refresh");
    f.screenshot("firmware-files");
    f.tap("U1_2.3.0_upgrade.bin");
    f.screenshot("firmware-files-confirm");
    f.accept();
    CHECK_EQUAL(f.mock.count("system.upgrade"), 1U);
    CHECK(!f.ui->is_open<FirmwareFilesScreen>());
    f.settle();
    CHECK(f.shows("Installing. Keep the printer on.*"));
    Indicators signals;
    signals.update = {"upgrading", "", "", 40};
    f.ui->set_indicators(signals);
    f.settle();
    CHECK(f.shows("Installing. Keep the printer on. 40%"));
    f.screenshot("firmware-installing");
    signals.update = {"failed", "", "Wrong file", 0};
    f.ui->set_indicators(signals);
    f.settle();
    CHECK(f.shows("Wrong file"));
    CHECK(!f.disabled("Install from a file"));
}

TEST(care_guides_record_the_work_at_the_end)
{
    Fixture f(with_resources());
    f.status(R"({"purifier": {"power_detected": true, "inner_fan_work_time": 7200}})");
    f.ui->open<UsageScreen>();
    f.settle();
    f.tap("Lubricate");
    CHECK(f.shows("Apply lithium grease"));
    f.screenshot("care-grease");
    f.tap("Next");
    f.screenshot("care-pins");
    f.back();
    CHECK(f.shows("Apply lithium grease"));
    f.tap("Next");
    f.tap("Done");
    CHECK(f.mock.scripts().empty());
    f.accept();
    f.settle();
    CHECK_EQUAL(f.mock.scripts().back(), "RESET_EXTRUDER_MAINTENANCE_COUNT");
    CHECK(!f.ui->is_open<CareGuideScreen>());
    f.tap("Replace filter");
    f.screenshot("care-filter");
    f.tap("Done");
    f.accept();
    CHECK_EQUAL(f.mock.count("printer.control.purifier"), 1U);
}

TEST(a_network_cable_is_shown)
{
    Fixture f;
    f.ui->open<SettingsScreen>();
    f.settle();
    CHECK(!f.shows("Ethernet"));
    Indicators signals;
    signals.ethernet = "192.168.7.20";
    f.ui->set_indicators(signals);
    f.settle();
    CHECK(f.shows("Ethernet") && f.shows("192.168.7.20"));
    f.screenshot("settings-ethernet");
}

namespace {
const char* spool_list = R"([
    {"id": 12, "remaining_weight": 642, "initial_weight": 1000, "remaining_length": 215000, "last_used": "2026-12-23T09:00:00Z", "location": "Shelf B2",
     "extra": {"card_uids": "\"0102\""}, "filament": {"name": "Matte Teal", "material": "PLA", "color_hex": "2FB5A8", "diameter": 1.75, "vendor": {"name": "Polymaker"}}},
    {"id": 31, "remaining_weight": 188, "initial_weight": 1000, "last_used": "2026-12-22T09:00:00Z",
     "filament": {"name": "Orange", "material": "PETG", "color_hex": "F28A30", "vendor": {"name": "Generic"}}},
    {"id": 44, "remaining_weight": 455, "initial_weight": 500, "registered": "2026-12-23T12:00:00Z",
     "filament": {"name": "90A White", "material": "TPU", "color_hex": "F5F4EB", "vendor": {"name": "Snapmaker"}}},
    {"id": 27, "remaining_weight": 260, "initial_weight": 1000, "last_used": "2026-12-19T09:00:00Z",
     "filament": {"name": "Silk Purple", "material": "PLA", "color_hex": "7A4FC0", "vendor": {"name": "Polymaker"}}}])";

// The interface of a printer with Spoolman. `linking` is whether SpoolLink is there too.
struct SpoolFixture : Fixture {
    explicit SpoolFixture(bool linking = true)
    {
        mock.answer("server.info", linking ? R"({"klippy_state": "ready", "components": ["spoolman", "spoollink"]})"
                                           : R"({"klippy_state": "ready", "components": ["spoolman"]})");
        mock.answer("printer.objects.list", R"({"objects": ["gcode_macro SET_SPOOL_ID"]})");
        mock.answer("server.spoolman.status", R"({"spoolman_connected": true, "spool_id": 31})");
        mock.answer("server.spoolman.proxy", spool_list);
        // The first connection was made without all this.
        mock.drop_connection();
        const auto wait = [this](bool ready) {
            if (!run_until(mock, printer, [&] { return printer.state().ready == ready; }, 5, [this] { ui->refresh(); })) throw std::runtime_error("No change");
        };
        wait(false);
        wait(true);
        settle();
        status(R"({"print_task_config": {"filament_type": ["PLA", "PETG", "NONE", "PLA"], "filament_sub_type": ["Matte", "NONE", "NONE", "Silk"],
                   "filament_vendor": ["Polymaker", "Generic", "NONE", "Polymaker"], "filament_exist": [true, true, true, true],
                   "filament_color_rgba": ["2FB5A8FF", "F28A30FF", "FFFFFFFF", "7A4FC0FF"], "filament_spool_id": [12, 31, 0, 27]},
                   "filament_detect": {"info": [{"CARD_UID": [1, 2]}, {}, {"CARD_UID": [4, 162]}, {}]}})");
    }
};
}

TEST(the_filament_page_offers_spoolman_only_where_it_is)
{
    {
        Fixture f;
        f.ui->open<FilamentScreen>();
        f.settle();
        CHECK(f.shows("Load") && f.shows("Unload") && !f.shows("Spoolman"));
    }
    SpoolFixture f;
    f.ui->open<SpoolsScreen>();
    f.settle();
    f.back();
    f.ui->open<FilamentScreen>();
    f.settle();
    f.screenshot("spools-filament");
    CHECK(f.shows("Load") && f.shows("Unload") && f.shows("Spoolman"));
    CHECK(f.shows("642 g left") && f.shows("Unknown tag") && f.shows("Tap to link"));
    f.tap("Tap to link");
    CHECK(f.ui->is_open<SpoolsScreen>());
}

TEST(a_tag_is_linked_from_the_list)
{
    SpoolFixture f;
    f.ui->open<SpoolmanScreen>();
    f.ui->open<SpoolsScreen>(2);
    f.settle();
    f.screenshot("spools-choose");
    // Nothing is known about the filament, so nothing can match. The newest spool comes first.
    CHECK(f.shows("Toolhead 3, new tag") && !f.shows("Best matches") && f.shows("Enter by hand"));
    CHECK(f.shows("PLA Matte Teal") && f.shows("Toolhead 1") && f.shows("Unused"));
    CHECK_EQUAL(f.printer.state().spoolman.spools.front().id, 44);
    f.tap("TPU 90A White");
    f.screenshot("spools-confirm");
    CHECK(f.shows("Link this tag?"));
    f.tap("Link and use");
    CHECK_EQUAL(f.mock.scripts().back(), "SET_SPOOL_ID CHANNEL=2 SPOOL_ID=44");
    CHECK(f.ui->is_open<SpoolmanScreen>());
    f.screenshot("spools-overview");
    CHECK(f.shows("188 g") && f.shows("#27") && f.shows("Tap to link a spool"));
    f.back();
}

TEST(a_toolhead_with_a_spool)
{
    SpoolFixture f;
    f.ui->open<SpoolsScreen>(0);
    f.settle();
    f.screenshot("spools-matches");
    // Only PLA, and the closest color first.
    CHECK(f.shows("Best matches") && f.shows("PLA Silk Purple") && !f.shows("PETG Orange"));
    f.tap("All");
    f.settle();
    CHECK(f.shows("PETG Orange"));
    f.back();
    f.ui->open<SpoolScreen>(12, 0);
    f.settle();
    f.screenshot("spools-detail");
    CHECK(f.shows("PLA Matte Teal") && f.shows("Tag linked") && f.shows("Shelf B2") && f.shows("of 1000 g, about 215 m"));
    f.tap("Remove spool");
    f.screenshot("spools-remove");
    // News about spools leaves the question open.
    f.mock.notify("notify_spoolman_status_changed", R"([{"spoolman_connected": true}])");
    f.settle();
    CHECK(f.shows("Remove this spool?"));
    f.tap("Remove");
    CHECK_EQUAL(f.mock.scripts().back(), "SET_SPOOL_ID CHANNEL=0 SPOOL_ID=0");
    f.status(R"({"print_task_config": {"filament_spool_id": [0, 31, 0, 27]}})");
    CHECK(f.shows("No spool") && f.shows("Choose spool") && f.disabled("Remove spool"));
}

TEST(tags_can_be_read_from_the_pages)
{
    SpoolFixture f;
    f.ui->open<SpoolmanScreen>();
    f.settle();
    f.tap(LV_SYMBOL_REFRESH);
    f.settle();
    CHECK_EQUAL(f.mock.scripts().back(), "FILAMENT_DT_UPDATE CHANNEL=0\nFILAMENT_DT_UPDATE CHANNEL=1\nFILAMENT_DT_UPDATE CHANNEL=2\nFILAMENT_DT_UPDATE CHANNEL=3");
    CHECK(f.shows("Reading tags..."));
    f.status(R"({"filament_detect": {"info": [{"CARD_EVENT_TIME": 1}, {"CARD_EVENT_TIME": 1}, {"CARD_EVENT_TIME": 1}, {"CARD_EVENT_TIME": 1}]}})");
    f.settle();
    CHECK(f.shows("No tags found"));
    // A match leaves the choice of a spool.
    f.ui->open<SpoolsScreen>(0);
    f.settle();
    f.tap("Read tag");
    f.settle();
    CHECK_EQUAL(f.mock.scripts().back(), "FILAMENT_DT_UPDATE CHANNEL=0");
    f.mock.answer("server.spoolman.proxy", R"({"id": 12, "extra": {"card_uids": "\"0102\""}, "filament": {"name": "Matte Teal", "material": "PLA"}})");
    f.status(R"({"filament_detect": {"info": [{"CARD_UID": [1, 2], "CARD_EVENT_TIME": 2}, {}, {}, {}]}})");
    f.settle(2);
    CHECK(f.ui->is_open<SpoolmanScreen>());
    CHECK(f.shows("Tag matched to spool #12"));
}

TEST(spoolman_without_a_spool_for_each_toolhead)
{
    SpoolFixture f(false);
    f.ui->open<FilamentScreen>();
    f.settle();
    CHECK(!f.shows("Unknown tag"));
    f.tap("Spoolman");
    f.settle();
    CHECK(f.ui->is_open<SpoolsScreen>() && f.shows("In use"));
    f.tap("PLA Matte Teal");
    f.tap("Use this spool");
    CHECK_EQUAL(f.mock.count("server.spoolman.post_spool_id"), 1U);
    f.mock.notify("notify_active_spool_set", R"([{"spool_id": 12}])");
    f.settle();
    CHECK(f.shows("In use") && f.disabled("In use"));
}

TEST(spoolman_that_cannot_be_reached)
{
    SpoolFixture f;
    f.ui->open<SpoolmanScreen>();
    f.settle();
    CHECK(f.shows("Toolhead 1"));
    f.mock.notify("notify_spoolman_status_changed", R"([{"spoolman_connected": false}])");
    f.settle();
    f.screenshot("spools-unreachable");
    CHECK(f.shows("Can't reach Spoolman"));
    f.tap("Try again");
    f.settle();
    CHECK(f.shows("Toolhead 1"));
}

TEST(long_lists_of_spools_have_pages)
{
    SpoolFixture f;
    std::string many = "[";
    for (int id = 1; id <= 45; ++id) {
        many += (id > 1 ? "," : "") + std::string("{\"id\": ") + std::to_string(id) + ", \"filament\": {\"name\": \"Spool " + std::to_string(id) + "\"}}";
    }
    f.mock.answer("server.spoolman.proxy", many + "]");
    f.ui->open<SpoolsScreen>();
    f.settle(.2);
    CHECK(f.shows("1 / 3") && f.shows("Spool 45") && !f.shows("Spool 25"));
    f.tap(LV_SYMBOL_RIGHT);
}

namespace {
// Opens nearly every page there is.
void visit_every_screen(Fixture& f)
{
    visit_screen<SettingsScreen>(f, "settings");
    visit_screen<AboutScreen>(f, "about");
    visit_screen<TimeoutScreen>(f, "timeout");
    visit_screen<ReturnHomeScreen>(f, "return-home-page");
    visit_screen<LanguageScreen>(f, "language");
    visit_screen<PreferencesScreen>(f, "preferences");
    visit_screen<MonitoringScreen>(f, "monitoring");
    visit_screen<ControlsScreen>(f, "controls");
    visit_screen<ControlsScreen>(f, "controls2", ControlsScreen::Tab::toolheads);
    visit_screen<ControlsScreen>(f, "controls3", ControlsScreen::Tab::movement);
    visit_screen<FanScreen>(f, "fan");
    visit_screen<ToolScreen>(f, "tool", 1);
    visit_screen<NozzleScreen>(f, "nozzle", 1);
    visit_screen<FilesScreen>(f, "files", true);
    visit_screen<FileScreen>(f, "file", std::string(".udisk/a.gcode"));
    visit_screen<FileScreen>(f, "file2", std::string("a.3mf"));
    visit_screen<PrintScreen>(f, "print");
    visit_screen<ObjectsScreen>(f, "objects");
    visit_screen<FilamentScreen>(f, "filament");
    visit_screen<ProfileScreen>(f, "profile", 2);
    visit_screen<SpoolmanScreen>(f, "spoolman");
    visit_screen<SpoolsScreen>(f, "spools", 1);
    visit_screen<SpoolScreen>(f, "spool", 5, 1);
    visit_screen<FeederScreen>(f, "feeder", false);
    visit_screen<ManualLoadScreen>(f, "manualload");
    visit_screen<MessagesScreen>(f, "messages");
    visit_screen<MaintenanceScreen>(f, "maintenance");
    visit_screen<IdentityScreen>(f, "identity");
    visit_screen<FirmwareScreen>(f, "firmware");
    visit_screen<UsageScreen>(f, "usage");
    visit_screen<StorageScreen>(f, "storage");
    visit_screen<LanScreen>(f, "lan");
    visit_screen<NetworkScreen>(f, "network");
    visit_screen<SavedNetworksScreen>(f, "savednetworks");
    visit_screen<JoinNetworkScreen>(f, "joinnetwork", JoinNetworkScreen::Kind::hidden);
    visit_screen<JoinNetworkScreen>(f, "joinnetwork2", JoinNetworkScreen::Kind::saved, WifiNetwork{"Workshop", WifiSecurity::wpa, -40});
    visit_screen<CalibrationScreen>(f, "calibration");
    visit_screen<OffsetScreen>(f, "offset");
    visit_screen<ScrewsScreen>(f, "screws");
    visit_screen<FeederServiceScreen>(f, "feederservice");
    visit_screen<TimelapseScreen>(f, "timelapse");
    visit_screen<FirmwareFilesScreen>(f, "firmware-files", [](const std::string&) { return false; });
    visit_screen<CertificationScreen>(f, "certifications");
    visit_screen<MessageScreen>(f, "message", DeviceMessage{9, "Low storage", 531, 0, 2});
    visit_screen<ColorScreen>(f, "colorscreen", 0x445566U, [](uint32_t) {});
}
}

TEST(every_screen_can_be_opened_and_left)
{
    Fixture f;
    visit_every_screen(f);
}

// A button that is filled with the accent color looks as if it was switched on, so only what is chosen may have it.
TEST(buttons_do_not_look_switched_on)
{
    Fixture f;
    f.status(R"({"print_stats": {"state": "printing", "filename": "a.gcode"},
                 "machine_state_manager": {"main_state": 1}})");
    f.ui->dialogs().confirm("Question", "Text", "Yes", [] {});
    f.settle();
    for (const char* name : {"Yes", "Cancel"}) {
        auto* button = lv_obj_get_parent(f.find(name));
        CHECK(lv_color_eq(lv_obj_get_style_bg_color(button, LV_PART_MAIN), lv_color_hex(theme().button)));
    }
    f.ui->dialogs().close();
    f.ui->open<PrintScreen>();
    f.settle();
    for (const char* name : {"Pause", "Stop", "Skip objects"}) {
        auto* button = lv_obj_get_parent(f.find(name));
        CHECK(lv_color_eq(lv_obj_get_style_bg_color(button, LV_PART_MAIN), lv_color_hex(theme().button)));
    }
}

// The preview can only open pages that still work the way it expects, and says so if one does not.
TEST(the_preview_shows_every_screen)
{
    namespace fs = std::filesystem;
    const auto directory = fs::temp_directory_path() / ("u1-gui-gallery-" + std::to_string(getpid()));
    CHECK_EQUAL(app::write_gallery(directory), 0);
    std::set<std::string> pictures;
    std::size_t count = 0;
    for (const auto& file : fs::directory_iterator(directory)) {
        std::ifstream stream(file.path(), std::ios::binary);
        pictures.emplace(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
        ++count;
    }
    fs::remove_all(directory);
    CHECK(count > 90);
    // A page that did not open would look like another one.
    CHECK_EQUAL(pictures.size(), count);
}

// Pages must not contain colors or fonts of their own, or a second theme would only change a part of them.
TEST(every_screen_follows_the_theme)
{
    static const auto other = other_theme();
    use_theme(other);
    const struct Restore {
        ~Restore() { use_theme(*themes().front()); }
    } restore;
    Fixture f;
    visit_every_screen(f);
}

TEST(toolheads_keep_their_numbers_in_every_language)
{
    const struct Restore {
        ~Restore() { toolhead_word.clear(); }
    } restore;
    for (const std::string word : {"Tête d'impression ", "Печатающая головка ", "ツールヘッド"}) {
        FakeRoot root("ui-names");
        std::string english, local;
        for (const char* number : {"1", "2", "3", "4"}) {
            const std::string separator = english.empty() ? "{" : ", ";
            english += separator + "\"nozzle" + number + "\": \"Toolhead " + number + "\"";
            local += separator + "\"nozzle" + number + "\": \"" + word + number + "\"";
        }
        root.write("locales/en-GB.json", english + "}");
        root.write("locales/de-DE.json", local + "}");
        Ui::Options options;
        options.resources = root.path.string();
        Fixture f(std::move(options));
        f.ui->translator().select("de-DE");
        toolhead_word = word;
        f.ui->rebuild();
        visit_every_screen(f);
        // With a material behind it.
        f.open_file();
        f.tap("Next");
        check_toolheads(f, "mapping");
        f.tap("Filament 1*");
        check_toolheads(f, "the choice of a toolhead");
    }
}

TEST(the_menu_leads_to_the_main_pages)
{
    Fixture f;
    f.menu("Control");
    CHECK(f.ui->is_open<ControlsScreen>());
    f.menu("Filament");
    CHECK(f.ui->is_open<FilamentScreen>() && !f.ui->is_open<ControlsScreen>());
    f.menu("Settings");
    f.tap("About");
    // From a page further in, back to the start of the same part.
    f.menu("Settings");
    CHECK(f.ui->is_open<SettingsScreen>() && !f.ui->is_open<AboutScreen>());
    f.menu("Files");
    f.tap("Select");
    f.settle();
    CHECK(f.shows("Tap the files to delete or export."));
    // A selection does not hold anybody up.
    f.menu("Home");
    CHECK(!f.ui->is_open<FilesScreen>() && f.shows("Ready to print"));
}

// Sets up LVGL, then runs the tests that match the argument.
int main(int argc, char** argv)
{
    lv_init();
    lv_tick_set_cb([] {
        return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    });
    return check::run(argc, argv);
}

namespace {
// The list on the current page.
lv_obj_t* page_list(Fixture& f) { return Widgets::find_scroll(lv_obj_get_child(f.ui->root(), -1)); }
}

TEST(lists_keep_their_place)
{
    Fixture f;
    f.ui->open<SettingsScreen>();
    f.settle();
    lv_obj_scroll_to_y(page_list(f), 150, LV_ANIM_OFF);
    f.tap("About");
    CHECK_EQUAL(lv_obj_get_scroll_y(page_list(f)), 0);
    f.back();
    CHECK_EQUAL(lv_obj_get_scroll_y(page_list(f)), 150);
    // A new visit starts at the top.
    f.back();
    f.ui->open<SettingsScreen>();
    f.settle();
    CHECK_EQUAL(lv_obj_get_scroll_y(page_list(f)), 0);
}

TEST(print_options_keep_their_place)
{
    Fixture f;
    f.mock.answer("server.files.metadata", R"({"filament_used_mm": [1], "filament_type": "PLA"})");
    f.ui->open<JobOptionsScreen>(std::make_shared<PrintDraft>("a.gcode", f.printer.state(), f.printer));
    f.settle();
    f.tap("Advanced options");
    lv_obj_scroll_to_y(page_list(f), 150, LV_ANIM_OFF);
    f.tap("Unload toolhead 4 after print");
    CHECK_EQUAL(lv_obj_get_scroll_y(page_list(f)), 150);
}

TEST(reprint_only_needs_the_toolheads_of_the_job)
{
    const auto offers = [](const std::string& used) {
        Fixture f;
        f.status(R"({"print_stats": {"state": "complete", "filename": "a.gcode"}, "print_task_config": {
                     "filament_exist": [true, true, true, false],
                     "reprint_info": {"extruder_map_table": [0, 1, 2, 3, 0, 0])" + used + "}}}");
        f.ui->open<PrintScreen>();
        f.settle();
        f.tap("Print again");
        return f.shows("Change");
    };
    CHECK(offers(R"(, "extruders_used": [true, false, false, false])"));
    CHECK(!offers(R"(, "extruders_used": [false, false, false, true])"));
    // Without that information every toolhead counts.
    CHECK(!offers(""));
}

TEST(a_lost_toolhead_is_not_called_docked)
{
    Fixture f;
    f.status(R"({"extruder1": {"state": "UNKNOWN"}, "toolhead": {"extruder": "extruder"}})");
    f.ui->open<ToolScreen>(1);
    f.settle();
    CHECK(f.shows("Not in its dock"));
    f.screenshot("tool-lost");
    f.status(R"({"extruder1": {"state": "PARKED"}})");
    CHECK(f.shows("In its dock"));
    f.status(R"({"extruder1": {"state": "ACTIVATE"}})");
    CHECK(f.shows("Attached"));
}

TEST(answers_name_what_they_do)
{
    Fixture f;
    f.status(R"({"print_stats": {"state": "printing", "filename": "a.gcode"}, "machine_state_manager": {"main_state": 1}})");
    f.settle();
    f.tap("Stop");
    CHECK(f.shows("Keep printing"));
    CHECK(!f.shows("Cancel"));
    f.screenshot("stop-print");
    f.tap("Keep printing");
    CHECK_EQUAL(f.mock.count("printer.print.cancel"), 0U);
    f.tap("Stop");
    f.tap("Stop print");
    CHECK_EQUAL(f.mock.count("printer.print.cancel"), 1U);
}

TEST(the_newest_files_come_first)
{
    Fixture f;
    f.mock.answer("server.files.list", R"([{"path": "a.gcode", "modified": 10.5}, {"path": "b.gcode", "modified": 30},
                                           {"path": "c.gcode", "modified": 20}, {"path": "0.gcode", "modified": 10.5}])");
    f.ui->open<FilesScreen>();
    f.settle();
    std::string order;
    for (const auto& file : f.printer.state().files) order += file.path.substr(0, 1);
    CHECK_EQUAL(order, "bc0a");
}

TEST(alerts_wait_for_an_update_to_end)
{
    Fixture f;
    Indicators signals;
    signals.update.state = "upgrading";
    f.ui->set_indicators(signals);
    f.mock.notify("notify_exception_notification", R"([{"id": 523, "index": 0, "code": 1, "message": "Problem", "level": 2}])");
    f.settle();
    CHECK(!f.shows("Got it"));
    signals.update.state = "failed";
    f.ui->set_indicators(signals);
    f.settle();
    CHECK(f.shows("Got it"));
}

TEST(a_password_can_be_read_and_corrected)
{
    Fixture f;
    lv_obj_t* field = nullptr;
    lv_obj_t* keys = nullptr;
    const auto look = [&] {
        f.settle();
        field = keys = nullptr;
        visit(f.ui->root(), [&](lv_obj_t* object) {
            if (lv_obj_check_type(object, &lv_textarea_class)) field = object;
            if (lv_obj_check_type(object, &lv_keyboard_class)) keys = object;
        });
        CHECK(field && keys);
    };
    f.ui->open<JoinNetworkScreen>(JoinNetworkScreen::Kind::hidden);
    look();
    f.tap("Next");
    CHECK(f.shows("Enter the name of the network first."));
    // The check mark goes from the name to the password.
    lv_textarea_set_text(field, "Workshop");
    lv_obj_send_event(field, LV_EVENT_READY, nullptr);
    look();
    CHECK(f.shows("Join Workshop"));
    CHECK(lv_textarea_get_password_mode(field));
    f.tap(LV_SYMBOL_EYE_OPEN);
    CHECK(!lv_textarea_get_password_mode(field));
    f.screenshot("password-shown");
    f.tap(LV_SYMBOL_EYE_CLOSE);
    CHECK(lv_textarea_get_password_mode(field));
    // The keyboard goes away and comes back.
    lv_obj_send_event(keys, LV_EVENT_CANCEL, nullptr);
    CHECK(lv_obj_is_hidden(keys));
    lv_obj_send_event(field, LV_EVENT_CLICKED, nullptr);
    CHECK(!lv_obj_is_hidden(keys));
    lv_textarea_set_text(field, "typing error");
    lv_obj_send_event(field, LV_EVENT_READY, nullptr);
    f.settle();
    CHECK(f.shows("Check the network name and password, then try again."));
    CHECK_EQUAL(std::string(lv_textarea_get_text(field)), "typing error");
    // The name can still be corrected.
    f.back();
    look();
    CHECK_EQUAL(std::string(lv_textarea_get_text(field)), "Workshop");
}


TEST(a_file_that_was_sent_again_shows_its_new_picture)
{
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / ("u1-gui-pictures-" + std::to_string(getpid()));
    fs::create_directories(root / ".thumbs");
    const auto draw = [root](const char* color) {
        const auto command = "python3 -c \"import zlib,struct;c=lambda t,d:struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d));"
                             "open('" + (root / ".thumbs/a-48x48.png").string() + "','wb').write(b'\\x89PNG\\r\\n\\x1a\\n'+c(b'IHDR',struct.pack('>IIBBBBB',48,48,8,2,0,0,0))"
                             "+c(b'IDAT',zlib.compress((b'\\0'+bytes([" + color + "])*48)*48))+c(b'IEND',b''))\"";
        CHECK_EQUAL(std::system(command.c_str()), 0);
    };
    Fixture f;
    f.mock.answer("server.files.roots", R"([{"name": "gcodes", "path": ")" + root.string() + R"("}])");
    f.mock.answer("server.files.list", R"([{"path": "a.gcode", "modified": 1}])");
    CHECK(f.printer.query(Query::roots));
    draw("255,0,0");
    f.ui->open<FilesScreen>();
    f.settle();
    const auto shown = [&f] {
        lv_obj_t* picture = nullptr;
        visit(f.ui->root(), [&](lv_obj_t* object) {
            if (lv_obj_check_type(object, &lv_image_class)) picture = object;
        });
        CHECK(picture);
        lv_area_t area;
        lv_obj_get_coords(picture, &area);
        lv_obj_invalidate(f.ui->root());
        lv_refr_now(f.display);
        return pixels[static_cast<std::size_t>((area.y1 + 19) * width + area.x1 + 19)] & 0xffffff;
    };
    CHECK_EQUAL(shown(), 0xff0000U);
    draw("0,0,255");
    f.tap(LV_SYMBOL_REFRESH);
    f.settle();
    CHECK_EQUAL(shown(), 0x0000ffU);
    fs::remove_all(root);
}
