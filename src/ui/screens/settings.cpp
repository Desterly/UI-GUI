// The settings menu and its smaller pages.

#include "ui/screens/settings.hpp"

#include "ui/screens/calibration.hpp"
#include "ui/screens/device.hpp"
#include "ui/screens/filament.hpp"
#include "ui/screens/format.hpp"
#include "ui/screens/network.hpp"
#include "ui/screens/service.hpp"
#include "ui/screens/timelapse.hpp"
#include "ui/ui.hpp"

namespace {
// In minutes, or "Never".
std::string timeout_label(int seconds)
{
    return seconds ? std::to_string(seconds / 60) + " minutes" : "Never";
}
}

// The most common entries come first.
void SettingsScreen::build()
{
    header("Settings");
    auto* list = make_.scroll(root_, 59, 247);
    int index = 0;
    const auto add = [this, list, &index](const std::string& title, Click open) {
        make_.row(list, index++, title, std::move(open));
    };
    ethernet_ = ui_.indicators().ethernet;
    add("Wi-Fi", [this] { ui_.open<NetworkScreen>(); });
    if (!ethernet_.empty()) make_.set(make_.value_row(list, index++, "Ethernet", [] {}, 200), ethernet_);
    add("LAN Mode", [this] { ui_.open<LanScreen>(); });
    add("Print Preferences", [this] { ui_.open<PreferencesScreen>(); });
    add("Device Calibration", [this] { ui_.open<CalibrationScreen>(); });
    add("Maintenance", [this] { ui_.open<MaintenanceScreen>(); });
    add("Screen Timeout | " + timeout_label(ui_.settings().screen_timeout()), [this] { ui_.open<TimeoutScreen>(); });
    add("Export Time-lapse", [this] { ui_.open<TimelapseScreen>(); });
    add("Storage Capacity", [this] { ui_.open<StorageScreen>(); });
    add("About", [this] { ui_.open<AboutScreen>(); });
    add("Language", [this] { ui_.open<LanguageScreen>(); });
}

// A cable was connected or removed, so a row has to come or go.
void SettingsScreen::update()
{
    if (ethernet_ != ui_.indicators().ethernet) ui_.rebuild();
}

// Asks for the details of the printer.
AboutScreen::AboutScreen(Ui& ui) : Screen(ui)
{
    printer_.query(Query::machine);
    printer_.query(Query::capacity);
}

// Rows with a page behind them can be tapped. The others only show a value.
void AboutScreen::build()
{
    header("About");
    auto* list = make_.scroll(root_, 57, 220);
    constexpr const char* titles[]{"Device Name", "Firmware Version", "Storage Capacity", "Serial Number", "MAC Address"};
    const Click pages[]{[this] { ui_.open<IdentityScreen>(); }, [this] { ui_.open<FirmwareScreen>(); },
                        [this] { ui_.open<StorageScreen>(); }, {}, {}};
    for (int index = 0; index < 5; ++index) {
        values_[index] = make_.value_row(list, index, titles[index], pages[index] ? pages[index] : Click([] {}), 250);
    }
    make_.row(list, 5, "Certifications", [this] { ui_.open<CertificationScreen>(); });
    make_.text(root_, "u1-gui | " U1_GUI_VERSION, 16, 288, 448, &lv_font_montserrat_14, theme::subtle);
}

// Fills in what is known.
void AboutScreen::update()
{
    const auto shown = [](const std::string& value) { return value.empty() ? "--" : value; };
    make_.set(values_[0], shown(state_.device_name));
    make_.set(values_[1], shown(state_.firmware_version));
    make_.set(values_[2], shown(state_.capacity));
    make_.set(values_[3], shown(state_.serial_number));
    make_.set(values_[4], shown(ui_.mac_address()));
}

// Choosing a time saves it and closes the page. The option below leaves the page open, to show the change.
void TimeoutScreen::build()
{
    header("Screen timeout");
    make_.text(root_, "Turn this display off after inactivity. Tap to wake.", 16, 65, 448, &lv_font_montserrat_14,
               theme::subtle);
    int index = 0;
    for (const int seconds : SettingsStore::screen_timeouts) {
        make_.button(root_, timeout_label(seconds), 14 + index % 2 * 231, 109 + index / 2 * 66, 221, 52, [this, seconds] {
            if (ui_.settings().save_screen_timeout(seconds)) ui_.back();
            else say("Could not save screen timeout.");
        }, seconds == ui_.settings().screen_timeout());
        ++index;
    }
    const bool on = ui_.settings().awake_while_printing();
    auto* option = make_.button(root_, "", 14, 241, 452, 43, [this, on] {
        if (ui_.settings().save_awake_while_printing(!on)) ui_.rebuild();
        else say("Could not save this setting");
    });
    auto* box = make_.check_box(option, 10, 10, on);
    auto* title = make_.text(option, "Keep on while printing", 42, 11, 390, &lv_font_montserrat_16, theme::ink);
    if (ui_.settings().screen_timeout() == 0) {
        // It makes no difference when the display never turns off.
        Widgets::enable(option, false);
        Widgets::set_text_color(title, theme::disabled);
        if (on) Widgets::set_background(box, theme::disabled);
    }
    notice(292);
}

// Lists the languages that this printer has. The choice applies at once.
void LanguageScreen::build()
{
    header("Language");
    auto* list = make_.scroll(root_, 56, 218);
    int index = 0;
    for (const auto& language : ui_.translator().available()) {
        make_.row(list, index++, language.name, [this, code = std::string(language.code)] {
            ui_.translator().select(code);
            if (ui_.settings().save_language(ui_.translator().current())) ui_.back();
            else say("Could not save the language.");
        });
    }
    notice(286);
}

// Not every detector has all three levels.
void choose_sensitivity(Ui& ui, Detector detector, const std::string& title, std::function<void(bool)> report)
{
    const auto& current = ui.state().sensitivity[static_cast<int>(detector)];
    std::vector<Dialogs::Choice> choices;
    for (const char* level : {"low", "medium", "high"}) {
        // The first two detectors have no medium level.
        if (level == std::string("medium") && detector != Detector::nozzle_clump && detector != Detector::entangle) continue;
        choices.push_back({level_name(level), [&ui, detector, level, report] { report(ui.printer().sensitivity(detector, level)); },
                           current == level});
    }
    ui.dialogs().choose(title, std::move(choices));
}

// Matching filaments is a setting of the interface. All others belong to the printer.
void PreferencesScreen::build()
{
    header("Print Preferences");
    auto* list = make_.scroll(root_, 57, 213);
    int index = 0;
    match_ = make_.value_row(list, index++, "Filament Auto Mapping", [this] {
        if (!ui_.settings().save_match_filament(!ui_.settings().match_filament())) say("Could not save this setting");
    });
    constexpr const char* titles[]{"Auto-Refill", "Allow auto-refill with different colors", "LED Off After Print",
                                   "Air Printing Detection"};
    for (int field = 0; field < 4; ++field) {
        values_[field] = make_.value_row(list, index++, titles[field], [this, field] {
            const auto current = state_.preferences[field];
            report(current && printer_.prefer(static_cast<Preference>(field), !*current));
        });
    }
    sensitivity_ = make_.value_row(list, index++, "Air Printing Detection Sensitivity", [this] {
        choose_sensitivity(ui_, Detector::entangle, "Detection Sensitivity", [this](bool accepted) { report(accepted); });
    }, 90);
    make_.row(list, index++, "Auto Loading", [this] { ui_.open<FeederServiceScreen>(); });
    make_.row(list, index++, "AI Monitoring", [this] { ui_.open<MonitoringScreen>(); });
    notice(280, 14, 452, 2);
}

// Shows what the printer reports, so a change that it refused does not stay on the page.
void PreferencesScreen::update()
{
    make_.set(match_, on_off(ui_.settings().match_filament()));
    for (std::size_t index = 0; index < values_.size(); ++index) make_.set(values_[index], on_off(state_.preferences[index]));
    make_.set(sensitivity_, level_name(state_.sensitivity[static_cast<int>(Detector::entangle)]));
}

// Each detector has a switch and a level.
void MonitoringScreen::build()
{
    header("AI Monitoring");
    auto* list = make_.scroll(root_, 57, 213);
    constexpr const char* titles[]{"AI Monitoring", "Spaghetti Detection", "Foreign Object Detection", "Nozzle Clumping Detection"};
    int index = 0;
    for (int field = 0; field < 4; ++field) {
        values_[field] = make_.value_row(list, index++, titles[field], [this, field] {
            const auto current = state_.detector[field];
            if (!current) return;
            const auto change = [this, field, current] { report(printer_.ai(field, !*current)); };
            if (*current && state_.active()) {
                dialogs_.confirm("AI Monitoring", "Print in progress. Disable AI monitoring anyway?", "Turn off", change);
            } else {
                change();
            }
        });
        if (!field) continue;
        const auto detector = static_cast<Detector>(field - 1);
        levels_[field - 1] = make_.value_row(list, index++, "    Sensitivity", [this, detector, title = titles[field]] {
            choose_sensitivity(ui_, detector, title, [this](bool accepted) { report(accepted); });
        }, 90);
    }
    notice(280, 14, 452, 2);
}

// Shows what the printer reports.
void MonitoringScreen::update()
{
    for (std::size_t index = 0; index < values_.size(); ++index) make_.set(values_[index], on_off(state_.detector[index]));
    for (std::size_t index = 0; index < levels_.size(); ++index) make_.set(levels_[index], level_name(state_.sensitivity[index]));
}
