// The settings of the interface itself.

#pragma once

#include <array>
#include <string>
#include <utility>

// What the interface itself remembers between runs. Printer settings stay in the printer.
class SettingsStore {
public:
    // In seconds. 0 keeps the screen on.
    static constexpr std::array<int, 4> screen_timeouts{300, 900, 1800, 0};
    // In seconds. 0 leaves every page open.
    static constexpr std::array<int, 5> home_timeouts{120, 300, 600, 900, 0};

    // An empty path keeps everything in memory.
    explicit SettingsStore(std::string path);

    // Seconds until the display turns off. Every save function returns false if the file could not be written.
    int screen_timeout() const { return screen_timeout_; }
    bool save_screen_timeout(int seconds);
    // Seconds until a page that is not needed anymore makes way for Home.
    int home_timeout() const { return home_timeout_; }
    bool save_home_timeout(int seconds);
    // The display stays on during a job, whatever the timeout is.
    bool awake_while_printing() const { return awake_while_printing_; }
    bool save_awake_while_printing(bool on);

    // The language of the interface, such as "de-DE".
    const std::string& language() const { return language_; }
    bool save_language(const std::string& language);

    // Wi-Fi is started together with the interface.
    bool wifi_on() const { return wifi_on_; }
    bool save_wifi_on(bool on);
    // The radio forgets this at power off, so it is applied again at every start.
    bool wifi_compatible() const { return wifi_compatible_; }
    bool save_wifi_compatible(bool on);
    // Match the filaments of a file with the loaded ones by material and color.
    bool match_filament() const { return match_filament_; }
    bool save_match_filament(bool on);
    // The guide for a newly connected top cover was shown.
    bool cover_introduced() const { return cover_introduced_; }
    bool save_cover_introduced(bool on);
    // SSH was opened from this interface. The service does not start by itself.
    bool root_access() const { return root_access_; }
    bool save_root_access(bool on);

private:
    // Writes all the switches into one file.
    bool save_options();
    // Changes one switch, and takes that back if it could not be saved.
    bool save_option(bool& option, bool on);

    bool awake_while_printing_ = false;
    bool wifi_on_ = true;
    bool wifi_compatible_ = false;
    bool match_filament_ = true;
    bool cover_introduced_ = false;
    bool root_access_ = false;
    std::string path_;
    int screen_timeout_ = 900;
    int home_timeout_ = 0;
    std::string language_ = "en-GB";
};
