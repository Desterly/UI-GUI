// The thread that controls Wi-Fi. wpa_supplicant does the work, and the printer's DHCP client gets the address.

#include "device/wifi.hpp"

#include "util/process.hpp"

#include <algorithm>
#include <cctype>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <unistd.h>
#include <utility>

namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;

// Two digits for every byte. The service takes a name in this form whatever characters it has.
std::string hex(const std::string& text)
{
    std::string result;
    for (unsigned char c : text) {
        char digits[3];
        std::snprintf(digits, sizeof digits, "%02x", c);
        result += digits;
    }
    return result;
}

// A key of 64 hexadecimal digits instead of a password.
bool is_key(const std::string& password)
{
    return password.size() == 64 && std::all_of(password.begin(), password.end(), [](unsigned char c) { return std::isxdigit(c); });
}

// Runs the script that changes how the radio works, and returns the first line that it prints. The setting lives in
// the radio itself.
std::string run_script(const std::string& script, const char* arguments)
{
    if (access(script.c_str(), X_OK) != 0) return {};
    FILE* output = popen((script + " " + arguments + " 2>/dev/null").c_str(), "re");
    if (!output) return {};
    char line[64] = "";
    if (!fgets(line, sizeof line, output)) line[0] = 0;
    while (fgetc(output) != EOF) {}
    pclose(output);
    return line;
}

// Asks the radio for its compatibility mode. Empty when it does not answer.
std::optional<bool> read_compatibility(const std::string& script)
{
    const auto answer = run_script(script, "get");
    if (answer.rfind("Enabled", 0) == 0) return true;
    if (answer.rfind("Disabled", 0) == 0) return false;
    return {};
}

// The steps that work() is made of. Each one ends within seconds.
class Radio {
public:
    // A saved network, with the number that the service gave it.
    struct Profile {
        int id;
        WifiNetwork network;
    };

    // One connection for commands, and one for events.
    SupplicantSocket control;
    SupplicantSocket monitor;

    Radio(const Wifi::Options& options, const std::atomic<bool>& stop)
        : control(options.sockets + "/" + options.interface), monitor(options.sockets + "/" + options.interface),
          options_(options), stop_(stop)
    {}

    // There is an adapter. It can appear some time after the start.
    bool present() const { return access(("/sys/class/net/" + options_.interface).c_str(), F_OK) == 0; }
    bool power_on();
    bool power_off();
    std::vector<Profile> profiles();
    int find(const WifiNetwork& network);
    int add(const WifiNetwork& network, const std::string& password);
    bool keep(int id, const WifiNetwork& network, bool added);
    void give_up(int id, bool added);
    // Asks the DHCP client for an address. This also starts it if it does not run.
    void renew_address() { run_program({options_.dhcp, "-n", options_.interface}, 10s, stop_); }

private:
    bool prepare_config() const;
    pid_t running(bool* ours) const;
    bool end_supplicant();

    const Wifi::Options& options_;
    const std::atomic<bool>& stop_;
};

// Makes sure that there is a file for the saved networks, readable only by its owner.
bool Radio::prepare_config() const
{
    if (access(options_.config.c_str(), F_OK) == 0) return true;
    std::error_code ignored;
    fs::create_directories(fs::path(options_.config).parent_path(), ignored);
    const auto content = "ctrl_interface=" + options_.sockets + "\nap_scan=1\nupdate_config=1\n";
    const int file = open(options_.config.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, S_IRUSR | S_IWUSR);
    if (file < 0) return false;
    const bool written = write(file, content.data(), content.size()) == static_cast<ssize_t>(content.size());
    return close(file) == 0 && written;
}

// The process of the service, or 0. `ours` tells whether it uses our file. The printer starts one without any
// networks while it boots.
pid_t Radio::running(bool* ours) const
{
    const auto name = fs::path(options_.supplicant).filename();
    std::error_code error;
    for (fs::directory_iterator entry("/proc", error), end; !error && entry != end; entry.increment(error)) {
        const auto pid = std::atoi(entry->path().filename().c_str());
        if (pid <= 0) continue;
        std::ifstream file(entry->path() / "cmdline");
        std::vector<std::string> arguments;
        for (std::string argument; std::getline(file, argument, '\0');) arguments.push_back(argument);
        if (arguments.empty() || fs::path(arguments.front()).filename() != name) continue;
        *ours = false;
        for (std::size_t index = 0; index < arguments.size(); ++index) {
            if (arguments[index].rfind("-c", 0) != 0) continue;
            const auto path = arguments[index].size() > 2 ? arguments[index].substr(2) : index + 1 < arguments.size() ? arguments[index + 1] : "";
            std::error_code ignored;
            *ours = fs::equivalent(path, options_.config, ignored);
        }
        return pid;
    }
    return 0;
}

// Asks the service to end, and insists when it does not.
bool Radio::end_supplicant()
{
    control.tell("TERMINATE");
    control.close();
    monitor.close();
    bool ours = false;
    for (int turn = 0; turn < 40; ++turn) {
        const auto pid = running(&ours);
        if (!pid) return true;
        if (turn == 20) kill(pid, SIGTERM);
        if (turn == 30) kill(pid, SIGKILL);
        std::this_thread::sleep_for(100ms);
    }
    return false;
}

// Leaves a service alone that already uses our file, so that a restart of this program does not interrupt Wi-Fi.
bool Radio::power_on()
{
    if (!prepare_config()) return false;
    bool ours = false;
    if (running(&ours)) {
        if (ours && control.ask("PING") == "PONG") return true;
        if (!end_supplicant()) return false;
    }
    if (run_program({options_.ifconfig, options_.interface, "up"}, 5s, stop_) != 0) return false;
    if (run_program({options_.supplicant, "-B", "-i", options_.interface, "-c", options_.config}, 10s, stop_) != 0) return false;
    for (int turn = 0; turn < 30 && !stop_; ++turn) {
        if (control.ask("PING") == "PONG") return true;
        std::this_thread::sleep_for(100ms);
    }
    return false;
}

// Without the service and with the adapter down, nothing connects again by itself.
bool Radio::power_off()
{
    return end_supplicant() && run_program({options_.ifconfig, options_.interface, "down"}, 5s, stop_) == 0;
}

// The list has no protection in it, so that is asked for each network.
std::vector<Radio::Profile> Radio::profiles()
{
    std::vector<Profile> result;
    const auto answer = control.ask("LIST_NETWORKS");
    if (!answer) return result;
    for (auto& [id, ssid] : supplicant::read_profiles(*answer)) {
        if (ssid.empty() || !supplicant::is_plain(ssid, 32)) continue;
        const auto value = [&, id = id](const char* name) {
            return control.ask("GET_NETWORK " + std::to_string(id) + " " + name).value_or("FAIL");
        };
        const auto method = value("key_mgmt");
        const auto has = [&method](const char* name) { return method.find(name) != std::string::npos; };
        auto security = WifiSecurity::unsupported;
        // A network that was saved without a method lists the default ones, which include a password.
        if (has("PSK")) security = WifiSecurity::wpa;
        else if (has("SAE")) security = WifiSecurity::sae;
        else if (method == "NONE" && value("wep_key0") == "FAIL") security = WifiSecurity::open;
        result.push_back({id, {std::move(ssid), security}});
    }
    return result;
}

// The number of a saved network, or -1.
int Radio::find(const WifiNetwork& network)
{
    for (const auto& profile : profiles()) {
        if (profile.network.ssid == network.ssid && profile.network.security == network.security) return profile.id;
    }
    return -1;
}

// Adds a network without saving it, and returns its number, or -1. Hidden networks need scan_ssid, and it does no harm
// with others.
int Radio::add(const WifiNetwork& network, const std::string& password)
{
    const auto answer = control.ask("ADD_NETWORK").value_or("FAIL");
    if (answer.empty() || !std::isdigit(static_cast<unsigned char>(answer.front()))) return -1;
    const int id = std::atoi(answer.c_str());
    const auto set = [&](const char* name, const std::string& value) {
        auto command = "SET_NETWORK " + answer + " " + name + " " + value;
        const bool accepted = control.tell(command);
        // It can contain the password.
        explicit_bzero(command.data(), command.size());
        return accepted;
    };
    auto secret = is_key(password) ? password : '"' + password + '"';
    const bool ready = set("ssid", hex(network.ssid)) && set("scan_ssid", "1") &&
        (network.security == WifiSecurity::open ? set("key_mgmt", "NONE") :
         network.security == WifiSecurity::wpa ? set("psk", secret) :
         set("key_mgmt", "SAE") && set("ieee80211w", "2") && set("psk", secret));
    explicit_bzero(secret.data(), secret.size());
    if (ready) return id;
    control.tell("REMOVE_NETWORK " + answer);
    return -1;
}

// Saves the network that was just joined. It replaces an older entry for the same one, and is preferred from now on.
// The others stay available for when it is out of reach.
bool Radio::keep(int id, const WifiNetwork& network, bool added)
{
    for (const auto& profile : profiles()) {
        const auto number = std::to_string(profile.id);
        if (added && profile.id != id && profile.network.ssid == network.ssid && profile.network.security == network.security) {
            control.tell("REMOVE_NETWORK " + number);
        } else {
            control.tell("SET_NETWORK " + number + " priority " + (profile.id == id ? "1" : "0"));
        }
    }
    control.tell("ENABLE_NETWORK all");
    return control.tell("SAVE_CONFIG");
}

// Goes back to the networks that worked before.
void Radio::give_up(int id, bool added)
{
    if (added) control.tell("REMOVE_NETWORK " + std::to_string(id));
    control.tell("ENABLE_NETWORK all");
    control.tell("RECONNECT");
}
}

// Starts the thread.
Wifi::Wifi(Options options) : options_(std::move(options)), worker_([this] { work(); }) {}

// Ends the thread. It finishes the step that it is in.
Wifi::~Wifi()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
    }
    wake_.notify_one();
    if (worker_.joinable()) worker_.join();
}

// Copies the status under the lock.
WifiStatus Wifi::snapshot()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}

// Hands one job to the thread. Only one can wait, and only disconnecting or switching off may interrupt another.
bool Wifi::queue(Job job)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!worker_.joinable() || !status_.available || job_ || (status_.busy && job.task != Task::disconnect && job.task != Task::disable)) return false;
    job_ = std::move(job);
    status_.busy = true;
    status_.message = "Working...";
    ++status_.revision;
    wake_.notify_one();
    return true;
}

// Queues a scan.
bool Wifi::scan() { return queue({Task::scan, {}, {}}); }
// Queues switching Wi-Fi.
bool Wifi::enable(bool on) { return queue({on ? Task::enable : Task::disable, {}, {}}); }
// Queues a change of the compatibility mode.
bool Wifi::set_compatible(bool on) { return queue({on ? Task::compatible : Task::standard, {}, {}}); }
// Queues leaving the network.
bool Wifi::disconnect() { return queue({Task::disconnect, {}, {}}); }

// Checks the name and the password before anything is sent, so that a typing error is noticed at once.
bool Wifi::join(WifiNetwork network, std::string password, bool saved)
{
    if (network.ssid.empty() || !supplicant::is_plain(network.ssid, 32) || network.security == WifiSecurity::unsupported) return false;
    if (network.security == WifiSecurity::open) password.clear();
    else if (!saved) {
        const bool key = network.security == WifiSecurity::wpa && is_key(password);
        if (!key && (password.size() < 8 || !supplicant::is_plain(password, 63))) return false;
    }
    return queue({saved ? Task::saved : Task::connect, std::move(network), std::move(password)});
}

// Queues removing a saved network.
bool Wifi::forget(WifiNetwork network)
{
    return supplicant::is_plain(network.ssid, 32) && !network.ssid.empty() && queue({Task::forget, std::move(network), {}});
}

// The body of the thread. Does the job that waits, follows a scan and an attempt to join, and looks at the connection
// every few seconds, or more often while joining.
void Wifi::work()
{
    // A network that is being joined. `added` when it was not saved before.
    struct Attempt {
        int id;
        WifiNetwork network;
        bool added;
        Clock::time_point deadline;
    };
    Radio radio(options_, stop_);
    std::optional<Attempt> attempt;
    std::optional<Clock::time_point> scan_deadline;
    // Since when the printer is in a network without an address.
    std::optional<Clock::time_point> addressless;
    bool address_asked = false;
    bool read_profiles = true;
    auto poll_at = Clock::time_point{};
    const auto publish = [this](auto apply) {
        std::lock_guard<std::mutex> lock(mutex_);
        apply(status_);
        ++status_.revision;
    };
    const auto give_up = [&](const char* message) {
        radio.give_up(attempt->id, attempt->added);
        attempt.reset();
        publish([&](auto& s) { s.busy = scan_deadline.has_value(); s.message = message; });
    };

    while (!radio.present()) {
        publish([](auto& s) { s.message = "Wi-Fi service unavailable"; });
        std::unique_lock<std::mutex> lock(mutex_);
        if (wake_.wait_for(lock, 2s, [&] { return stop_.load(); })) return;
    }
    const auto compatible = read_compatibility(options_.compatibility_script);
    publish([&](auto& s) { s.compatible = compatible; s.available = true; s.message.clear(); });

    while (true) {
        std::optional<Job> job;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_.wait_for(lock, 150ms, [&] { return stop_ || job_.has_value(); });
            if (stop_) return;
            job.swap(job_);
        }
        if (job) {
            const auto& network = job->network;
            const bool answers = radio.control.ask("PING") == "PONG";
            bool done = false;
            const auto start_scan = [&] {
                const auto answer = radio.control.ask("SCAN");
                // One that is already under way is as good.
                if (answer != "OK" && answer != "FAIL-BUSY") return false;
                scan_deadline = Clock::now() + 12s;
                return true;
            };
            const auto start_joining = [&](int id, bool added) {
                if (id < 0) return false;
                // Left over from an earlier attempt.
                radio.monitor.events();
                attempt = Attempt{id, network, added, Clock::now() + 30s};
                return radio.control.tell("SELECT_NETWORK " + std::to_string(id));
            };
            radio.monitor.attach();
            switch (job->task) {
            case Task::scan:
                done = answers && start_scan();
                break;
            case Task::enable:
                done = radio.power_on();
                radio.monitor.attach();
                // Networks are looked for right away, but Wi-Fi is on even if that does not work.
                if (done) start_scan();
                read_profiles = true;
                break;
            case Task::disable:
                if (attempt && attempt->added) radio.control.tell("REMOVE_NETWORK " + std::to_string(attempt->id));
                attempt.reset();
                scan_deadline.reset();
                done = radio.power_off();
                if (done) publish([](auto& s) { s.enabled = false; s.connected.clear(); s.networks.clear(); });
                break;
            case Task::connect:
                done = answers && start_joining(radio.add(network, job->password), true);
                explicit_bzero(job->password.data(), job->password.size());
                break;
            case Task::saved:
                done = answers && start_joining(radio.find(network), false);
                break;
            case Task::forget: {
                const int id = answers ? radio.find(network) : -1;
                done = id >= 0 && radio.control.tell("REMOVE_NETWORK " + std::to_string(id)) && radio.control.tell("SAVE_CONFIG");
                read_profiles = true;
                break;
            }
            case Task::compatible:
            case Task::standard: {
                const bool on = job->task == Task::compatible;
                run_script(options_.compatibility_script, on ? "set enable" : "set disable");
                const auto now_set = read_compatibility(options_.compatibility_script);
                publish([&](auto& s) { s.compatible = now_set; });
                done = now_set == on;
                break;
            }
            case Task::disconnect:
                if (attempt) radio.give_up(attempt->id, attempt->added);
                attempt.reset();
                done = answers && radio.control.tell("DISCONNECT");
                break;
            }
            if (!done && attempt) {
                radio.give_up(attempt->id, attempt->added);
                attempt.reset();
            }
            const bool needs_service = job->task != Task::enable && job->task != Task::disable &&
                                       job->task != Task::compatible && job->task != Task::standard;
            publish([&](auto& s) {
                s.busy = scan_deadline || attempt;
                s.message = !done ? (needs_service && !answers ? "Wi-Fi is off" : "Wi-Fi operation failed") :
                            attempt ? "Connecting..." : s.busy ? "Scanning..." : "";
            });
            poll_at = {};
        }

        bool scanned = false;
        for (const auto& event : radio.monitor.events()) {
            if (event.rfind("CTRL-EVENT-SCAN-RESULTS", 0) == 0) scanned = true;
            if (attempt && event.find("reason=WRONG_KEY") != std::string::npos &&
                event.find(" id=" + std::to_string(attempt->id) + " ") != std::string::npos) give_up("Wrong password, please try again");
        }
        const auto now = Clock::now();
        if (scan_deadline && (scanned || now >= *scan_deadline)) {
            scan_deadline.reset();
            auto networks = supplicant::read_scan(radio.control.ask("SCAN_RESULTS").value_or(""));
            publish([&](auto& s) {
                s.networks = std::move(networks);
                s.busy = attempt.has_value();
                if (!attempt) s.message = s.networks.empty() ? "No networks found" : "";
            });
        }
        if (now >= poll_at) {
            const auto answer = radio.control.ask("STATUS");
            const auto status = supplicant::read_status(answer.value_or(""));
            const auto value = [&status](const char* name) {
                const auto entry = status.find(name);
                return entry == status.end() ? std::string{} : entry->second;
            };
            radio.monitor.attach();
            const bool joined = value("wpa_state") == "COMPLETED";
            const auto ssid = joined ? supplicant::unescape(value("ssid")) : std::string{};
            const bool finished = attempt && joined && value("id") == std::to_string(attempt->id);
            const char* result = "Connected";
            if (finished) {
                if (!radio.keep(attempt->id, attempt->network, attempt->added)) result = "Connected, but the network could not be saved";
                attempt.reset();
                read_profiles = true;
            }
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (status_.enabled != answer.has_value() || status_.connected != ssid || finished) {
                    if (!status_.enabled && answer) read_profiles = true;
                    status_.enabled = answer.has_value();
                    status_.connected = ssid;
                    if (finished) {
                        status_.busy = scan_deadline.has_value();
                        status_.message = result;
                    }
                    ++status_.revision;
                }
            }
            // The DHCP client notices a new connection by itself. This is for when it does not.
            if (!joined || !value("ip_address").empty()) {
                addressless.reset();
                address_asked = false;
            } else if (!addressless) {
                addressless = now;
            } else if (!address_asked && now >= *addressless + options_.address_limit) {
                address_asked = true;
                radio.renew_address();
            }
            poll_at = now + (attempt ? 500ms : 2000ms);
            if (read_profiles && answer) {
                read_profiles = false;
                std::vector<WifiNetwork> saved;
                for (auto& profile : radio.profiles()) {
                    if (attempt && attempt->added && profile.id == attempt->id) continue;
                    saved.push_back(std::move(profile.network));
                }
                publish([&](auto& s) { s.saved = std::move(saved); });
            }
        }
        if (attempt && now >= attempt->deadline) give_up("Connection did not complete. Check the network and password.");
    }
}
