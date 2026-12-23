// A stand-in for wpa_supplicant. It takes the same options, answers the commands that the interface uses, and joins
// any network at once, with a few exceptions: the password "wrong-password" is refused, "Silent" never answers, and
// "Addressless" gives no address.

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>

namespace {
// A saved network and its settings, as they were sent.
using Network = std::map<std::string, std::string>;

// Where answers and events go.
struct Client {
    sockaddr_un address{};
    socklen_t size = 0;
};

std::string config;
std::string directory;
std::map<int, Network> networks;
int current = -1;
bool scanned = false;

// Reads the directory of the socket, and the networks in a simple format of our own.
void load()
{
    std::ifstream file(config);
    for (std::string line; std::getline(file, line);) {
        if (line.rfind("ctrl_interface=", 0) == 0) directory = line.substr(15);
        if (line.rfind("#network ", 0) != 0) continue;
        Network network;
        std::istringstream words(line.substr(9));
        for (std::string word; words >> word;) network[word.substr(0, word.find('='))] = word.substr(word.find('=') + 1);
        networks[static_cast<int>(networks.size())] = network;
    }
}

// Writes what load() reads.
void save()
{
    std::ofstream file(config);
    file << "ctrl_interface=" << directory << "\nupdate_config=1\n";
    for (const auto& [id, network] : networks) {
        file << "#network";
        for (const auto& [name, value] : network) file << " " << name << "=" << value;
        file << "\n";
    }
}

// The name of a network as text.
std::string title(const Network& network)
{
    const auto entry = network.find("ssid");
    std::string result;
    for (std::size_t index = 0; entry != network.end() && index + 1 < entry->second.size(); index += 2) {
        result += static_cast<char>(std::strtol(entry->second.substr(index, 2).c_str(), nullptr, 16));
    }
    return result;
}

// Joins the preferred network that is not switched off.
void choose()
{
    current = -1;
    std::string best;
    for (auto& [id, network] : networks) {
        if (network["disabled"] == "1" || title(network) == "Silent" || (current >= 0 && network["priority"] <= best)) continue;
        current = id;
        best = network["priority"];
    }
}

// Answers one command. An event is added to `events`.
std::string answer(const std::string& command, std::vector<std::string>& events)
{
    std::istringstream words(command);
    std::string verb, id, name, value;
    words >> verb >> id >> name;
    std::getline(words >> std::ws, value);
    const int number = std::atoi(id.c_str());
    const bool known = networks.count(number) != 0;
    if (verb == "PING") return "PONG\n";
    if (verb == "SCAN") {
        scanned = true;
        events.push_back("<3>CTRL-EVENT-SCAN-RESULTS ");
        return "OK\n";
    }
    if (verb == "SCAN_RESULTS") {
        return std::string("bssid / frequency / signal level / flags / ssid\n") + (!scanned ? "" :
               "00:00:00:00:00:01\t2412\t-70\t[WPA2-PSK-CCMP][ESS]\tWorkshop\n"
               "00:00:00:00:00:02\t5180\t-40\t[WPA2-PSK-CCMP][ESS]\tWorkshop\n"
               "00:00:00:00:00:03\t2412\t-50\t[ESS]\tCaf\\xc3\\xa9\n");
    }
    if (verb == "STATUS") {
        if (current < 0) return "wpa_state=DISCONNECTED\n";
        const auto ssid = title(networks[current]);
        return "id=" + std::to_string(current) + "\nssid=" + ssid + "\nwpa_state=COMPLETED\n" +
               (ssid == "Addressless" ? "" : "ip_address=192.0.2.7\n");
    }
    if (verb == "LIST_NETWORKS") {
        std::string result = "network id / ssid / bssid / flags\n";
        for (const auto& [key, network] : networks) result += std::to_string(key) + "\t" + title(network) + "\tany\t\n";
        return result;
    }
    if (verb == "ADD_NETWORK") {
        const int next = networks.empty() ? 0 : networks.rbegin()->first + 1;
        networks[next]["disabled"] = "1";
        return std::to_string(next) + "\n";
    }
    if (verb == "SET_NETWORK" && known) {
        networks[number][name] = value;
        return "OK\n";
    }
    if (verb == "GET_NETWORK" && known) {
        const auto entry = networks[number].find(name);
        return entry != networks[number].end() ? entry->second + "\n" : name == "key_mgmt" ? "WPA-PSK WPA-EAP\n" : "FAIL\n";
    }
    if (verb == "SELECT_NETWORK" && known) {
        for (auto& [key, network] : networks) network["disabled"] = key == number ? "0" : "1";
        if (networks[number]["psk"] == "\"wrong-password\"") {
            current = -1;
            events.push_back("<3>CTRL-EVENT-SSID-TEMP-DISABLED id=" + id + " ssid=\"x\" auth_failures=1 duration=10 reason=WRONG_KEY");
        } else {
            choose();
        }
        return "OK\n";
    }
    if (verb == "ENABLE_NETWORK") {
        for (auto& [key, network] : networks) network["disabled"] = "0";
        return "OK\n";
    }
    if (verb == "REMOVE_NETWORK" && known) {
        networks.erase(number);
        if (current == number) current = -1;
        return "OK\n";
    }
    if (verb == "RECONNECT") {
        if (current < 0) choose();
        return "OK\n";
    }
    if (verb == "DISCONNECT") {
        current = -1;
        return "OK\n";
    }
    if (verb == "SAVE_CONFIG") {
        save();
        return "OK\n";
    }
    return verb == "ATTACH" || verb == "TERMINATE" ? "OK\n" : "UNKNOWN COMMAND\n";
}

// Serves the socket until it is told to end, or for a minute, so that a failed test leaves nothing running.
int serve(const std::string& path)
{
    const int fd = socket(AF_UNIX, SOCK_DGRAM, 0);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::strncpy(address.sun_path, path.c_str(), sizeof address.sun_path - 1);
    std::filesystem::create_directories(directory);
    unlink(path.c_str());
    if (bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0) return 1;
    // Like the original, it goes to the background when it is ready.
    if (fork() != 0) _exit(0);
    alarm(60);
    std::vector<Client> watchers;
    while (true) {
        char buffer[4096];
        Client client;
        client.size = sizeof client.address;
        const auto size = recvfrom(fd, buffer, sizeof buffer, 0, reinterpret_cast<sockaddr*>(&client.address), &client.size);
        if (size < 0) continue;
        const std::string command(buffer, static_cast<std::size_t>(size));
        std::vector<std::string> events;
        const auto text = answer(command, events);
        sendto(fd, text.data(), text.size(), 0, reinterpret_cast<sockaddr*>(&client.address), client.size);
        if (command == "ATTACH") watchers.push_back(client);
        for (const auto& event : events) {
            for (const auto& watcher : watchers) {
                sendto(fd, event.data(), event.size(), MSG_DONTWAIT, reinterpret_cast<const sockaddr*>(&watcher.address), watcher.size);
            }
        }
        if (command == "TERMINATE") break;
    }
    unlink(path.c_str());
    return 0;
}
}

// Understands -B, -i and -c.
int main(int argc, char** argv)
{
    std::string interface;
    for (int index = 1; index + 1 < argc; ++index) {
        if (!std::strcmp(argv[index], "-i")) interface = argv[index + 1];
        if (!std::strcmp(argv[index], "-c")) config = argv[index + 1];
    }
    load();
    if (directory.empty() || interface.empty()) return 1;
    choose();
    return serve(directory + "/" + interface);
}
