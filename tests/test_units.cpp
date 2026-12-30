// Tests of the parts that need neither a printer nor a page: files, Wi-Fi, previews, translations, background work
// and settings.

#include "check.hpp"
#include "app/display.hpp"
#include "device/device_indicators.hpp"
#include "device/storage.hpp"
#include "device/system.hpp"
#include "device/wifi.hpp"
#include "fake_root.hpp"
#include "printer/spools.hpp"
#include "printer/filament_catalog.hpp"
#include "ui/translator.hpp"
#include "preview/print_preview.hpp"
#include "printer/job_file.hpp"
#include "printer/offset_guide.hpp"
#include "ui/settings_store.hpp"
#include "util/file.hpp"
#include "util/json.hpp"
#include "util/process.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <thread>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {
// A directory that is gone after the test.
struct TemporaryDirectory {
    fs::path path = fs::temp_directory_path() / ("u1-gui-units-" + std::to_string(getpid()));
    TemporaryDirectory() { fs::remove_all(path); fs::create_directories(path); }
    ~TemporaryDirectory() { fs::remove_all(path); }
};

// A printer in the middle of an offset calibration, with this many toolheads done.
PrinterState calibrating(const std::string& step, int cleaned, int probed = 0)
{
    PrinterState state;
    state.ready = true;
    state.machine_state = MachineState::offset_calibration;
    state.offset_step = step;
    state.offset_homed = true;
    for (int tool = 0; tool < cleaned; ++tool) state.offset_tools[tool].clean = true;
    for (int tool = 0; tool < probed; ++tool) state.offset_tools[tool].probed = true;
    return state;
}

// Builds a package with the printer's own Python, as the preview reader does.
void make_package(const fs::path& path, const std::string& settings)
{
    const auto command = "python3 -c \"import sys,zipfile\nz=zipfile.ZipFile(sys.argv[1],'w')\n"
        "z.writestr('Metadata/project_settings.config',sys.argv[2])\n"
        "z.writestr('[Content_Types].xml','<Default Extension=\\\"gcode\\\" ContentType=\\\"text/x.gcode\\\"/>')\n"
        "z.writestr('Metadata/plate_2.gcode','G28')\nz.writestr('Metadata/plate_5.gcode','G28')\nz.close()\" '" +
        path.string() + "' '" + settings + "'";
    if (std::system(command.c_str()) != 0) throw std::runtime_error("Could not build the test package");
}
}

TEST(job_files_stay_inside_the_print_directory)
{
    CHECK(is_job_file("a.gcode") && is_job_file("dir/B.GCODE") && is_job_file(".udisk/x.3mf"));
    CHECK(!is_job_file("/etc/a.gcode") && !is_job_file("../a.gcode") && !is_job_file("a/../../b.gcode"));
    CHECK(!is_job_file("a.txt") && !is_job_file("") && !is_job_file("a\n.gcode"));
    CHECK(is_package("a.ZIP") && !is_package("a.gcode"));
}

TEST(json_helpers_accept_missing_values)
{
    const auto document = json::parse(R"({"a": {"b": [1, 2.6, "x"]}, "big": 1e300})");
    auto* list = json::get(json::get(document.get(), "a"), "b");
    CHECK_EQUAL(json::size(list), 3U);
    CHECK_EQUAL(*json::integer(json::at(list, 1)), 3);
    CHECK(!json::integer(json::at(list, 2)) && !json::integer(json::at(list, 9)));
    CHECK(!json::integer(json::get(document.get(), "big")));
    CHECK(json::text(json::get(json::get(nullptr, "a"), "b")).empty());
}

TEST(settings_survive_a_restart)
{
    TemporaryDirectory directory;
    const auto path = (directory.path / "settings").string();
    {
        SettingsStore store(path);
        CHECK_EQUAL(store.screen_timeout(), 900);
        CHECK_EQUAL(store.language(), "en-GB");
        CHECK(store.save_language("de-DE"));
        CHECK(store.save_screen_timeout(300));
    }
    SettingsStore store(path);
    CHECK_EQUAL(store.screen_timeout(), 300);
    CHECK_EQUAL(store.language(), "de-DE");
    CHECK(store.match_filament() && !store.wifi_compatible() && store.wifi_on());
    CHECK(!store.awake_while_printing() && store.save_awake_while_printing(true) && SettingsStore(path).awake_while_printing());
    CHECK(store.save_wifi_on(false) && !SettingsStore(path).wifi_on());
    CHECK(store.save_match_filament(false) && store.save_wifi_compatible(true));
    CHECK(!SettingsStore(path).match_filament() && SettingsStore(path).wifi_compatible());
    CHECK(SettingsStore(path).home_timeout() == 0 && store.save_home_timeout(600) && SettingsStore(path).home_timeout() == 600);
    std::ofstream(path) << "12345";
    CHECK_EQUAL(SettingsStore(path).screen_timeout(), 900);
    CHECK(!write_atomically((directory.path / "missing" / "file").string(), "x"));
}

TEST(offset_guide_walks_through_every_toolhead)
{
    using Next = OffsetGuide::Next;
    auto guide = offset_guide(calibrating("prehoming", 0));
    CHECK(guide.next == Next::wait);
    guide = offset_guide(calibrating("prehoming_done", 0));
    CHECK(guide.next == Next::clean && guide.tool == 0);
    guide = offset_guide(calibrating("extruder_nozzle_clean", 1));
    CHECK(guide.next == Next::confirm_clean && guide.tool == 0);
    guide = offset_guide(calibrating("extruder1_nozzle_clean", 2));
    CHECK(guide.next == Next::confirm_clean && guide.tool == 1);
    guide = offset_guide(calibrating("extruder3_wait_cooled", 4));
    CHECK(guide.next == Next::probe);
    guide = offset_guide(calibrating("extruder1_calibrating", 4, 1));
    CHECK(guide.next == Next::wait);
    guide = offset_guide(calibrating("save_result_completed", 4, 4));
    CHECK(guide.next == Next::finished);
}

TEST(offset_guide_recovers_from_failures)
{
    using Next = OffsetGuide::Next;
    auto guide = offset_guide(calibrating("heat_extruder_error", 1));
    CHECK(guide.next == Next::clean && guide.tool == 1);
    guide = offset_guide(calibrating("nozzle_auto_clean_failed", 2));
    CHECK(guide.next == Next::clean && guide.tool == 2);
    guide = offset_guide(calibrating("wait_cooling_failed", 2));
    CHECK(guide.next == Next::confirm_clean && guide.tool == 1);
    guide = offset_guide(calibrating("wait_cooling_failed", 4));
    CHECK(guide.next == Next::confirm_clean && guide.tool == 3);
    guide = offset_guide(calibrating("plate_detection_error", 4));
    CHECK(guide.next == Next::probe);
    guide = offset_guide(calibrating("calibration_err_extruder2", 4, 2));
    CHECK(guide.next == Next::probe);
    auto state = calibrating("prehoming_error", 0);
    state.offset_homed = false;
    CHECK(offset_guide(state).next == Next::failed);
}

TEST(packages_list_their_plates)
{
    TemporaryDirectory directory;
    make_package(directory.path / "good.3mf", R"({"printer_model": "Snapmaker U1"})");
    const auto preview = read_preview(directory.path.string(), "good.3mf", 1);
    CHECK_EQUAL(preview.error, "");
    CHECK_EQUAL(preview.plates.size(), 2U);
    CHECK_EQUAL(preview.plates[0].number, 2);
    CHECK_EQUAL(preview.plates[1].number, 5);
}

TEST(a_malformed_package_reports_an_error)
{
    TemporaryDirectory directory;
    make_package(directory.path / "list.3mf", R"(["Snapmaker U1"])");
    CHECK_EQUAL(read_preview(directory.path.string(), "list.3mf", 1).error, "Unreadable project settings in 3MF");
    CHECK(!read_preview(directory.path.string(), "missing.3mf", 1).error.empty());
}

TEST(wifi_answers_are_read)
{
    CHECK_EQUAL(supplicant::unescape(R"(Caf\xc3\xa9 \"a\\b\" \)"), "Caf\xc3\xa9 \"a\\b\" \\");
    CHECK_EQUAL(supplicant::unescape(R"(\x4)"), "x4");
    const auto networks = supplicant::read_scan("bssid / frequency / signal level / flags / ssid\n"
                                                "a\t2412\t-80\t[WPA2-PSK-CCMP][ESS]\tHome\nb\t5180\t-45\t[WPA2-PSK-CCMP][ESS]\tHome\n"
                                                "c\t2412\t-30\t[WPA2-SAE-CCMP][ESS]\tNew\nd\t2412\t-60\t[ESS]\tOpen\n"
                                                "e\t2412\t-20\t[WPA2-EAP-CCMP][ESS]\tOffice\nf\t2412\t-10\t[ESS]\t\n"
                                                "g\t2412\t-10\t[ESS]\t\\n\ncut off");
    CHECK_EQUAL(networks.size(), 4U);
    CHECK(networks[0].ssid == "Office" && networks[0].security == WifiSecurity::unsupported);
    CHECK(networks[1].ssid == "New" && networks[1].security == WifiSecurity::sae);
    CHECK(networks[2].ssid == "Home" && networks[2].security == WifiSecurity::wpa && networks[2].signal == -45);
    CHECK(networks[3].security == WifiSecurity::open);
    CHECK(supplicant::read_scan("").empty() && supplicant::read_profiles("FAIL").empty() && supplicant::read_status("FAIL").empty());
}

namespace {
// Waits for work in a background thread.
bool wait_for(const std::function<bool()>& done)
{
    for (int turn = 0; turn < 500; ++turn) {
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

// A directory with everything that Wifi uses. The loopback interface takes the place of the adapter, and nothing in
// here changes it.
struct WifiFixture {
    TemporaryDirectory directory;
    Wifi::Options options;

    WifiFixture()
    {
        options.interface = "lo";
        options.config = (directory.path / "gui" / "wifi.conf").string();
        options.sockets = (directory.path / "sockets").string();
        options.supplicant = FAKE_SUPPLICANT;
        options.ifconfig = "true";
        options.dhcp = "true";
        options.compatibility_script = "/nowhere";
    }
    ~WifiFixture() { command("TERMINATE"); }

    // Talks to the service directly.
    std::string command(const std::string& text) const
    {
        return SupplicantSocket(options.sockets + "/" + options.interface).ask(text).value_or("");
    }
    std::string saved_file() const
    {
        std::ifstream file(options.config);
        return {std::istreambuf_iterator<char>(file), {}};
    }
};

// Waits for a job to end with this message.
bool ends_with(Wifi& wifi, const std::string& message)
{
    return wait_for([&] { return !wifi.snapshot().busy && wifi.snapshot().message == message; });
}
// Waits until the printer is in this network.
bool joins(Wifi& wifi, const std::string& ssid)
{
    return wait_for([&] { return !wifi.snapshot().busy && wifi.snapshot().connected == ssid; });
}
const WifiNetwork workshop{"Workshop", WifiSecurity::wpa};
}

TEST(wifi_starts_and_joins_a_network)
{
    WifiFixture f;
    {
        Wifi wifi(f.options);
        CHECK(wait_for([&] { return wifi.scan(); }));
        CHECK(ends_with(wifi, "Wi-Fi is off"));
        CHECK(wifi.enable(true));
        CHECK(wait_for([&] { return wifi.snapshot().enabled && wifi.snapshot().networks.size() == 2; }));
        CHECK_EQUAL(wifi.snapshot().networks[0].signal, -40);
        CHECK_EQUAL(wifi.snapshot().networks[1].ssid, "Caf\xc3\xa9");
        CHECK(!wifi.join(workshop, "short") && !wifi.join(workshop, "with\nbreak") && !wifi.join({"x", WifiSecurity::unsupported}, "password"));
        CHECK(wait_for([&] { return wifi.join(workshop, "a \"secret\" $(x)"); }));
        CHECK(ends_with(wifi, "Connected"));
        CHECK(joins(wifi, "Workshop"));
        CHECK(wait_for([&] { return wifi.snapshot().saved.size() == 1; }));
        CHECK(wifi.snapshot().saved[0].security == WifiSecurity::wpa);
    }
    CHECK(f.saved_file().find("ssid=576f726b73686f70") != std::string::npos);
    // It holds passwords.
    CHECK(std::filesystem::status(f.options.config).permissions() == (std::filesystem::perms::owner_read | std::filesystem::perms::owner_write));
    // The next start finds the service running, and leaves the connection alone.
    CHECK_EQUAL(f.command("DISCONNECT"), "OK");
    Wifi wifi(f.options);
    CHECK(wait_for([&] { return wifi.enable(true); }));
    CHECK(wait_for([&] { return wifi.snapshot().enabled && !wifi.snapshot().busy; }));
    CHECK_EQUAL(wifi.snapshot().connected, "");
}

TEST(a_failed_join_returns_to_the_network_before)
{
    WifiFixture f;
    Wifi wifi(f.options);
    CHECK(wait_for([&] { return wifi.enable(true); }));
    CHECK(wait_for([&] { return wifi.join(workshop, "password"); }));
    CHECK(ends_with(wifi, "Connected"));
    CHECK(wait_for([&] { return wifi.join({"Other", WifiSecurity::wpa}, "wrong-password"); }));
    CHECK(ends_with(wifi, "Wrong password, please try again"));
    CHECK(joins(wifi, "Workshop"));
    // Even for the same network, the password that works is kept.
    CHECK(wait_for([&] { return wifi.join(workshop, "wrong-password"); }));
    CHECK(ends_with(wifi, "Wrong password, please try again"));
    CHECK(joins(wifi, "Workshop"));
    // Leaving also gives up on joining.
    CHECK(wait_for([&] { return wifi.join({"Silent", WifiSecurity::open}, ""); }));
    CHECK(wait_for([&] { return wifi.snapshot().message == "Connecting..."; }));
    CHECK(!wifi.scan() && wifi.disconnect());
    CHECK(joins(wifi, ""));
    CHECK_EQUAL(supplicant::read_profiles(f.command("LIST_NETWORKS")).size(), 1U);
    CHECK_EQUAL(f.command("GET_NETWORK 0 psk"), "\"password\"");
}

TEST(saved_networks_are_replaced_preferred_and_forgotten)
{
    WifiFixture f;
    Wifi wifi(f.options);
    CHECK(wait_for([&] { return wifi.enable(true); }));
    for (const char* password : {"password", "new password"}) {
        CHECK(wait_for([&] { return wifi.join(workshop, password); }));
        CHECK(ends_with(wifi, "Connected"));
    }
    CHECK(wait_for([&] { return wifi.join({"Guests", WifiSecurity::open}, ""); }));
    CHECK(joins(wifi, "Guests"));
    CHECK(wait_for([&] { return wifi.snapshot().saved.size() == 2; }));
    CHECK(wait_for([&] { return wifi.join(workshop, "", true); }));
    CHECK(joins(wifi, "Workshop"));
    const auto file = f.saved_file();
    CHECK(file.find("\"password\"") == std::string::npos && file.find("disabled=1") == std::string::npos);
    CHECK_EQUAL(f.command("GET_NETWORK 1 priority") + f.command("GET_NETWORK 2 priority"), "10");
    CHECK(wait_for([&] { return wifi.forget({"Guests", WifiSecurity::open}); }));
    CHECK(wait_for([&] { return wifi.snapshot().saved.size() == 1; }));
    CHECK(f.saved_file().find("477565737473") == std::string::npos);
}

TEST(wifi_takes_over_from_the_service_of_the_system)
{
    WifiFixture f;
    std::filesystem::create_directories(f.options.sockets);
    const auto other = (f.directory.path / "system.conf").string();
    std::ofstream(other) << "ctrl_interface=" << f.options.sockets << "\n#network ssid=4f7468657273 priority=0\n";
    CHECK_EQUAL(std::system((f.options.supplicant + " -B -i lo -c " + other).c_str()), 0);
    Wifi wifi(f.options);
    CHECK(joins(wifi, "Others"));
    CHECK(wait_for([&] { return wifi.enable(true); }));
    CHECK(joins(wifi, ""));
    CHECK(wait_for([&] { return wifi.snapshot().saved.empty() && wifi.snapshot().enabled; }));
    CHECK(wait_for([&] { return wifi.enable(false); }));
    CHECK(wait_for([&] { return !wifi.snapshot().enabled && !wifi.snapshot().busy; }));
    CHECK_EQUAL(f.command("PING"), "");
}

TEST(wifi_follows_a_service_that_was_restarted)
{
    WifiFixture f;
    Wifi wifi(f.options);
    CHECK(wait_for([&] { return wifi.enable(true); }));
    CHECK(ends_with(wifi, ""));
    CHECK_EQUAL(f.command("TERMINATE"), "OK");
    // The socket is gone when the service has ended.
    CHECK(wait_for([&] { return !std::filesystem::exists(f.options.sockets + "/lo"); }));
    CHECK_EQUAL(std::system((f.options.supplicant + " -B -i lo -c " + f.options.config).c_str()), 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(2500));
    CHECK(wait_for([&] { return wifi.join(workshop, "wrong-password"); }));
    CHECK(ends_with(wifi, "Wrong password, please try again"));
}

TEST(a_network_without_an_address_wakes_the_dhcp_client)
{
    WifiFixture f;
    const auto calls = f.directory.path / "calls";
    f.options.dhcp = (f.directory.path / "dhcp").string();
    std::ofstream(f.options.dhcp) << "#!/bin/sh\necho \"$*\" >> " << calls.string() << "\n";
    std::filesystem::permissions(f.options.dhcp, std::filesystem::perms::owner_all);
    f.options.address_limit = std::chrono::milliseconds(500);
    Wifi wifi(f.options);
    CHECK(wait_for([&] { return wifi.enable(true); }));
    CHECK(wait_for([&] { return wifi.join({"Addressless", WifiSecurity::open}, ""); }));
    CHECK(wait_for([&] { return std::filesystem::exists(calls); }));
    std::this_thread::sleep_for(std::chrono::milliseconds(2500));
    std::ifstream file(calls);
    const std::string text{std::istreambuf_iterator<char>(file), {}};
    CHECK_EQUAL(text, "-n lo\n");
}

TEST(messages_and_values_are_translated)
{
    const std::filesystem::path root = "/tmp/u1-gui-test-words";
    std::filesystem::create_directories(root / "locales");
    std::filesystem::create_directories(root / "text");
    std::ofstream(root / "locales/en-GB.json") << R"({"nozzle1": "Toolhead 1", "fail": "Fail", "x": "%d left"})";
    std::ofstream(root / "locales/de-DE.json") << R"({"nozzle1": "Kopf 1", "fail": "Fehler", "x": "%d da"})";
    std::ofstream(root / "text/exception_en-GB.json") << R"({"0525-0000-0001": "Stuck_Pull it out.", "0525-0000-0002": "Plain"})";
    std::ofstream(root / "text/exception_de-DE.json") << R"({"0525-0000-0001": "Klemmt_Zieh es heraus."})";
    std::ofstream(root / "text/qr_url_en.json") << R"({"0525-0000-0001": "https://example.com/en"})";
    std::ofstream(root / "text/qr_url_zh.json") << R"({"0525-0000-0001": "https://example.com/zh"})";
    Translator words(root.string());
    CHECK_EQUAL(words.explain("0525-0000-0001").title, "Stuck");
    words.select("de-DE");
    CHECK_EQUAL(words.translate("Toolhead 1: PLA"), "Kopf 1: PLA");
    CHECK_EQUAL(words.translate("Toolhead 1, new tag"), "Kopf 1, new tag");
    // Capitals make no difference.
    CHECK_EQUAL(words.translate("toolhead 1"), "Kopf 1");
    CHECK_EQUAL(words.translate("Failed"), "Fehler");
    CHECK_EQUAL(words.translate("%d left"), "%d left");
    CHECK_EQUAL(words.explain("0525-0000-0001").text, "Zieh es heraus.");
    CHECK_EQUAL(words.explain("0525-0000-0001", true).help, "https://example.com/zh");
    // People can add what the firmware has no string for, and correct what it has.
    std::ofstream(root / "de-DE.json") << R"({"Emergency stop": "Nothalt", "Failed": "Fehlgeschlagen"})";
    Translator more(root.string(), root.string());
    more.select("de-DE");
    CHECK_EQUAL(more.translate("Emergency stop"), "Nothalt");
    CHECK_EQUAL(more.translate("Failed"), "Fehlgeschlagen");
    CHECK_EQUAL(more.translate("Toolhead 1"), "Kopf 1");
    // Not translated by the firmware, and not known at all.
    CHECK_EQUAL(words.explain("0525-0000-0002").text, "Plain");
    CHECK(words.explain("0999-0000-0000").text.empty());
    std::filesystem::remove_all(root);
}

namespace {
}

TEST(print_files_are_exported_to_a_drive)
{
    FakeRoot root("export");
    root.write("home/lava/printer_data/gcodes/sub/b.gcode", "x");
    Storage storage(root.path.string());
    CHECK(!storage.export_to_usb({"../a.gcode"}));
    CHECK(storage.export_to_usb({"sub/b.gcode", "missing.gcode"}));
    CHECK(!storage.export_to_usb({"sub/b.gcode"}));
    CHECK(wait_for([&] { return !storage.snapshot().busy; }));
    CHECK(storage.snapshot().failed);
    CHECK(root.has("mnt/udisk/b.gcode"));
    CHECK(!root.has("mnt/udisk/missing.gcode.part"));
}

TEST(programs_run_without_a_shell)
{
    using namespace std::chrono_literals;
    std::atomic<bool> stop{false};
    CHECK_EQUAL(run_program({"true"}, 5s, stop), 0);
    CHECK_EQUAL(run_program({"/bin/sh", "-c", "exit 4"}, 5s, stop), 4);
    CHECK_EQUAL(run_program({"/nowhere/program"}, 5s, stop), -1);
    CHECK_EQUAL(run_program({"test", "a b; false", "=", "a b; false"}, 5s, stop), 0);
    const auto before = std::chrono::steady_clock::now();
    CHECK_EQUAL(run_program({"/bin/sh", "-c", "sleep 30; true"}, 1s, stop), -1);
    stop = true;
    CHECK_EQUAL(run_program({"sleep", "30"}, 60s, stop), -1);
    CHECK(std::chrono::steady_clock::now() - before < 10s);
}

TEST(service_switches_use_the_firmware_scripts)
{
    FakeRoot root("switches");
    System system(root.path.string());
    const auto done = [&] { return !system.snapshot().busy; };
    CHECK(!system.advanced());
    CHECK(system.set_advanced(true));
    CHECK(wait_for(done));
    CHECK(system.advanced() && root.has("oem/printer_data/.fluidd"));
    CHECK(root.called("S61moonraker restart"));
    CHECK(system.set_advanced(false));
    CHECK(wait_for(done));
    CHECK(!system.advanced() && !system.snapshot().failed);
    CHECK(system.set_ssh(true));
    CHECK(wait_for(done));
    CHECK(root.called("S50dropbear start --force"));
    CHECK(!system.ssh_running());
    root.write("proc/77/comm", "dropbear\n");
    CHECK(system.ssh_running());
}

TEST(firmware_files_are_recognized_by_their_content)
{
    FakeRoot root("firmware");
    const std::string mark = "\x88\x1a\x47\xdf";
    root.write("mnt/udisk/U1_new.bin", mark + "rest");
    root.write("mnt/udisk/other.bin", "something else");
    root.write("mnt/udisk/._U1_new.bin", mark);
    root.write("mnt/udisk/short.bin", "\x88");
    root.write("userdata/gcodes/firmware/saved.bin", mark);
    const System system(root.path.string());
    const auto files = system.firmware_files();
    CHECK_EQUAL(files.size(), 2U);
    CHECK_EQUAL(files[0].path, "/mnt/udisk/U1_new.bin");
    CHECK(files[0].usb && files[0].size == 8);
    CHECK_EQUAL(files[1].path, "/userdata/gcodes/firmware/saved.bin");
}

TEST(videos_are_exported_under_safe_names)
{
    FakeRoot root("videos");
    root.write("userdata/.tmp_timelapse/7/out.mp4", "video");
    Storage storage(root.path.string());
    CHECK(!storage.export_videos({{"relative.mp4", "a"}}));
    CHECK(storage.export_videos({{"/userdata/.tmp_timelapse/7/out.mp4", "Cube: 2/3-20261201"}}));
    CHECK(wait_for([&] { return !storage.snapshot().busy; }));
    CHECK_EQUAL(storage.snapshot().message, "Export successful");
    CHECK(root.has("mnt/udisk/Cube_ 2_3-20261201.mp4"));
}

TEST(wifi_compatibility_uses_the_firmware_script)
{
    const std::string script = "/tmp/u1-gui-test-compat.sh";
    std::filesystem::remove("/tmp/u1-gui-test-compat.state");
    std::ofstream(script) << "#!/bin/sh\nS=/tmp/u1-gui-test-compat.state\n"
                             "[ \"$1\" = get ] && { [ -f $S ] && echo Enabled || echo Disabled; }\n"
                             "[ \"$1 $2\" = \"set enable\" ] && touch $S\n[ \"$1 $2\" = \"set disable\" ] && rm -f $S\nexit 0\n";
    std::filesystem::permissions(script, std::filesystem::perms::owner_all);
    WifiFixture f;
    f.options.compatibility_script = script;
    Wifi wifi(f.options);
    CHECK(wait_for([&] { return wifi.snapshot().compatible == false; }));
    CHECK(wait_for([&] { return wifi.set_compatible(true); }));
    CHECK(wait_for([&] { return wifi.snapshot().compatible == true; }));
    CHECK(wait_for([&] { return wifi.set_compatible(false); }));
    CHECK(wait_for([&] { return wifi.snapshot().compatible == false; }));
}

TEST(update_reports_are_read)
{
    DeviceIndicators indicators("tcp://127.0.0.1:1");
    const std::string report = R"({"method": "notify_system_upgrade", "params": [{"state": "upgrading", "percent": 35, "message": "m"}]})";
    indicators.decode("camera/notification", report.data(), static_cast<int>(report.size()));
    CHECK_EQUAL(indicators.snapshot().update.state, "");
    indicators.decode("system/notification", report.data(), static_cast<int>(report.size()));
    CHECK_EQUAL(indicators.snapshot().update.state, "upgrading");
    CHECK_EQUAL(indicators.snapshot().update.percent, 35);
}

TEST(the_camera_answers_and_reports)
{
    DeviceIndicators indicators("tcp://127.0.0.1:1");
    const auto send = [&](const char* topic, const std::string& text) { indicators.decode(topic, text.data(), static_cast<int>(text.size())); };
    // The answer to somebody else.
    send("camera/response", R"({"id": 7, "result": {"monitoring": true, "timelapse": false}})");
    CHECK(indicators.snapshot().camera == Signal::unknown);
    // The thread clears the state while there is no broker, so this looks right after each message.
    const auto own = R"({"id": )" + std::to_string(DeviceIndicators::camera_question_id);
    CHECK(wait_for([&] {
        send("camera/response", own + R"(, "result": {"monitoring": false, "timelapse": false}})");
        return indicators.snapshot().camera == Signal::off;
    }));
    CHECK(wait_for([&] {
        send("camera/notification", R"({"method": "notify_camera_status_change", "params": [{"monitoring": true}]})");
        return indicators.snapshot().camera == Signal::on;
    }));
}

TEST(spools_are_read_as_spoolman_sends_them)
{
    const auto read = [](const char* text) { return read_spool(json::parse(text).get()); };
    const auto spool = read(R"({"id": 44, "registered": "2026-12-20T10:00:00Z", "last_used": "2026-12-19T08:00:00Z", "remaining_weight": 455.4,
        "initial_weight": 500, "remaining_length": 152000, "location": "Shelf B2", "extra": {"card_uids": "\"04a2b3c4,1B3C\""},
        "filament": {"name": "Matte Teal", "material": "PLA", "color_hex": "2fb5a8", "diameter": 1.75, "weight": 1000, "vendor": {"name": "Polymaker"}}})");
    CHECK_EQUAL(spool.id, 44);
    CHECK_EQUAL(spool.title(), "PLA Matte Teal");
    CHECK_EQUAL(spool.brand, "Polymaker");
    CHECK_EQUAL(spool.last_used, "2026-12-19");
    CHECK_EQUAL(*spool.color, 0x2fb5a8U);
    CHECK(*spool.full_grams == 500 && *spool.meters == 152);
    CHECK(spool.has_tag("04A2B3C4") && spool.has_tag("1B3C") && !spool.has_tag("04A2"));
    // Newer servers keep the tags themselves. Most other fields can be missing.
    const auto bare = read(R"({"id": 3, "tags": [{"uid": "aabb"}], "filament": {"material": "PETG", "multi_color_hexes": "FF0000,00FF00", "weight": 1000}})");
    CHECK(bare.has_tag("AABB") && !bare.grams && *bare.full_grams == 1000);
    CHECK_EQUAL(bare.title(), "PETG");
    CHECK_EQUAL(*bare.color, 0xff0000U);
    CHECK_EQUAL(read(R"({"id": 1, "filament": {"name": "Silk PLA", "material": "PLA"}})").title(), "Silk PLA");
    CHECK_EQUAL(read(R"("nonsense")").id, 0);
    CHECK_EQUAL(read_spool(nullptr).id, 0);
}

TEST(matching_spools_have_the_material_and_the_closest_color)
{
    std::vector<Spool> spools(4);
    const uint32_t colors[]{0x000000, 0xf0f0f0, 0xffffff, 0xffffff};
    for (int index = 0; index < 4; ++index) {
        spools[index].id = index + 1;
        spools[index].material = index == 3 ? "PETG" : "PLA";
        spools[index].color = colors[index];
    }
    const auto found = matching_spools(spools, "pla", 0xffffffU);
    CHECK_EQUAL(found.size(), 3U);
    CHECK(found[0]->id == 3 && found[1]->id == 2 && found[2]->id == 1);
    CHECK(matching_spools(spools, "NONE", {}).empty() && matching_spools(spools, "", {}).empty());
}

TEST(the_catalog_is_consistent)
{
    for (const auto& vendor : filament_vendors()) CHECK(!filament_materials(vendor).empty());
    CHECK_EQUAL(filament_vendors().size(), 3U);
    CHECK(!fits_fine_nozzle("PLA-CF", ""));
    CHECK(!fits_fine_nozzle("PLA", "Wood"));
    CHECK(fits_fine_nozzle("PLA", "Matte"));
}

// The panel stays on, because the touch controller can go to sleep with it.
TEST(the_backlight_goes_off_and_comes_back)
{
    FakeRoot root("backlight");
    const auto lights = (root.path / "backlight").string();
    const auto value = [&root] {
        std::ifstream file(root.path / "backlight/panel/bl_power");
        std::string text;
        file >> text;
        return text;
    };
    // An earlier program can have left it off.
    root.write("backlight/panel/bl_power", "4");
    {
        app::DisplayPower power(lights);
        CHECK_EQUAL(value(), "0");
        CHECK(power.set(false));
        CHECK_EQUAL(value(), "4");
        CHECK(power.set(true));
        CHECK_EQUAL(value(), "0");
        power.set(false);
    }
    CHECK_EQUAL(value(), "0");
    // Without a backlight the caller has to draw a black screen instead.
    app::DisplayPower none((root.path / "missing").string());
    CHECK(none.set(true) && !none.set(false));
}

// Runs the tests that match the argument, or all of them.
int main(int argc, char** argv) { return check::run(argc, argv); }

TEST(an_interrupted_update_ends_as_failed)
{
    using namespace std::chrono_literals;
    const std::string report = R"({"method": "notify_system_upgrade", "params": [{"state": "upgrading", "percent": 35}]})";
    const auto now = std::chrono::steady_clock::now();
    DeviceIndicators indicators("tcp://127.0.0.1:1");
    const auto state = [&indicators] { return indicators.snapshot().update.state; };
    const auto start = [&] { indicators.decode("system/notification", report.data(), static_cast<int>(report.size())); };
    start();
    indicators.watch_update(now + 5min, true);
    CHECK_EQUAL(state(), "upgrading");
    indicators.watch_update(now + 16min, true);
    CHECK_EQUAL(state(), "failed");
    CHECK(!indicators.snapshot().update.message.empty());
    // The broker was gone. A service that lives reports again soon after it is back.
    start();
    indicators.watch_update(now + 1min, false);
    indicators.watch_update(now + 2min, true);
    CHECK_EQUAL(state(), "upgrading");
    indicators.watch_update(now + 3min + 1s, true);
    CHECK_EQUAL(state(), "failed");
}
