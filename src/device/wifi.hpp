// Wi-Fi: switching it on and off, looking for networks, and joining them.

#pragma once

#include "device/supplicant.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

// Everything a page needs to show. `revision` changes whenever something else does.
struct WifiStatus {
    // There is a Wi-Fi adapter.
    bool available = false;
    bool enabled = false;
    bool busy = false;
    std::string connected;
    // Maximum compatibility: slower, for access points that have trouble with this radio.
    std::optional<bool> compatible;
    std::string message;
    std::vector<WifiNetwork> networks;
    std::vector<WifiNetwork> saved;
    unsigned revision = 0;
};

// Controls Wi-Fi from a thread of its own, because some steps take seconds. The actions return false when they cannot
// be started. How they went shows in snapshot().
class Wifi {
public:
    // The programs and files that are used. The defaults are those of the printer.
    struct Options {
        std::string interface = "wlan0";
        // The saved networks.
        std::string config = "/home/lava/printer_data/gui/wpa_supplicant.conf";
        // The directory with the service's sockets. The file above names the same one.
        std::string sockets = "/var/run/wpa_supplicant";
        std::string supplicant = "wpa_supplicant";
        std::string ifconfig = "ifconfig";
        std::string dhcp = "dhcpcd";
        std::string compatibility_script = "/usr/bin/wifi-compatible.sh";
        // How long a new connection may stay without an address before the DHCP client is told.
        std::chrono::milliseconds address_limit = std::chrono::seconds(20);
    };

    // Starts the thread. It only watches until an action is called.
    Wifi() : Wifi(Options{}) {}
    explicit Wifi(Options options);
    // Always reports this, for pictures without a printer. No action can be started.
    explicit Wifi(WifiStatus sample) : status_(std::move(sample)) {}
    ~Wifi();
    WifiStatus snapshot();
    // Looks for networks nearby.
    bool scan();
    // Switches Wi-Fi on or off. It is not remembered here.
    bool enable(bool on);
    // Joins a network. `saved` uses the password that the printer already has.
    bool join(WifiNetwork network, std::string password, bool saved = false);
    // Removes a saved network.
    bool forget(WifiNetwork network);
    // Leaves the current network.
    bool disconnect();
    // Slower, but works with more routers. See WifiStatus::compatible.
    bool set_compatible(bool on);

private:
    // What the thread can be asked to do.
    enum class Task { scan, enable, disable, connect, saved, forget, disconnect, compatible, standard };
    // One piece of work for the thread.
    struct Job {
        Task task;
        WifiNetwork network{};
        std::string password;
    };
    bool queue(Job job);
    void work();

    const Options options_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::optional<Job> job_;
    WifiStatus status_;
    std::atomic<bool> stop_{false};
    std::thread worker_;
};
