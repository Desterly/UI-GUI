// A stand-in for the printer: a Moonraker socket that the tests control.

#pragma once

#include "printer/moonraker.hpp"
#include "util/json.hpp"

#include <functional>
#include <map>
#include <string>
#include <vector>

// A Moonraker socket that is driven by the test, in the same thread as the client.
//
// Requests are answered at once unless their method is held. A held request waits for reply() or
// fail(), which is how the tests stand in for homing, heating and other slow work.
class MockPrinter {
public:
    // A request that has arrived.
    struct Request {
        long long id;
        std::string method;
        std::string params;
        // The G-code of printer.gcode.script, or empty.
        std::string script;
    };

    MockPrinter();
    ~MockPrinter();
    const std::string& path() const { return path_; }

    void hold(const std::string& method) { held_[method] = true; }
    // Answers this method at once again.
    void release(const std::string& method) { held_.erase(method); }
    // The JSON result for a method.
    void answer(const std::string& method, const std::string& result) { answers_[method] = result; }
    // Fails the next request for this method.
    void refuse_once(const std::string& method, const std::string& message) { refusals_[method] = message; }

    void reply(const std::string& result = "\"ok\"");  // To the oldest held request.
    // Answers the oldest held request with an error.
    void fail(const std::string& message);
    void status(const std::string& json);              // notify_status_update
    // Sends any other event.
    void notify(const std::string& method, const std::string& params = "[]");
    // Closes the socket from the printer's side.
    void drop_connection();

    // Reads and answers requests. Call it in turn with Moonraker::poll().
    void pump();
    // Every request so far, and those that wait for an answer.
    std::vector<Request> requests;
    std::vector<Request> waiting;
    // How often a client has connected.
    int connections = 0;
    // How often a method was requested.
    std::size_t count(const std::string& method) const;
    // Every script so far, without the ones before mark().
    std::vector<std::string> scripts() const;
    void mark() { mark_ = requests.size(); }

private:
    void receive(const std::string& frame);
    void send(const std::string& frame);

    std::string path_;
    int listener_ = -1;
    int client_ = -1;
    std::string incoming_;
    std::string outgoing_;
    std::size_t mark_ = 0;
    std::map<std::string, bool> held_;
    std::map<std::string, std::string> answers_;
    std::map<std::string, std::string> refusals_;
};

// Runs both ends until `done`, for at most `seconds`. Returns whether it became true.
bool run_until(MockPrinter& mock, Moonraker& printer, const std::function<bool()>& done, double seconds = 5,
               const std::function<void()>& each = {});
void run_for(MockPrinter& mock, Moonraker& printer, double seconds, const std::function<void()>& each = {});
