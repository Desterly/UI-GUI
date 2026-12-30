// Tests of the Moonraker client against a printer that is played by the test. They cover the connection, the lanes,
// G-code sequences, and what is sent for each action.

#include "printer/offset_guide.hpp"
#include "check.hpp"
#include "mock_printer.hpp"

#include <algorithm>

namespace {
// A client that is connected to a printer that is ready.
struct Fixture {
    MockPrinter mock;
    Moonraker printer{mock.path()};
    const PrinterState& state = printer.state();

    Fixture() { connect(); }
    // Waits until the client has everything it asks for at the beginning.
    void connect()
    {
        if (!until([this] { return state.ready; })) throw std::runtime_error("The printer never became ready");
        run_for(mock, printer, .02);
        mock.mark();
    }
    // Runs both sides until something is true.
    bool until(const std::function<bool()>& done, double seconds = 5) { return run_until(mock, printer, done, seconds); }
    // Gives both sides time to deal with everything that was sent.
    void settle() { run_for(mock, printer, .03); }
    // Sends a status update and lets the client take it in.
    void status(const std::string& json)
    {
        mock.status(json);
        settle();
    }
    // Puts the printer into a print.
    void printing(const char* job = "printing")
    {
        status(std::string(R"({"print_stats": {"state": ")") + job + R"("}, "machine_state_manager": {"main_state": 1}})");
    }
    // Answers one held script and lets the client react.
    void finish_step()
    {
        mock.reply();
        settle();
    }
};

constexpr const char* script = "printer.gcode.script";
}

TEST(stop_is_accepted_while_a_start_is_unanswered)
{
    Fixture f;
    f.mock.hold("server.files.start_local_print");
    CHECK(f.printer.start("a.gcode", JobOptions{}));
    f.settle();
    f.printing();
    CHECK(f.printer.print(PrintAction::cancel));
    CHECK(!f.printer.print(PrintAction::cancel) || f.mock.count("printer.print.cancel") <= 1);
    f.settle();
    CHECK_EQUAL(f.mock.count("printer.print.cancel"), 1U);
}

TEST(settings_are_accepted_while_the_printer_moves)
{
    Fixture f;
    f.mock.hold(script);
    CHECK(f.printer.home_axes(false));
    CHECK(f.printer.set(Control::fan, 50));
    CHECK(f.printer.set(Control::light, 0));
    CHECK(!f.printer.jog(0, 1));
    CHECK_EQUAL(f.printer.refusal(), "The printer is still working on the last request");
    f.settle();
    CHECK(f.state.busy);
    f.finish_step();
    CHECK(!f.state.busy);
    CHECK_EQUAL(f.state.message, "Homed");
}

TEST(a_late_error_is_reported)
{
    Fixture f;
    f.mock.hold(script);
    CHECK(f.printer.home_axes(false));
    f.until([] { return false; }, 16);
    CHECK_EQUAL(f.state.message, "Still waiting for the printer...");
    CHECK(f.state.busy);
    f.mock.fail("Probe triggered prior to movement");
    f.settle();
    CHECK_EQUAL(f.state.message, "Probe triggered prior to movement");
}

TEST(coded_errors_are_readable)
{
    Fixture f;
    f.mock.hold(script);
    CHECK(f.printer.home_axes(false));
    f.settle();
    f.mock.fail(R"({"coded": "0003-0530-0000-0010", "msg": "The plate has been removed"})");
    f.settle();
    CHECK_EQUAL(f.state.message, "The plate has been removed");
}

TEST(large_file_lists_arrive_without_a_reconnect)
{
    Fixture f;
    std::string list = "[";
    for (int index = 0; index < 20000; ++index) {
        list += (index ? "," : "") + std::string(R"({"path": "models/part_number_)") + std::to_string(index) +
                R"(.gcode", "modified": 1790000000.123, "size": 123456, "permissions": "rw"})";
    }
    f.mock.answer("server.files.list", list + "]");
    CHECK(f.printer.query(Query::files));
    CHECK(f.until([&] { return f.state.files.size() == 20000; }, 20));
    CHECK_EQUAL(f.mock.connections, 1);
}

TEST(an_oversized_message_is_skipped)
{
    Fixture f;
    f.mock.answer("server.files.list", "[\"" + std::string(9 * 1024 * 1024, 'x') + "\"]");
    CHECK(f.printer.query(Query::files));
    CHECK(f.until([&] { return f.state.message.find("too large") != std::string::npos; }, 20));
    f.mock.status(R"({"heater_bed": {"temperature": 61}})");
    CHECK(f.until([&] { return f.state.bed == 61; }, 20));
    CHECK_EQUAL(f.mock.connections, 1);
}

TEST(a_failed_subscription_is_retried)
{
    MockPrinter mock;
    mock.refuse_once("printer.objects.subscribe", "Klippy busy");
    Moonraker printer(mock.path());
    CHECK(run_until(mock, printer, [&] { return printer.state().ready; }, 8));
    CHECK_EQUAL(mock.connections, 1);
}

TEST(a_klipper_restart_keeps_files_and_says_why)
{
    Fixture f;
    CHECK(f.printer.query(Query::files));
    CHECK(f.until([&] { return f.state.files.size() == 2; }));
    f.mock.answer("printer.info", R"({"state": "shutdown", "state_message": "MCU 'e0' shutdown: Timer too close"})");
    f.mock.answer("server.info", R"({"klippy_state": "shutdown"})");
    f.mock.notify("notify_klippy_shutdown");
    CHECK(f.until([&] { return !f.state.fault.empty(); }));
    CHECK(!f.state.ready);
    CHECK_EQUAL(f.state.fault, "MCU 'e0' shutdown: Timer too close");
    CHECK_EQUAL(f.state.files.size(), 2U);
    CHECK_EQUAL(f.state.gcodes_root, "/tmp/u1-gui-test-gcodes");
    const auto lists = f.mock.count("server.files.list");
    f.mock.notify("notify_klippy_ready");
    CHECK(f.until([&] { return f.state.ready && f.mock.count("server.files.list") > lists; }));
    CHECK(f.state.fault.empty());
}

TEST(a_lost_connection_is_reopened)
{
    Fixture f;
    f.mock.drop_connection();
    CHECK(f.until([&] { return !f.state.connected; }));
    CHECK(f.until([&] { return f.state.ready; }, 8));
    CHECK_EQUAL(f.mock.connections, 2);
}

TEST(filament_work_is_available_during_a_pause)
{
    Fixture f;
    f.printing();
    CHECK(!f.printer.feeder({0}, true));
    CHECK(!f.printer.feed(0, ManualFeed::prepare));
    f.printing("paused");
    f.status(R"({"extruder": {"can_extrude": true}})");
    CHECK(f.printer.extrude(0, false));
    f.settle();
    CHECK(f.printer.feed(0, ManualFeed::prepare));
    f.settle();
    CHECK(f.printer.feeder({0}, true));
    CHECK(!f.printer.jog(0, 1));
}

TEST(the_nozzle_in_use_stays_hot)
{
    Fixture f;
    f.printing();
    CHECK(f.printer.heat_tool(0, 0));
    CHECK(f.printer.heat_tool(1, 0));
    f.settle();
    std::vector<std::string> sent;
    for (const auto& request : f.mock.requests) {
        if (request.method == "printer.control.extruder_temp") sent.push_back(request.params);
    }
    CHECK_EQUAL(sent.size(), 2U);
    CHECK_EQUAL(sent[0], R"({"temp":170,"index":0,"map":0})");
    CHECK_EQUAL(sent[1], R"({"temp":0,"index":1,"map":0})");
}

TEST(a_color_change_keeps_brand_and_subtype)
{
    Fixture f;
    CHECK_EQUAL(f.state.filament[0].vendor, "PolyTerra");
    CHECK(f.printer.filament_profile(0, {"PolyTerra", "PLA", "Matte", 0x445566}));
    f.settle();
    CHECK(f.printer.filament_profile(0, {"Generic", "PETG", "HF", 0x112233}));
    f.settle();
    CHECK(f.printer.filament_profile(2, {"Bambu", "PA-CF", "NONE", 0x445566}));
    f.settle();
    const auto scripts = f.mock.scripts();
    CHECK_EQUAL(scripts.size(), 3U);
    CHECK_EQUAL(scripts[0], "SET_PRINT_FILAMENT_CONFIG CONFIG_EXTRUDER=0 FILAMENT_COLOR_RGBA=445566FF");
    CHECK_EQUAL(scripts[1], "SET_PRINT_FILAMENT_CONFIG CONFIG_EXTRUDER=0 VENDOR='Generic' FILAMENT_TYPE='PETG' FILAMENT_SUBTYPE='HF'");
    CHECK_EQUAL(scripts[2], "SET_PRINT_FILAMENT_CONFIG CONFIG_EXTRUDER=2 FILAMENT_COLOR_RGBA=445566FF");
    CHECK(!f.printer.filament_profile(3, {"Generic", "PLA", "PLA", 0}));
    CHECK_EQUAL(f.printer.refusal(), "This spool was read from its tag and cannot be edited");
}

TEST(unloading_runs_in_stages)
{
    Fixture f;
    f.mock.hold(script);
    CHECK(f.printer.feeder({0}, true));
    f.settle();
    CHECK_EQUAL(f.mock.scripts()[0], "SET_FILAMENT_SENSOR SENSOR=e0_filament ENABLE=1\nAUTO_FEEDING_BATCH ACTION=START");
    f.finish_step();
    CHECK_EQUAL(f.mock.scripts()[1], "AUTO_FEEDING_BATCH ACTION=DOING EXTRUDER=0 STAGE=prepare UNLOAD=1");
    CHECK(f.state.feeding.state == FeedingJob::State::running);
    CHECK_EQUAL(f.state.feeding.tool(), 0);
    f.finish_step();
    CHECK_EQUAL(f.mock.scripts()[2], "AUTO_FEEDING_BATCH ACTION=DOING EXTRUDER=0 STAGE=doing UNLOAD=1");
    f.finish_step();
    CHECK_EQUAL(f.mock.scripts()[3], "AUTO_FEEDING_BATCH ACTION=STOP");
    f.finish_step();
    CHECK_EQUAL(f.state.message, "Filament unloaded");
    CHECK(f.state.feeding.state == FeedingJob::State::finished);
    CHECK(!f.state.busy);
}

TEST(unloading_can_be_stopped)
{
    Fixture f;
    f.mock.hold(script);
    CHECK(f.printer.feeder({0}, true));
    f.settle();
    f.finish_step();
    CHECK(f.printer.cancel_feeder());
    CHECK(!f.printer.cancel_feeder());
    f.finish_step();
    CHECK_EQUAL(f.mock.scripts()[2], "AUTO_FEEDING_BATCH ACTION=DOING EXTRUDER=0 STAGE=cancel UNLOAD=1");
    f.finish_step();
    CHECK_EQUAL(f.mock.scripts()[3], "AUTO_FEEDING_BATCH ACTION=STOP");
    f.finish_step();
    CHECK_EQUAL(f.state.message, "Stopped");
    CHECK(f.state.feeding.state == FeedingJob::State::stopped);
}

TEST(several_tools_load_one_after_another)
{
    Fixture f;
    f.status(R"({"filament_feed right": {"extruder2": {"module_exist": true, "disable_auto": true}}})");
    CHECK(!f.printer.feeder({0, 2}, false));
    CHECK_EQUAL(f.printer.refusal(), "Toolhead 3: automatic loading is off");
    f.mock.hold(script);
    CHECK(f.printer.feeder({0, 1}, false));
    f.settle();
    f.finish_step();
    // The second nozzle heats while the first one loads.
    CHECK_EQUAL(f.mock.scripts()[1], "AUTO_FEEDING_BATCH ACTION=DOING EXTRUDER=0 NEXT_EXTRUDER=1 LOAD=1");
    f.finish_step();
    CHECK_EQUAL(f.mock.scripts()[2], "AUTO_FEEDING_BATCH ACTION=DOING EXTRUDER=1 LOAD=1");
    CHECK_EQUAL(f.state.feeding.tool(), 1);
    f.mock.fail("jammed");
    f.settle();
    f.finish_step();
    CHECK(f.state.feeding.state == FeedingJob::State::failed);
    CHECK_EQUAL(f.state.feeding.error, "jammed");
    // A retry starts at the tool that failed.
    CHECK_EQUAL(f.state.feeding.tool(), 1);
}

TEST(flexible_filament_waits_for_a_hand)
{
    Fixture f;
    f.status(R"({"print_task_config": {"filament_soft": [true, false, false, false]}})");
    f.mock.hold(script);
    CHECK(f.printer.feeder({0}, true));
    f.settle();
    f.finish_step();
    f.finish_step();
    CHECK(f.state.feeding.state == FeedingJob::State::waiting_for_hand);
    CHECK_EQUAL(f.mock.scripts().size(), 2U);
    CHECK(f.state.busy);
    CHECK(f.printer.continue_feeder());
    f.settle();
    CHECK_EQUAL(f.mock.scripts()[2], "AUTO_FEEDING_BATCH ACTION=DOING EXTRUDER=0 STAGE=doing UNLOAD=1");
    f.finish_step();
    f.finish_step();
    CHECK(f.state.feeding.state == FeedingJob::State::finished);
    // Stopping while it waits cools the nozzle.
    f.mock.mark();
    CHECK(f.printer.feeder({0}, true));
    f.settle();
    f.finish_step();
    f.finish_step();
    CHECK(f.printer.cancel_feeder());
    f.settle();
    CHECK_EQUAL(f.mock.scripts()[2], "AUTO_FEEDING_BATCH ACTION=DOING EXTRUDER=0 STAGE=cancel UNLOAD=1");
    f.finish_step();
    f.finish_step();
    CHECK(f.state.feeding.state == FeedingJob::State::stopped);
    CHECK(!f.state.busy);
}

TEST(a_failed_load_still_closes_the_batch)
{
    // The firmware refuses to start a print while a feeding batch is open.
    Fixture f;
    f.mock.hold(script);
    CHECK(f.printer.feeder({0}, false));
    f.settle();
    f.finish_step();
    f.mock.fail("extruder[0]: heating failed");
    f.settle();
    CHECK_EQUAL(f.mock.scripts().back(), "AUTO_FEEDING_BATCH ACTION=STOP");
    f.finish_step();
    CHECK_EQUAL(f.state.message, "extruder[0]: heating failed");
}

namespace {
constexpr const char* heaters_off =
    "SET_HEATER_TEMPERATURE HEATER=heater_bed TARGET=0\nSET_HEATER_TEMPERATURE HEATER=extruder TARGET=0";
}

TEST(bed_leveling_prepares_before_it_probes)
{
    Fixture f;
    f.status(R"({"toolhead": {"homed_axes": ""}})");
    CHECK(f.printer.calibrate(Calibration::bed));
    CHECK(f.until([&] { return !f.state.busy; }));
    const auto steps = f.mock.scripts();
    CHECK_EQUAL(steps.size(), 7U);
    CHECK_EQUAL(steps[0], "M140 S55");
    CHECK_EQUAL(steps[1], "G28");
    CHECK_EQUAL(steps[2], "T0 A0");
    CHECK_EQUAL(steps[3], "DETECT_BED_PLATE PRESENCE=1");
    CHECK(steps[4].find("FINELY_CLEAN_NOZZLE_STAGE_2") != std::string::npos);
    CHECK_EQUAL(steps[5], "BED_MESH_CALIBRATE");
    CHECK_EQUAL(steps[6], heaters_off);
    CHECK_EQUAL(f.state.message, "Calibration complete");
}

TEST(bed_leveling_stops_at_a_missing_plate)
{
    Fixture f;
    f.mock.hold(script);
    CHECK(f.printer.calibrate(Calibration::bed));
    f.settle();
    f.finish_step();
    f.finish_step();
    f.mock.fail("The plate has been removed");
    f.settle();
    CHECK_EQUAL(f.mock.scripts().size(), 4U);
    CHECK_EQUAL(f.mock.scripts().back(), heaters_off);
    CHECK(f.state.busy);
    f.finish_step();
    CHECK_EQUAL(f.state.message, "The plate has been removed");
    CHECK(f.state.calibrations[0].state == CalibrationResult::State::failed);
    CHECK_EQUAL(f.state.calibrations[0].text, "The plate has been removed");
    CHECK(!f.state.busy);
}

TEST(bed_leveling_can_be_stopped)
{
    Fixture f;
    f.mock.hold(script);
    CHECK(!f.printer.abort_bed());
    CHECK(f.printer.calibrate(Calibration::bed));
    f.settle();
    CHECK(f.printer.abort_bed());
    CHECK_EQUAL(f.mock.count("printer.bed_mesh.abort_probe_mesh"), 0U);
    f.finish_step();
    CHECK_EQUAL(f.mock.scripts().size(), 2U);
    CHECK_EQUAL(f.mock.scripts().back(), heaters_off);
    f.finish_step();
    CHECK_EQUAL(f.state.message, "Stopped");
    // Probing itself is interrupted by the firmware.
    CHECK(f.printer.calibrate(Calibration::bed));
    f.status(R"({"machine_state_manager": {"main_state": 3}})");
    CHECK(f.printer.abort_bed());
    f.settle();
    CHECK_EQUAL(f.mock.count("printer.bed_mesh.abort_probe_mesh"), 1U);
}

TEST(vibration_calibration_stops_the_fans_first)
{
    Fixture f;
    CHECK(f.printer.calibrate(Calibration::vibration));
    CHECK(f.until([&] { return !f.state.busy; }));
    const auto steps = f.mock.scripts();
    CHECK_EQUAL(steps.size(), 2U);
    CHECK_EQUAL(steps[0], "M107 P2\nM107");
    CHECK_EQUAL(steps[1], "SHAPER_CALIBRATE");
}

TEST(offset_calibration_follows_the_firmware_order)
{
    Fixture f;
    CHECK(!f.printer.offset(OffsetStep::probe));
    CHECK(f.printer.offset(OffsetStep::enter));
    f.settle();
    f.status(R"({"machine_state_manager": {"main_state": 2}, "extruder_offset_calibration":
                 {"calibration_step": "prehoming_done", "is_prehoming": true}})");
    CHECK(!f.printer.offset(OffsetStep::probe));
    CHECK(f.printer.offset(OffsetStep::clean));
    for (int tool = 0; tool < 4; ++tool) {
        CHECK(f.until([&] { return !f.state.busy; }));
        const auto name = extruder_name(tool);
        f.status(R"({"extruder_offset_calibration": {"calibration_step": ")" + name + R"(_nozzle_clean", ")" + name +
                 R"(_nozzle_clean": true}})");
        CHECK(f.printer.offset(OffsetStep::confirm_clean));
    }
    CHECK(f.until([&] { return !f.state.busy; }));
    CHECK_EQUAL(f.state.message, "Remove the build plate, then continue");
    f.status(R"({"extruder_offset_calibration": {"calibration_step": "extruder3_wait_cooled"}})");
    CHECK(f.printer.offset(OffsetStep::probe));
    CHECK(f.until([&] { return !f.state.busy; }));

    std::vector<std::string> expected{"EXTRUDER_OFFSET_ACTION_PRESTART"};
    for (int tool = 0; tool < 4; ++tool) {
        const auto id = " TOOL_ID=T" + std::to_string(tool);
        expected.push_back("EXTRUDER_OFFSET_ACTION_HEAT" + id);
        expected.push_back("EXTRUDER_OFFSET_ACTION_AUTO_CLEAN" + id + " SAFE_MOVE_Y_POS=250");
        expected.push_back("EXTRUDER_OFFSET_ACTION_MANUAL_CLEAN" + id);
        expected.push_back("EXTRUDER_OFFSET_ACTION_WAIT_COOL" + id + " TEMP=140");
    }
    expected.push_back("EXTRUDER_OFFSET_ACTION_DETECT_PLATE PRESENCE=0");
    for (int tool = 0; tool < 4; ++tool) {
        expected.push_back("EXTRUDER_OFFSET_ACTION_PROBE_CALIBRATE TOOL_ID=T" + std::to_string(tool));
    }
    const auto scripts = f.mock.scripts();
    for (std::size_t index = 0; index < std::min(scripts.size(), expected.size()); ++index) {
        CHECK_EQUAL(scripts[index], expected[index]);
    }
    CHECK_EQUAL(scripts.size(), expected.size());
}

TEST(offset_calibration_can_skip_the_cleaning)
{
    Fixture f;
    CHECK(!f.printer.offset(OffsetStep::skip_clean));
    CHECK(f.printer.offset(OffsetStep::enter));
    f.settle();
    const auto tools = [&f](int temperature) {
        std::string status = R"({"machine_state_manager": {"main_state": 2}, "extruder_offset_calibration":
                                 {"calibration_step": "prehoming_done", "is_prehoming": true})";
        for (int tool = 0; tool < 4; ++tool) {
            status += ", \"" + extruder_name(tool) + "\": {\"target\": 140, \"temperature\": " + std::to_string(tool == 2 ? temperature : 140) + "}";
        }
        f.status(status + "}");
    };
    tools(90);
    CHECK(offset_guide(f.state).next == OffsetGuide::Next::clean);
    CHECK(f.printer.offset(OffsetStep::skip_clean));
    // The preheating goes on in the background.
    CHECK(offset_guide(f.state).next == OffsetGuide::Next::warm_up);
    CHECK(!f.printer.offset(OffsetStep::probe));
    tools(139);
    CHECK(offset_guide(f.state).next == OffsetGuide::Next::probe);
    f.mock.mark();
    CHECK(f.printer.offset(OffsetStep::probe));
    CHECK(f.until([&] { return !f.state.busy; }));
    CHECK_EQUAL(f.mock.scripts().size(), 5U);
    CHECK_EQUAL(f.mock.scripts()[0], "EXTRUDER_OFFSET_ACTION_DETECT_PLATE PRESENCE=0");
    CHECK_EQUAL(f.mock.scripts()[1], "EXTRUDER_OFFSET_ACTION_PROBE_CALIBRATE TOOL_ID=T0");
    // It is asked again next time.
    f.status(R"({"machine_state_manager": {"main_state": 0}})");
    CHECK(f.printer.offset(OffsetStep::enter));
    f.settle();
    tools(140);
    CHECK(offset_guide(f.state).next == OffsetGuide::Next::clean);
}

TEST(print_start_sends_the_chosen_options)
{
    Fixture f;
    JobOptions options;
    options.mapping[0] = 3;
    options.mapping[5] = 1;
    options.unload[2] = true;
    options.plate = 2;
    CHECK(f.printer.start("dir/box.3mf", options));
    f.settle();
    CHECK_EQUAL(f.mock.requests.back().params,
                R"({"path":"dir\/box.3mf","type":"3mf","print_plate":2,"options":{"map_table":[[0,3],[5,1]],)"
                R"("flow_calibrate_extruders":[],"end_unload_filament":[0,0,1,0],"bed_level":1,"time_lapse_camera":0,)"
                R"("flow_calibrate":0}})");
    CHECK(!f.printer.start("../escape.gcode", options));
}

TEST(an_update_marks_the_printer)
{
    Fixture f;
    CHECK(!f.printer.mark_updating(false));
    // The request for the update can still be open.
    f.mock.hold("system.upgrade");
    CHECK(f.printer.install_update_file("/mnt/udisk/a.bin"));
    CHECK(f.printer.mark_updating(true));
    f.settle();
    CHECK_EQUAL(f.mock.scripts().back(), "SET_MAIN_STATE MAIN_STATE=6 ACTION=0");
    f.status(R"({"machine_state_manager": {"main_state": 6}})");
    CHECK(!f.printer.mark_updating(true));
    CHECK(f.printer.mark_updating(false));
    f.settle();
    CHECK_EQUAL(f.mock.scripts().back(), "SET_MAIN_STATE MAIN_STATE=0 ACTION=0");
}

TEST(full_storage_is_reported_once_and_cleared)
{
    Fixture f;
    const auto look = [&f](int free) {
        f.mock.answer("server.files.get_userdata_space",
                      R"({"free_space": )" + std::to_string(free) + R"(, "total_space": 5000, "units": "MiB"})");
        f.mock.notify("notify_filelist_changed");
        f.settle();
    };
    look(0);
    CHECK_EQUAL(f.mock.count("server.exception.raise"), 1U);
    CHECK_EQUAL(f.mock.requests.back().params,
                R"({"id":531,"index":0,"code":9,"level":2,"oneshot":0,"message":"Storage space is full"})");
    look(0);
    CHECK_EQUAL(f.mock.count("server.exception.raise"), 1U);
    look(300);
    CHECK_EQUAL(f.mock.count("server.exception.clear"), 1U);
    look(200);
    CHECK_EQUAL(f.mock.count("server.exception.clear"), 1U);
    look(0);
    CHECK_EQUAL(f.mock.count("server.exception.raise"), 2U);
}

TEST(a_usb_job_is_copied_and_then_started)
{
    Fixture f;
    f.mock.hold("server.files.copy");
    JobOptions options;
    options.mapping[0] = 1;
    CHECK(f.printer.start(".udisk/dir/a.gcode", options));
    f.settle();
    CHECK_EQUAL(f.mock.requests.back().params, R"({"source":"gcodes\/.udisk\/dir\/a.gcode","dest":"gcodes\/From_Udisk_a.gcode"})");
    CHECK_EQUAL(f.mock.count("server.files.start_local_print"), 0U);
    CHECK(f.state.busy);
    f.mock.reply();
    f.settle();
    CHECK_EQUAL(f.mock.count("server.files.start_local_print"), 1U);
    CHECK(f.until([&] { return f.state.message == "Print accepted"; }));
    // A failed copy starts nothing.
    CHECK(f.printer.start(".udisk/a.gcode", options));
    f.settle();
    f.mock.fail("No space left");
    f.settle();
    CHECK_EQUAL(f.state.message, "No space left");
    CHECK_EQUAL(f.mock.count("server.files.start_local_print"), 1U);
}

TEST(flexible_filament_is_not_unloaded_after_a_print)
{
    Fixture f;
    f.status(R"({"print_task_config": {"filament_soft": [true, false, false, false]}})");
    JobOptions options;
    options.unload = {true, true, false, false};
    CHECK(f.printer.start("a.gcode", options));
    f.settle();
    CHECK(f.mock.requests.back().params.find(R"("end_unload_filament":[0,1,0,0])") != std::string::npos);
}

TEST(unread_files_are_scanned)
{
    Fixture f;
    f.mock.refuse_once("server.files.metadata", "Metadata not available");
    f.mock.answer("server.files.metascan", R"({"slicer": "Orca", "filament_used_mm": [0, 5], "filament_type": "PLA;PETG",
        "filament_colour": "#112233;#445566FF", "nozzle_diameter_list": [0.4, 0.6], "filament_volume_type": ["Standard", "High Flow"]})");
    CHECK(f.printer.query(Query::metadata, ".udisk/a.gcode"));
    CHECK(f.until([&] { return !f.state.file.pending; }));
    CHECK_EQUAL(f.mock.count("server.files.metascan"), 1U);
    CHECK_EQUAL(f.state.file.error, "");
    CHECK_EQUAL(f.state.file.material, "PETG");
    CHECK_EQUAL(f.state.file.used_slots.size(), 1U);
    CHECK_EQUAL(*f.state.file.colors[1], 0x445566U);
    CHECK_EQUAL(f.state.file.nozzles[1], .6);
    // A file that cannot be scanned either says why, and is not scanned forever.
    f.mock.refuse_once("server.files.metadata", "Metadata not available");
    f.mock.refuse_once("server.files.metascan", "Failed to parse metadata");
    CHECK(f.printer.query(Query::metadata, "b.gcode"));
    CHECK(f.until([&] { return !f.state.file.pending; }));
    CHECK_EQUAL(f.state.file.error, "Failed to parse metadata");
}

TEST(several_files_are_deleted_in_turn)
{
    Fixture f;
    f.mock.refuse_once("server.files.delete_file", "File is in use");
    CHECK(f.printer.remove_files({"a.gcode", "b.gcode", "c.gcode"}));
    CHECK(f.until([&] { return f.mock.count("server.files.delete_file") == 3; }));
    f.settle();
    CHECK_EQUAL(f.state.message, "2 of 3 files deleted. Try the others again");
    CHECK(!f.printer.remove_files({"a.gcode", ".udisk/b.gcode"}));
}

TEST(top_cover_fans_are_read_and_guarded)
{
    Fixture f;
    f.status(R"({"purifier": {"power_detected": true, "mode": 3, "inner_fan": {"speed": 0.6}, "exhaust_fan": {"speed": 0.25},
                 "inner_fan_work_time": 7200.4}})");
    CHECK(f.state.purifier_inner == 60);
    CHECK(f.state.purifier_exhaust == 25);
    CHECK(f.state.filter_seconds == 7200);
    CHECK(!f.printer.accessory_fan(true, false, 50));
    CHECK(f.printer.accessory_fan(true, false, 0));
    CHECK(f.printer.accessory_fan(true, true, 50));
    CHECK(f.printer.reset_filter());
    f.settle();
    CHECK_EQUAL(f.mock.requests.back().params, R"({"fan":"inner","work":0})");
}

TEST(an_unhomed_bed_can_still_move)
{
    Fixture f;
    f.status(R"({"toolhead": {"homed_axes": ""}})");
    CHECK(!f.printer.jog(0, 1));
    CHECK(f.printer.jog(2, -10));
    f.settle();
    CHECK_EQUAL(f.mock.scripts().back(), "UNHOMED_Z_MOVE DISTANCE=-10.00");
}

TEST(a_second_retraction_only_retracts)
{
    Fixture f;
    f.status(R"({"extruder": {"can_extrude": true}})");
    for (int turn = 0; turn < 2; ++turn) {
        CHECK(f.printer.extrude(0, true));
        f.settle();
    }
    CHECK_EQUAL(f.mock.scripts()[0], "CONTROL_RETRACT_ACTION");
    CHECK_EQUAL(f.mock.scripts()[1], "CONTROL_RETRACT_ACTION ONLY_RETRACT=1");
}

TEST(sensitivities_follow_the_firmware_levels)
{
    Fixture f;
    CHECK(!f.printer.sensitivity(Detector::noodle, "medium"));
    CHECK(f.printer.sensitivity(Detector::nozzle_clump, "medium"));
    f.settle();
    CHECK_EQUAL(f.mock.requests.back().params, R"({"wraphead_sensitivity":"medium"})");
    CHECK(f.printer.sensitivity(Detector::entangle, "high"));
    f.settle();
    CHECK_EQUAL(f.mock.requests.back().method, "printer.print_task_config.set_print_preferences");
    f.status(R"({"defect_detection": {"noodle": {"enable": true, "sensitivity": "high"}}})");
    CHECK_EQUAL(f.state.sensitivity[0], "high");
}

TEST(access_requests_are_answered)
{
    Fixture f;
    f.mock.notify("notify_client_access", R"([{"id": 7, "clientid": "orca-1", "app_id": "Orca"}])");
    f.mock.notify("notify_client_access", R"([{"id": 8, "clientid": "orca-1", "app_id": "Orca"}])");
    f.mock.notify("notify_user_access", R"([{"userid": "42", "username": "Sam", "app_id": "app"}])");  // Ignored.
    f.mock.notify("notify_client_access", R"([{"clientid": "phone-2", "app_id": "app"}])");
    f.settle();
    CHECK_EQUAL(f.state.access_requests.size(), 2U);
    CHECK(f.printer.answer_access(true));
    f.settle();
    const auto sent = [&](std::size_t index) {
        std::vector<std::string> all;
        for (const auto& request : f.mock.requests) if (request.method == "server.client_manager.approve") all.push_back(request.params);
        return all.at(index);
    };
    CHECK_EQUAL(sent(0), R"({"clientid":"orca-1","app_id":"Orca","approve":1})");
    CHECK(f.printer.answer_access(false));
    f.settle();
    CHECK_EQUAL(sent(1), R"({"clientid":"phone-2","app_id":"app","approve":0})");
    CHECK(!f.printer.answer_access(true));
}

TEST(problems_wait_until_they_are_seen)
{
    Fixture f;
    const auto raise = [&](int code) {
        f.mock.notify("notify_exception_notification", R"([{"id": 525, "index": 0, "code": )" + std::to_string(code) +
                                                       R"(, "level": 3, "message": "slow"}])");
    };
    raise(1);
    raise(2);
    raise(1);
    f.settle();
    CHECK_EQUAL(f.state.alerts.size(), 2U);
    CHECK_EQUAL(f.state.alerts[0].full_number(), "0003-0525-0000-0001");
    f.printer.dismiss_alert();
    CHECK_EQUAL(f.state.alerts.size(), 1U);
    // Seen, but still in the list.
    CHECK_EQUAL(f.state.messages.size(), 2U);
    for (int code = 10; code < 40; ++code) raise(code);
    f.settle();
    CHECK_EQUAL(f.state.alerts.size(), 10U);
    // The list of open problems is not news.
    f.mock.notify("notify_exception_status", R"([{"exceptions": [{"id": 1, "index": 0, "code": 1, "level": 3, "message": "old"}]}])");
    f.settle();
    CHECK_EQUAL(f.state.alerts.size(), 10U);
}

TEST(an_emergency_stop_passes_everything)
{
    Fixture f;
    f.mock.hold("printer.gcode.script");
    CHECK(f.printer.home_axes(true));
    CHECK(!f.printer.home_axes(true));
    CHECK(f.state.working());
    CHECK(f.printer.emergency_stop());
    f.settle();
    CHECK_EQUAL(f.mock.count("printer.emergency_stop"), 1U);
    f.mock.answer("server.info", R"({"klippy_state": "shutdown"})");
    f.mock.notify("notify_klippy_shutdown");
    f.settle();
    CHECK(!f.state.working());
    // Also while Klipper is starting or stopped: the boards can still be powered.
    CHECK(f.printer.emergency_stop());
}

TEST(timelapses_are_listed_and_deleted)
{
    Fixture f;
    f.mock.answer("camera.get_timelapse_instance", R"({"state": "success", "instances": [
        {"date_index": "20261201-1", "gcode_name": "cube", "generate_date": "2026-12-01", "video_path": "/v/1.mp4", "video_duration": "00:12", "thumbnail_path": "/v/1.png"},
        {"date_index": "20261202-1", "gcode_name": "half done"},
        {"date_index": "20261203-1", "gcode_name": "vase", "video_path": "/v/3.mp4"}]})");
    CHECK(f.printer.query(Query::timelapses));
    f.settle();
    CHECK_EQUAL(f.state.timelapses.size(), 2U);
    CHECK_EQUAL(f.state.timelapses[0].length, "00:12");
    CHECK(f.printer.remove_timelapses({"20261201-1", "20261203-1"}));
    CHECK(f.until([&] { return f.mock.count("camera.get_timelapse_instance") == 2; }));
    CHECK_EQUAL(f.mock.count("camera.delete_timelapse_instance"), 2U);
    CHECK_EQUAL(f.state.message, "2 videos deleted");
    f.mock.answer("camera.delete_timelapse_instance", R"({"state": "failed", "message": "busy"})");
    CHECK(f.printer.remove_timelapses({"20261201-1"}));
    f.settle();
    CHECK_EQUAL(f.state.message, "0 of 1 videos deleted. Try the others again");
    CHECK(!f.printer.remove_timelapses({}));
}

TEST(a_firmware_file_is_installed_by_its_path)
{
    Fixture f;
    CHECK(!f.printer.install_update_file("relative.bin"));
    CHECK(f.printer.install_update_file("/mnt/udisk/U1.bin"));
    f.settle();
    bool sent = false;
    for (const auto& request : f.mock.requests) {
        sent = sent || (request.method == "system.upgrade" && request.params.find(R"("type":"local","filepath":"\/mnt\/udisk\/U1.bin")") != std::string::npos);
        sent = sent || (request.method == "system.upgrade" && request.params.find(R"("type":"local","filepath":"/mnt/udisk/U1.bin")") != std::string::npos);
    }
    CHECK(sent);
}

TEST(messages_are_identified_and_cleared)
{
    Fixture f;
    f.mock.notify("notify_exception_notification", R"([{"id": 525, "index": 1, "code": 2, "level": 3, "message": "slow"}])");
    f.mock.notify("notify_exception_notification", R"([{"id": 525, "index": 1, "code": 2, "level": 3, "message": "slow"}])");
    f.settle();
    CHECK_EQUAL(f.state.messages.size(), 1U);
    CHECK_EQUAL(f.state.messages[0].number(), "0525-0001-0002");
    f.mock.answer("server.exception.query", R"({"exceptions": []})");
    CHECK(f.printer.clear_message(f.state.messages[0]));
    f.settle();
    CHECK(f.state.messages.empty());
    bool cleared = false;
    for (const auto& request : f.mock.requests) {
        cleared = cleared || (request.method == "server.exception.clear" && request.params == R"({"id":525,"index":1,"code":2})");
    }
    CHECK(cleared);
}

TEST(remaining_time_follows_the_slicer)
{
    PrinterState state;
    state.job = "printing";
    state.filename = "a.gcode";
    state.elapsed = 600;
    CHECK(!remaining_seconds(state));
    state.progress = 2;
    CHECK(!remaining_seconds(state));
    state.progress = 25;
    CHECK_EQUAL(*remaining_seconds(state), 1800);
    state.file.path = "a.gcode";
    state.file.seconds = 4000;
    CHECK_EQUAL(*remaining_seconds(state), 3000);
}

namespace {
// Moonraker and Klipper with SpoolLink, and one spool.
struct SpoolFixture : Fixture {
    explicit SpoolFixture(const char* components = R"(["spoolman", "spoollink"])", bool macro = true)
    {
        mock.answer("server.info", std::string(R"({"klippy_state": "ready", "components": )") + components + "}");
        mock.answer("printer.objects.list", macro ? R"({"objects": ["gcode_macro SET_SPOOL_ID"]})" : R"({"objects": []})");
        mock.answer("server.spoolman.status", R"({"spoolman_connected": true, "spool_id": null})");
        spool("");
        // The first connection was made without all this.
        mock.drop_connection();
        until([this] { return !state.connected; });
        connect();
        settle();
    }
    // What Spoolman says about spool 5.
    void spool(const std::string& tags)
    {
        mock.answer("server.spoolman.proxy", R"({"id": 5, "remaining_weight": 640, "extra": {"card_uids": "\")" + tags + R"(\""}, "filament": {"material": "PLA"}})");
    }
    void tag() { status(R"({"filament_detect": {"info": [{"CARD_UID": 0}, {"CARD_UID": [4, 162, 0, 255]}, {}, {}]}})"); }
};
}

TEST(spoolman_is_found_by_its_components)
{
    {
        Fixture plain;
        CHECK(!plain.state.spoolman.available && plain.mock.count("server.spoolman.status") == 0);
    }
    {
        SpoolFixture f(R"(["spoolman"])");
        CHECK(f.state.spoolman.available && !f.state.spoolman.can_link());
        CHECK(f.state.spoolman.connected == true);
        CHECK(f.printer.activate_spool(5));
        f.settle();
        CHECK_EQUAL(f.mock.count("server.spoolman.post_spool_id"), 1U);
        f.mock.notify("notify_active_spool_set", R"([{"spool_id": 5}])");
        f.settle();
        CHECK_EQUAL(f.state.spoolman.active, 5);
        CHECK(!f.printer.assign_spool(1, 5));
    }
    {
        SpoolFixture f(R"(["spoolman", "spoollink"])", false);
        CHECK(!f.state.spoolman.can_link());
    }
    SpoolFixture f;
    CHECK(f.state.spoolman.can_link());
    f.mock.notify("notify_spoolman_status_changed", R"([{"spoolman_connected": false}])");
    f.settle();
    CHECK(f.state.spoolman.connected == false);
}

TEST(a_new_tag_is_linked_to_a_spool)
{
    SpoolFixture f;
    f.tag();
    CHECK_EQUAL(f.state.filament[1].tag, "04A200FF");
    CHECK(f.state.has_new_tag(1) && !f.state.has_new_tag(0) && !f.state.has_new_tag(2));
    CHECK(f.printer.assign_spool(1, 5));
    CHECK(!f.printer.assign_spool(2, 5));
    f.settle();
    CHECK_EQUAL(f.mock.scripts().back(), "SET_SPOOL_ID CHANNEL=1 SPOOL_ID=5");
    // The command has returned, but nothing has happened yet.
    CHECK_EQUAL(f.state.message, "Setting spool...");
    f.status(R"({"print_task_config": {"filament_spool_id": [0, 5, 0, 0]}})");
    CHECK_EQUAL(f.state.message, "Setting spool...");
    f.spool("04A200FF");
    CHECK(f.until([&] { return f.state.message == "Spool set and tag linked"; }));
    CHECK(!f.state.has_new_tag(1));
    CHECK_EQUAL(std::lround(*f.state.spoolman.find(5)->grams), 640);
}

TEST(a_tag_is_read_again)
{
    SpoolFixture f;
    f.status(R"({"print_task_config": {"filament_spool_id": [0, 9, 0, 0]}, "filament_detect": {"state": [0, 0, 0, 0], "info": [{}, {}, {}, {}]}})");
    const auto read = [&f](const std::vector<int>& tools) {
        CHECK(f.printer.read_tags(tools));
        CHECK(!f.printer.read_tags(tools));
        f.settle();
        f.status(R"({"filament_detect": {"state": [1, 1, 1, 1]}})");
        CHECK(f.state.filament[1].tag_read == TagRead::reading);
    };
    // Without a tag the spool stays.
    read({1});
    CHECK_EQUAL(f.mock.scripts().back(), "FILAMENT_DT_UPDATE CHANNEL=1");
    f.status(R"({"filament_detect": {"state": [0, 0, 0, 0], "info": [{}, {"CARD_UID": 0, "CARD_EVENT_TIME": 10.5}, {}, {}]}})");
    CHECK(f.until([&] { return f.state.message == "No tag found. Nothing was changed."; }));
    CHECK_EQUAL(f.state.filament[1].spool, 9);
    // SpoolLink sets the spool of the tag a moment later.
    f.spool("04A200FF");
    read({1});
    f.status(R"({"filament_detect": {"state": [0, 0, 0, 0], "info": [{}, {"CARD_UID": [4, 162, 0, 255], "CARD_EVENT_TIME": 20.5}, {}, {}]}})");
    f.settle();
    f.status(R"({"print_task_config": {"filament_spool_id": [0, 5, 0, 0]}})");
    CHECK(f.until([&] { return f.state.message == "Tag matched to spool #5"; }));
    CHECK(f.state.filament[1].tag_read == TagRead::matched);
    // All at once. The time of the result is enough if the work itself was too short to be seen.
    CHECK(f.printer.read_tags({0, 1, 2, 3}));
    f.settle();
    f.status(R"({"filament_detect": {"info": [{"CARD_EVENT_TIME": 30}, {"CARD_UID": [4, 162, 0, 255], "CARD_EVENT_TIME": 31}, {"CARD_EVENT_TIME": 32}, {"CARD_EVENT_TIME": 33}]}})");
    CHECK(f.until([&] { return f.state.message == "1 tag matched"; }));
    // Not during a print.
    f.printing();
    CHECK(!f.printer.read_tags({1}));
    CHECK_EQUAL(f.printer.refusal(), "Pause the print to read tags");
}

TEST(a_tag_without_a_spool_is_reported)
{
    SpoolFixture f;
    CHECK(f.printer.read_tags({2}));
    f.settle();
    f.status(R"({"filament_detect": {"state": [0, 0, 0, 0], "info": [{}, {}, {"CARD_UID": [1, 2, 3, 4], "CARD_EVENT_TIME": 5}, {}]}})");
    CHECK(f.until([&] { return f.state.message == "New tag. Choose a spool to link it."; }, 12));
    // A command that fails is not waited for.
    f.mock.refuse_once(script, "Unknown command");
    CHECK(f.printer.read_tags({2}));
    f.settle();
    CHECK(f.state.message == "Unknown command" && f.state.filament[2].tag_read == TagRead::none);
}

TEST(a_spool_is_removed_or_refused)
{
    SpoolFixture f;
    f.status(R"({"print_task_config": {"filament_spool_id": [5, 0, 0, 0]}, "toolhead": {"extruder": "extruder"}, "extruder": {"state": "ACTIVATE"}})");
    CHECK(!f.printer.assign_spool(1, 0));
    CHECK_EQUAL(f.printer.refusal(), "This toolhead has no spool");
    f.printing();
    CHECK(!f.printer.assign_spool(0, 0));
    f.printing("paused");
    CHECK(f.printer.assign_spool(0, 0));
    f.settle();
    CHECK_EQUAL(f.mock.scripts().back(), "SET_SPOOL_ID CHANNEL=0 SPOOL_ID=0");
    f.status(R"({"print_task_config": {"filament_spool_id": [0, 0, 0, 0]}})");
    CHECK_EQUAL(f.state.message, "Spool removed");
    // A failed command is not waited for.
    f.mock.refuse_once(script, "Unknown command");
    CHECK(f.printer.assign_spool(0, 5));
    f.settle();
    CHECK_EQUAL(f.state.message, "Unknown command");
    CHECK(f.printer.assign_spool(0, 5));
}


// Runs the tests that match the argument, or all of them.
int main(int argc, char** argv) { return check::run(argc, argv); }
