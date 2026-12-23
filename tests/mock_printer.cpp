// A stand-in for the printer: a Moonraker socket that the tests control.

#include "mock_printer.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <stdexcept>
#include <thread>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {
// An idle printer with four loaded toolheads. This is the answer to the first subscription.
constexpr const char* initial_status = R"({
  "print_stats": {"state": "standby", "filename": ""},
  "machine_state_manager": {"main_state": 0, "action_code": 0},
  "toolhead": {"position": [100, 100, 50, 0], "homed_axes": "xyz", "extruder": "extruder",
               "axis_minimum": [0, 0, 0, 0], "axis_maximum": [270, 270, 270, 0]},
  "extruder": {"temperature": 25, "target": 0, "can_extrude": false, "nozzle_diameter": 0.4},
  "heater_bed": {"temperature": 24.6, "target": 0},
  "filament_feed left": {"extruder0": {"module_exist": true, "disable_auto": false},
                         "extruder1": {"module_exist": true, "disable_auto": false}},
  "print_task_config": {"filament_type": ["PLA", "PETG", "PA-CF", "PLA"],
                        "filament_vendor": ["PolyTerra", "Generic", "Bambu", "Snapmaker"],
                        "filament_sub_type": ["Matte", "PETG", "NONE", "Silk"],
                        "filament_official": [false, false, false, true],
                        "filament_color_rgba": ["112233FF", "F5F4EBFF", "111111FF", "111111FF"],
                        "filament_exist": [true, true, true, true]},
  "led cavity_led": {"color_data": [[0, 0, 0, 1]]}
})";
}

// Opens a socket with a name of its own, and prepares the answers that every test needs.
MockPrinter::MockPrinter()
{
    static int serial = 0;
    path_ = "/tmp/u1-gui-test-" + std::to_string(getpid()) + "-" + std::to_string(++serial) + ".sock";
    unlink(path_.c_str());
    listener_ = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::strcpy(address.sun_path, path_.c_str());
    if (bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof address) || listen(listener_, 4)) {
        throw std::runtime_error("Could not open " + path_);
    }
    answer("server.info", R"({"klippy_state": "ready"})");
    answer("printer.objects.subscribe", std::string("{\"status\": ") + initial_status + "}");
    answer("server.files.list", R"([{"path": "a.gcode", "size": 10}, {"path": "b.gcode", "size": 20}])");
    answer("server.files.metadata", R"({"slicer": "Orca", "filament_used_mm": [100, 200]})");
    answer("server.files.roots", R"([{"name": "gcodes", "path": "/tmp/u1-gui-test-gcodes"}])");
}

// Removes the socket.
MockPrinter::~MockPrinter()
{
    drop_connection();
    close(listener_);
    unlink(path_.c_str());
}

// Requests that were not answered are lost, as with a real printer.
void MockPrinter::drop_connection()
{
    if (client_ >= 0) close(client_);
    client_ = -1;
    incoming_.clear();
    outgoing_.clear();
    waiting.clear();
}

// Messages end with an ETX character.
void MockPrinter::send(const std::string& frame) { outgoing_ += frame + '\x03'; }

// Fails the test when there is nothing to answer.
void MockPrinter::reply(const std::string& result)
{
    if (waiting.empty()) throw std::runtime_error("No request is waiting for a reply");
    const auto id = std::to_string(waiting.front().id);
    waiting.erase(waiting.begin());
    send("{\"jsonrpc\": \"2.0\", \"id\": " + id + ", \"result\": " + result + "}");
}

// The same, with an error.
void MockPrinter::fail(const std::string& message)
{
    if (waiting.empty()) throw std::runtime_error("No request is waiting for a reply");
    auto* error = json::object("id", static_cast<int>(waiting.front().id), "error", json::object("code", 400, "message", message));
    waiting.erase(waiting.begin());
    send(json_object_to_json_string(error));
    json_object_put(error);
}

// The number after the values is Klipper's clock, which nobody looks at.
void MockPrinter::status(const std::string& json) { notify("notify_status_update", "[" + json + ", 1.0]"); }

// `params` is a JSON array.
void MockPrinter::notify(const std::string& method, const std::string& params)
{
    send("{\"jsonrpc\": \"2.0\", \"method\": \"" + method + "\", \"params\": " + params + "}");
}

// Over the whole test, mark() makes no difference.
std::size_t MockPrinter::count(const std::string& method) const
{
    return std::count_if(requests.begin(), requests.end(), [&](const Request& request) { return request.method == method; });
}

// Requests without G-code are left out.
std::vector<std::string> MockPrinter::scripts() const
{
    std::vector<std::string> result;
    for (std::size_t index = mark_; index < requests.size(); ++index) {
        if (!requests[index].script.empty()) result.push_back(requests[index].script);
    }
    return result;
}

// Records the request and answers it, unless its method is held.
void MockPrinter::receive(const std::string& frame)
{
    const auto parsed = json::parse(frame);
    auto* params = json::get(parsed.get(), "params");
    Request request{json_object_get_int64(json::get(parsed.get(), "id")), json::text(json::get(parsed.get(), "method")),
                    params ? json_object_to_json_string_ext(params, JSON_C_TO_STRING_PLAIN) : "",
                    json::text(json::get(params, "script"))};
    requests.push_back(request);
    waiting.push_back(request);
    if (held_.count(request.method)) return;
    std::rotate(waiting.begin(), waiting.end() - 1, waiting.end());
    if (const auto refusal = refusals_.find(request.method); refusal != refusals_.end()) {
        const auto message = refusal->second;
        refusals_.erase(refusal);
        fail(message);
        return;
    }
    const auto known = answers_.find(request.method);
    reply(known == answers_.end() ? "{\"state\": \"success\"}" : known->second);
}

// Accepts a connection, reads everything that has arrived, and sends what is ready.
void MockPrinter::pump()
{
    if (client_ < 0) {
        client_ = accept4(listener_, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (client_ < 0) return;
        ++connections;
    }
    char buffer[65536];
    for (ssize_t bytes; (bytes = recv(client_, buffer, sizeof buffer, 0)) != -1;) {
        if (bytes == 0) {
            drop_connection();
            return;
        }
        incoming_.append(buffer, static_cast<std::size_t>(bytes));
    }
    for (std::size_t end; (end = incoming_.find('\x03')) != std::string::npos;) {
        const auto frame = incoming_.substr(0, end);
        incoming_.erase(0, end + 1);
        receive(frame);
    }
    while (!outgoing_.empty()) {
        const auto bytes = ::send(client_, outgoing_.data(), outgoing_.size(), MSG_NOSIGNAL);
        if (bytes <= 0) break;
        outgoing_.erase(0, static_cast<std::size_t>(bytes));
    }
}

// Gives up after the time limit, so that a broken test cannot hang.
bool run_until(MockPrinter& mock, Moonraker& printer, const std::function<bool()>& done, double seconds,
               const std::function<void()>& each)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    while (std::chrono::steady_clock::now() < end) {
        printer.poll();
        mock.pump();
        if (each) each();
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

// Lets both sides run without waiting for anything in particular.
void run_for(MockPrinter& mock, Moonraker& printer, double seconds, const std::function<void()>& each)
{
    run_until(mock, printer, [] { return false; }, seconds, each);
}
