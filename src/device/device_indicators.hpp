// What the interface learns from the printer's local message broker and from Linux: the network, cloud and camera
// indicators, and the progress of updates.

#pragma once

#include <atomic>
#include <chrono>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

struct json_object;

// The state of an indicator. `unknown` until something has reported it.
enum class Signal { unknown, off, on };

// What the update service last reported about a firmware installation.
struct UpdateProgress {
    // "upgrading", "success", "failed" or "warning". Empty before the first report.
    std::string state;
    std::string reason;
    std::string message;
    int percent = 0;
};

// A copy of everything above, for one refresh of the interface.
struct Indicators {
    Signal wifi = Signal::unknown;
    Signal cloud = Signal::unknown;
    Signal camera = Signal::unknown;
    UpdateProgress update{};
    // The address of a connected network cable, or empty.
    std::string ethernet{};
};

// Listens to the broker in a thread of its own. snapshot() can be called from any thread.
class DeviceIndicators {
public:
    // Tells the camera's answer to this program from its answers to others, which arrive on the same topic.
    static constexpr int camera_question_id = 735041907;
    // Starts listening at once, and connects again whenever the broker goes away.
    explicit DeviceIndicators(std::string broker = "tcp://127.0.0.1:1883");
    ~DeviceIndicators();
    // The latest state.
    Indicators snapshot() const;
    // One message from the local broker.
    void decode(const std::string& topic, const void* payload, int size);
    // An update service that has died never says so. This notices, and reports the update as failed.
    void watch_update(std::chrono::steady_clock::time_point now, bool connected);

private:
    void listen(const std::string& broker);
    // Stores the parts of a camera report that are there.
    void read_camera(json_object* report);

    std::atomic<bool> stopping_{false};
    std::atomic<Signal> wifi_{Signal::unknown};
    std::atomic<Signal> cloud_{Signal::unknown};
    std::atomic<Signal> camera_{Signal::unknown};
    mutable std::mutex mutex_;
    std::string ethernet_;
    UpdateProgress update_;
    std::chrono::steady_clock::time_point update_seen_{};
    // The broker went away during an update, and since when it is back.
    bool update_lost_ = false;
    std::optional<std::chrono::steady_clock::time_point> update_back_;
    Signal monitoring_ = Signal::unknown;
    Signal timelapse_ = Signal::unknown;
    std::thread worker_;
};

