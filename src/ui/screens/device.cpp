// Pages about the printer itself: messages, maintenance, firmware, usage and storage.

#include "ui/screens/device.hpp"

#include "device/system.hpp"
#include "ui/screens/calibration.hpp"
#include "ui/screens/controls.hpp"
#include "ui/screens/filament.hpp"
#include "ui/screens/files.hpp"
#include "ui/screens/format.hpp"
#include "ui/screens/job.hpp"
#include "ui/screens/service.hpp"
#include "ui/ui.hpp"

#include <algorithm>
#include <utility>

// Asks for a fresh list.
MessagesScreen::MessagesScreen(Ui& ui) : Screen(ui) { printer_.query(Query::messages); }

// The list is filled when the messages are known.
void MessagesScreen::build()
{
    header("Device Assistant");
    list_ = make_.scroll(root_, 57, 248);
    shown_.clear();
}

// Uses the printer's own title for a problem if it has one.
void MessagesScreen::update()
{
    const auto version = std::to_string(state_.messages_generation) + (state_.connected ? "c" : "-");
    if (version == shown_) return;
    shown_ = version;
    lv_obj_clean(list_);
    int index = 0;
    for (const auto& message : state_.messages) {
        const auto known = ui_.translator().explain(message.number());
        const auto title = !known.title.empty() ? known.title : !message.text.empty() ? message.text : "Code " + message.number();
        make_.row(list_, index++, title, [this, message] { ui_.open<MessageScreen>(message); });
    }
    if (!index) make_.text(list_, state_.connected ? "No device messages" : "Waiting for printer", 12, 14, 418,
                           &lv_font_montserrat_16, theme::subtle);
}

// The explanation, the code, and a link to help.
void MessageScreen::build()
{
    header("Device Assistant");
    const auto known = ui_.translator().explain(message_.number(), ui_.translator().current() == "zh-CN");
    const int width = known.help.empty() ? 448 : 300;
    make_.text(root_, known.title.empty() ? "Printer message" : known.title, 16, 58, width, &lv_font_montserrat_18, theme::ink, 2);
    make_.text(root_, known.text.empty() ? message_.text : known.text, 16, 106, width, &lv_font_montserrat_16, theme::subtle, 6);
    // The code names the problem in the documentation and to support.
    make_.text(root_, "Error Code", 16, 232, 100, &lv_font_montserrat_14, theme::subtle);
    make_.text(root_, message_.full_number(), 120, 232, 340, &lv_font_montserrat_14, theme::mint);
    if (!known.help.empty()) {
        make_.qr_code(root_, known.help, 340, 62, 118);
        make_.text(root_, "Scan for help", 330, 198, 140, &lv_font_montserrat_14, theme::subtle);
    }
    make_.button(root_, "Clear", 14, 263, 143, 43, [this] {
        if (printer_.clear_message(message_)) ui_.back();
        else report(false);
    });
    if (auto fix = remedy(ui_, message_)) make_.button(root_, "Troubleshoot", 322, 263, 144, 43, std::move(fix), true);
}

// Goes by the part of the printer that reported the problem.
Click remedy(Ui& ui, const DeviceMessage& message)
{
    // Numbered by the firmware's exception manager.
    switch (message.module) {
    case 523:
        if (message.code == 37) return [&ui] { open_toolhead_guide(ui); };
        return [&ui] { ui.open<ControlsScreen>(ControlsScreen::Tab::toolheads); };
    case 525: return [&ui] { ui.open<FilamentScreen>(); };
    case 526: return [&ui] { ui.open<ControlsScreen>(); };
    case 528: return [&ui] { ui.open<ControlsScreen>(ControlsScreen::Tab::movement); };
    case 530:
        // The docks and the home position. There are no pages for them here.
        if (message.code >= 19 && message.code <= 28) return {};
        if (message.code == 29) return [&ui] { ui.open<ScrewsScreen>(); };
        return [&ui] { ui.open<CalibrationScreen>(); };
    case 531:
        if (message.code == 9) return [&ui] { ui.open<StorageScreen>(); };
        return {};
    case 532:
        if (!ui.state().active()) return {};
        return [&ui] { ui.restart_at<PrintScreen>(); };
    case 533: return [&ui] { ui.open<FanScreen>(); };
    default: return {};
    }
}

// Results of earlier tasks are not news.
MaintenanceScreen::MaintenanceScreen(Ui& ui) : Screen(ui)
{
    if (ui_.system()) revision_ = ui_.system()->snapshot().revision;
}

// Pages first, switches at the end.
void MaintenanceScreen::build()
{
    header("Maintenance");
    auto* list = make_.scroll(root_, 57, 213);
    make_.row(list, 0, "Usage Statistics", [this] { ui_.open<UsageScreen>(); });
    make_.row(list, 1, "Toolhead Info", [this] { ui_.open<ControlsScreen>(ControlsScreen::Tab::toolheads); });
    make_.row(list, 2, "Filament Feeder", [this] { ui_.open<FeederServiceScreen>(); });
    make_.row(list, 3, "Manual Leveling", [this] { ui_.open<ScrewsScreen>(); });
    values_[0] = make_.value_row(list, 4, "Advanced Mode", [this] { toggle_advanced(); });
    values_[1] = make_.value_row(list, 5, "Maintenance Mode", [this] { toggle_maintenance(); });
    values_[2] = make_.value_row(list, 6, "Root Access", [this] { toggle_root(); });
    notice(280, 14, 452, 2);
}

// Shows the real state of the switches, which can also change elsewhere.
void MaintenanceScreen::update()
{
    make_.set(values_[1], on_off(state_.maintenance_mode));
    auto* system = ui_.system();
    if (!system) return;
    const auto status = system->snapshot();
    const auto now = std::chrono::steady_clock::now();
    if (status.revision != revision_ && !status.busy) {
        revision_ = status.revision;
        ssh_checked_ = {};
        if (status.task == System::Task::advanced || status.task == System::Task::ssh) say(status.message);
    }
    if (now - ssh_checked_ > std::chrono::seconds(2)) {
        ssh_checked_ = now;
        ssh_ = system->ssh_running();
    }
    make_.set(values_[0], on_off(system->advanced()));
    make_.set(values_[2], on_off(ssh_));
}

// Moonraker restarts, so the printer has to be idle.
void MaintenanceScreen::toggle_advanced()
{
    auto* system = ui_.system();
    if (!system || !state_.idle()) {
        report(false);
        return;
    }
    const auto set = [this, system](bool on) { say(system->set_advanced(on) ? "Saving..." : "Another operation is still running"); };
    if (system->advanced()) {
        dialogs_.confirm("Disable Advanced Mode", "Fluidd can then no longer change the configuration files. Changes that were made stay.", "Disable",
                         [set] { set(false); });
        return;
    }
    dialogs_.ask("Advanced Mode", "Fluidd can then change the printer's configuration files. Wrong values can switch off temperature "
                 "protection and damage the printer, and Snapmaker may not cover that.",
                 "Cancel", [] {}, "Enable", [set] { set(true); });
}

// Only switching it on needs a warning.
void MaintenanceScreen::toggle_maintenance()
{
    if (!state_.maintenance_mode) {
        report(false);
        return;
    }
    if (*state_.maintenance_mode) {
        report(printer_.maintenance_mode(false));
        return;
    }
    dialogs_.ask("Maintenance Mode", "Mistakes in this mode can affect printing. Turn it on only when Snapmaker's support asks for it. "
                 "It ends when the printer restarts.",
                 "Cancel", [] {}, "Enable", [this] { report(printer_.maintenance_mode(true)); });
}

// The choice is saved, so that SSH is available again after a restart.
void MaintenanceScreen::toggle_root()
{
    auto* system = ui_.system();
    if (!system) {
        report(false);
        return;
    }
    const auto set = [this, system](bool on) {
        if (!system->set_ssh(on)) say("Another operation is still running");
        else say(ui_.settings().save_root_access(on) ? "Saving..." : "This lasts only until the printer restarts");
    };
    if (ssh_) {
        dialogs_.confirm("Close Root Access", "Nobody can then sign in to the printer over SSH.", "Close", [set] { set(false); });
        return;
    }
    dialogs_.ask("Root Access", "Anybody on your network who knows the password can then control everything over SSH. Wrong changes can "
                 "stop the printer from starting, and Snapmaker may not cover that.",
                 "Cancel", [] {}, "Enable", [set] { set(true); });
}

// Asks for the current name.
IdentityScreen::IdentityScreen(Ui& ui) : Screen(ui) { printer_.query(Query::machine); }

// A field and a keyboard.
void IdentityScreen::build()
{
    header("Device name");
    name_ = make_.entry(root_, "Printer name", 14, 59, 306, 43, 32);
    make_.keyboard(root_, 110, 160, {name_}, [this] { rename(); });
    make_.button(root_, "Save", 328, 59, 138, 43,
                 [this] { rename(); }, true);
    notice(280);
    filled_ = false;
}

// Sends the name. The printer checks it.
void IdentityScreen::rename() { report(printer_.rename_device(lv_textarea_get_text(name_))); }

// Fills in the current name once.
void IdentityScreen::update()
{
    // The name can arrive after the screen opens. Never overwrite typing.
    if (filled_ || state_.device_name.empty()) return;
    filled_ = true;
    if (!lv_textarea_get_text(name_)[0]) lv_textarea_set_text(name_, state_.device_name.c_str());
}

// Asks for the installed version.
FirmwareScreen::FirmwareScreen(Ui& ui) : Screen(ui), seen_(ui.indicators().update) { printer_.query(Query::machine); }

// Fills the page with empty lines that update() completes.
void FirmwareScreen::build()
{
    header("Firmware Version");
    version_ = make_.text(root_, "", 16, 58, 446, &lv_font_montserrat_18, theme::ink);
    status_ = make_.text(root_, "", 16, 90, 446, &lv_font_montserrat_16, theme::subtle, 3);
    meter_ = make_.meter(root_, 16, 168, 446, 8);
    notice(190, 14, 452, 3);
    local_ = make_.button(root_, "Local Update", 298, 263, 168, 43, [this] {
        ui_.open<FirmwareFilesScreen>([this](const std::string& path) {
            install_requested_ = printer_.install_update_file(path);
            return install_requested_;
        });
    }, true);
}

// Also right after the request, before the first report arrives.
bool FirmwareScreen::installing() const
{
    const auto& progress = ui_.indicators().update;
    return progress.state == "upgrading" || (install_requested_ && progress.state != "failed");
}

// Follows the update to its end.
void FirmwareScreen::update()
{
    const auto& progress = ui_.indicators().update;
    if (progress.state != seen_.state || progress.reason != seen_.reason) {
        seen_ = progress;
        if (progress.state == "success") install_requested_ = false;
        if (progress.state == "failed") {
            install_requested_ = false;
            say(progress.message.empty() ? "The update failed" : progress.message);
        }
    }
    make_.set(version_, state_.firmware_version.empty() ? "Firmware version unavailable" : "Installed | " + state_.firmware_version);
    const bool active = installing();
    make_.set(status_, active ? "Installing. Keep the printer on. " + (progress.state == "upgrading" ? std::to_string(progress.percent) + "%" : "")
                              : "To update, put a firmware file in the top directory of a USB drive and choose Local Update.");
    Widgets::set_text_color(status_, active ? theme::mint : theme::subtle);
    Widgets::show(meter_, active);
    Widgets::set_meter(meter_, progress.percent);
    Widgets::enable(local_, !active && state_.idle());
}

// The printer must not be used while it is installing.
bool FirmwareScreen::leave()
{
    if (ui_.indicators().update.state != "upgrading") return true;
    say("Wait until the update is installed");
    return false;
}

// Asks for the totals. The other counters arrive with the status.
UsageScreen::UsageScreen(Ui& ui) : Screen(ui) { printer_.query(Query::usage); }

// Counters at the top, maintenance below.
void UsageScreen::build()
{
    header("Usage Statistics");
    auto* list = make_.scroll(root_, 57, 214);
    int index = 0;
    const auto line = [this, list, &index](const std::string& title) {
        auto* row = make_.panel(list, 0, index++ * 34, 447, 30);
        make_.text(row, title, 12, 7, 250, &lv_font_montserrat_14, theme::subtle);
        auto* value = make_.text(row, "", 262, 6, 173, &lv_font_montserrat_16, theme::ink);
        lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_RIGHT, 0);
        return value;
    };
    jobs_ = line("Print jobs");
    time_ = line("Total Print Time");
    for (int tool = 0; tool < tool_count; ++tool) pickups_[tool] = line(tool_title(tool) + " pickups");
    make_.text(list, "Lubrication", 12, index * 34 + 14, 200, &lv_font_montserrat_14, theme::subtle);
    lubrication_ = make_.text(list, "", 12, index * 34 + 34, 260, &lv_font_montserrat_16, theme::ink);
    make_.button(list, "Lubricate", 286, index * 34 + 13, 161, 40, [this] { open_toolhead_guide(ui_); });
    const int filter_top = index * 34 + 65;
    make_.text(list, "Filter working time", 12, filter_top + 1, 250, &lv_font_montserrat_14, theme::subtle);
    filter_ = make_.text(list, "", 12, filter_top + 21, 260, &lv_font_montserrat_16, theme::ink);
    make_.button(list, "Replace Filter", 286, filter_top, 161, 40, [this] { open_filter_guide(ui_); });
    notice(281, 14, 452, 2);
}

// Works out from the counters whether the toolheads need grease.
void UsageScreen::update()
{
    make_.set(jobs_, reading(state_.total_jobs, ""));
    make_.set(time_, state_.total_print_seconds ? duration(*state_.total_print_seconds) : "--");
    // Thresholds of the firmware's own maintenance report.
    constexpr int tool_limit = 25100;
    constexpr int total_limit = 100000;
    int total = 0;
    int most = 0;
    bool known = false;
    for (int tool = 0; tool < tool_count; ++tool) {
        const auto& state = state_.tools[tool];
        make_.set(pickups_[tool], reading(state.pickups, ""));
        if (!state.pickups) continue;
        known = true;
        const int since = *state.pickups - state.serviced_pickups.value_or(0);
        total += since;
        most = std::max(most, since);
    }
    const bool due = total >= total_limit || most >= tool_limit;
    make_.set(lubrication_, !known ? "--" : due ? "Due now" : std::to_string(total) + " pickups since");
    Widgets::set_text_color(lubrication_, due ? theme::amber : theme::ink);
    make_.set(filter_, state_.filter_seconds ? duration(*state_.filter_seconds) : "Top cover not connected");
}

// Asks for the free space.
StorageScreen::StorageScreen(Ui& ui) : Screen(ui) { printer_.query(Query::capacity); }

// The free space, and the way to the files.
void StorageScreen::build()
{
    header("Storage Capacity");
    capacity_ = make_.text(root_, "", 16, 75, 446, &lv_font_montserrat_24, theme::ink, 2);
    make_.button(root_, "Browse local files", 14, 143, 221, 46, [this] { ui_.open<FilesScreen>(); });
    notice(276, 14, 452, 2);
}

// Shows the answer when it is there.
void StorageScreen::update()
{
    make_.set(capacity_, state_.capacity.empty() ? "Capacity unavailable" : state_.capacity);
}
