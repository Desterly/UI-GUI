// Talks to wpa_supplicant, the Linux service that connects to Wi-Fi networks. It listens on a socket for commands in
// plain text and answers in plain text, which has stayed the same across its versions.

#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

// How a network is protected.
enum class WifiSecurity { open, wpa, sae, unsupported };

// A network that was found in a scan or saved earlier.
struct WifiNetwork {
    std::string ssid;
    WifiSecurity security = WifiSecurity::open;
    // In dBm, so closer to zero is stronger.
    int signal = 0;
};

// One connection to the service. Nothing here throws. A lost connection is opened again with the next command.
class SupplicantSocket {
public:
    explicit SupplicantSocket(std::string path) : path_(std::move(path)) {}
    ~SupplicantSocket() { close(); }
    SupplicantSocket(const SupplicantSocket&) = delete;
    SupplicantSocket& operator=(const SupplicantSocket&) = delete;

    // Sends a command and waits for the answer, without its last line break. Empty when the service does not answer.
    std::optional<std::string> ask(const std::string& command);
    // For commands that are answered with OK.
    bool tell(const std::string& command) { return ask(command) == "OK"; }
    // Asks for events too. Call it again from time to time, in case the service was restarted. A socket that receives
    // events should not be used for anything else.
    bool attach();
    // The events since the last call. Never waits.
    std::vector<std::string> events();
    void close();

private:
    bool open();

    const std::string path_;
    int fd_ = -1;
    bool attached_ = false;
};

namespace supplicant {
// Names are sent with special characters written as \n, \" or \xNN. This turns them back.
std::string unescape(const std::string& text);
// Reads the lines of "name=value" that describe the current connection.
std::map<std::string, std::string> read_status(const std::string& answer);
// The networks of a scan, the strongest first. A network with several access points is listed once.
std::vector<WifiNetwork> read_scan(const std::string& answer);
// The numbers and names of the saved networks.
std::vector<std::pair<int, std::string>> read_profiles(const std::string& answer);
// Rejects names and passwords that are too long or contain control characters.
bool is_plain(const std::string& text, std::size_t max);
}
