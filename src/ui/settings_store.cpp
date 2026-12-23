// Keeps the settings of the interface in three small text files next to each other.

#include "ui/settings_store.hpp"

#include "util/file.hpp"

#include <algorithm>
#include <fstream>

// Reads whatever is there. Missing files and values that make no sense leave the defaults.
SettingsStore::SettingsStore(std::string path) : path_(std::move(path))
{
    if (path_.empty()) return;
    std::ifstream timeout(path_);
    int seconds = 0;
    if (timeout >> seconds &&
        std::find(screen_timeouts.begin(), screen_timeouts.end(), seconds) != screen_timeouts.end()) screen_timeout_ = seconds;

    std::ifstream options(path_ + ".options");
    std::string name;
    for (bool on = false; options >> name >> on;) {
        if (name == "awake_while_printing") awake_while_printing_ = on;
        if (name == "wifi_on") wifi_on_ = on;
        if (name == "wifi_compatible") wifi_compatible_ = on;
        if (name == "match_filament") match_filament_ = on;
        if (name == "cover_introduced") cover_introduced_ = on;
        if (name == "root_access") root_access_ = on;
    }

    std::ifstream language(path_ + ".language");
    if (language >> name) language_ = name;
}

// The timeout has a file of its own.
bool SettingsStore::save_screen_timeout(int seconds)
{
    if (!path_.empty() && !write_atomically(path_, std::to_string(seconds) + "\n")) return false;
    screen_timeout_ = seconds;
    return true;
}

// The language has a file of its own too.
bool SettingsStore::save_language(const std::string& language)
{
    if (!path_.empty() && !write_atomically(path_ + ".language", language + "\n")) return false;
    language_ = language;
    return true;
}

// One name and value per line, so that new switches can be added without breaking old files.
bool SettingsStore::save_options()
{
    if (path_.empty()) return true;
    std::string content;
    const std::pair<const char*, bool> options[]{{"awake_while_printing", awake_while_printing_},
                                                 {"wifi_on", wifi_on_}, {"wifi_compatible", wifi_compatible_},
                                                 {"match_filament", match_filament_},
                                                 {"cover_introduced", cover_introduced_}, {"root_access", root_access_}};
    for (const auto& [name, on] : options) content += std::string(name) + (on ? " 1\n" : " 0\n");
    return write_atomically(path_ + ".options", content);
}

// Used by all the functions below.
bool SettingsStore::save_option(bool& option, bool on)
{
    const bool before = std::exchange(option, on);
    if (save_options()) return true;
    option = before;
    return false;
}

// Saves whether the display stays on during a job.
bool SettingsStore::save_awake_while_printing(bool on) { return save_option(awake_while_printing_, on); }
// Saves whether Wi-Fi is started with the interface.
bool SettingsStore::save_wifi_on(bool on) { return save_option(wifi_on_, on); }
// Saves the radio's compatibility mode.
bool SettingsStore::save_wifi_compatible(bool on) { return save_option(wifi_compatible_, on); }
// Saves whether filaments are matched by themselves.
bool SettingsStore::save_match_filament(bool on) { return save_option(match_filament_, on); }
// Saves whether SSH is started with the interface.
bool SettingsStore::save_root_access(bool on) { return save_option(root_access_, on); }

// Saves that the top cover's guide was shown.
bool SettingsStore::save_cover_introduced(bool on) { return save_option(cover_introduced_, on); }
