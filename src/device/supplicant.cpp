// The socket of wpa_supplicant and the text that it sends.

#include "device/supplicant.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <poll.h>
#include <sstream>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {
// The service answers most commands at once, but saving waits for the storage.
constexpr int answer_timeout_ms = 5000;
// More than the longest answer that the service sends.
constexpr std::size_t answer_size = 16384;

// Splits a line at its tabs.
std::vector<std::string> columns(const std::string& line)
{
    std::vector<std::string> result(1);
    for (char c : line) {
        if (c == '\t') result.emplace_back();
        else result.back() += c;
    }
    return result;
}

// Reads the kind of protection from the flags of a scan result, such as "[WPA2-PSK-CCMP][ESS]".
WifiSecurity security(const std::string& flags)
{
    const auto has = [&flags](const char* name) { return flags.find(name) != std::string::npos; };
    if (has("EAP") || has("WEP") || has("OWE")) return WifiSecurity::unsupported;
    if (has("SAE")) return WifiSecurity::sae;
    if (has("WPA") || has("PSK")) return WifiSecurity::wpa;
    return WifiSecurity::open;
}
}

// The service answers to the address of the sender, so this end needs one too. Linux picks an unused one that leaves
// no file behind.
bool SupplicantSocket::open()
{
    close();
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path_.size() >= sizeof address.sun_path) return false;
    std::memcpy(address.sun_path, path_.data(), path_.size());
    fd_ = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd_ < 0) return false;
    const sa_family_t any = AF_UNIX;
    if (bind(fd_, reinterpret_cast<const sockaddr*>(&any), sizeof any) == 0 &&
        connect(fd_, reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0) return true;
    close();
    return false;
}

// Forgets the connection. The service notices by itself.
void SupplicantSocket::close()
{
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
    attached_ = false;
}

// A service that was restarted has a new socket, so a failed send is tried once more. After a missing answer the
// connection is dropped, because the answer could still arrive and be taken for the next one.
std::optional<std::string> SupplicantSocket::ask(const std::string& command)
{
    if (fd_ < 0 && !open()) return {};
    if (send(fd_, command.data(), command.size(), MSG_NOSIGNAL | MSG_DONTWAIT) < 0 &&
        (!open() || send(fd_, command.data(), command.size(), MSG_NOSIGNAL | MSG_DONTWAIT) < 0)) {
        close();
        return {};
    }
    pollfd waiting{fd_, POLLIN, 0};
    int ready = 0;
    do ready = poll(&waiting, 1, answer_timeout_ms);
    while (ready < 0 && errno == EINTR);
    std::string answer(answer_size, '\0');
    const auto size = ready > 0 ? recv(fd_, answer.data(), answer.size(), MSG_DONTWAIT) : -1;
    if (size < 0) {
        close();
        return {};
    }
    answer.resize(static_cast<std::size_t>(size));
    if (!answer.empty() && answer.back() == '\n') answer.pop_back();
    return answer;
}

// Reading does not show that the service has ended, but sending does. A new one has to be asked again. The answer to
// PING turns up among the events, where nobody looks for it.
bool SupplicantSocket::attach()
{
    if (attached_ && send(fd_, "PING", 4, MSG_NOSIGNAL | MSG_DONTWAIT) < 0 && errno != EAGAIN) close();
    if (!attached_) attached_ = tell("ATTACH");
    return attached_;
}

// Every event starts with a level, such as "<3>", which is dropped.
std::vector<std::string> SupplicantSocket::events()
{
    std::vector<std::string> result;
    std::string event(answer_size, '\0');
    while (fd_ >= 0) {
        const auto size = recv(fd_, event.data(), event.size(), MSG_DONTWAIT);
        if (size <= 0) break;
        std::string text(event.data(), static_cast<std::size_t>(size));
        const auto end = text.front() == '<' ? text.find('>') : std::string::npos;
        result.push_back(end == std::string::npos ? std::move(text) : text.substr(end + 1));
    }
    return result;
}

// The reverse of what the service does to names before it prints them.
std::string supplicant::unescape(const std::string& text)
{
    std::string result;
    for (std::size_t index = 0; index < text.size(); ++index) {
        if (text[index] != '\\' || index + 1 == text.size()) {
            result += text[index];
            continue;
        }
        const char code = text[++index];
        if (code == 'x' && index + 2 < text.size() && std::isxdigit(static_cast<unsigned char>(text[index + 1])) &&
            std::isxdigit(static_cast<unsigned char>(text[index + 2]))) {
            result += static_cast<char>(std::strtol(text.substr(index + 1, 2).c_str(), nullptr, 16));
            index += 2;
        } else {
            result += code == 'n' ? '\n' : code == 'r' ? '\r' : code == 't' ? '\t' : code == 'e' ? '\033' : code;
        }
    }
    return result;
}

// Lines without "=" are skipped.
std::map<std::string, std::string> supplicant::read_status(const std::string& answer)
{
    std::map<std::string, std::string> result;
    std::istringstream lines(answer);
    for (std::string line; std::getline(lines, line);) {
        const auto split = line.find('=');
        if (split != std::string::npos) result[line.substr(0, split)] = line.substr(split + 1);
    }
    return result;
}

// Columns: address, frequency, signal, flags and name. Hidden networks have no name and are left out.
std::vector<WifiNetwork> supplicant::read_scan(const std::string& answer)
{
    std::vector<WifiNetwork> result;
    std::istringstream lines(answer);
    std::string line;
    std::getline(lines, line);
    while (std::getline(lines, line)) {
        const auto column = columns(line);
        if (column.size() < 5) continue;
        WifiNetwork network{unescape(column[4]), security(column[3]), std::atoi(column[2].c_str())};
        if (network.ssid.empty() || !is_plain(network.ssid, 32)) continue;
        const auto known = std::find_if(result.begin(), result.end(), [&network](const auto& other) {
            return other.ssid == network.ssid && other.security == network.security;
        });
        if (known == result.end()) result.push_back(std::move(network));
        else known->signal = std::max(known->signal, network.signal);
    }
    std::stable_sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.signal > b.signal; });
    return result;
}

// Columns: number, name, address and flags.
std::vector<std::pair<int, std::string>> supplicant::read_profiles(const std::string& answer)
{
    std::vector<std::pair<int, std::string>> result;
    std::istringstream lines(answer);
    std::string line;
    std::getline(lines, line);
    while (std::getline(lines, line)) {
        const auto column = columns(line);
        if (column.size() >= 2) result.emplace_back(std::atoi(column[0].c_str()), unescape(column[1]));
    }
    return result;
}

// Letters outside ASCII are fine.
bool supplicant::is_plain(const std::string& text, std::size_t max)
{
    return text.size() <= max && std::none_of(text.begin(), text.end(), [](unsigned char c) { return c < 32 || c == 127; });
}
