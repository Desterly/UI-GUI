// The thread that listens to the local MQTT broker and looks at the network interfaces.

#include "device/device_indicators.hpp"

#include "MQTTClient.h"
#include "util/json.hpp"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <utility>
#include <arpa/inet.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
constexpr char cloud_topic[] = "mqtt_agent/notification";
constexpr char camera_topic[] = "camera/notification";
constexpr char camera_request_topic[] = "camera/request";
constexpr char camera_response_topic[] = "camera/response";
constexpr char system_topic[] = "system/notification";
// An installation takes about 5 minutes, and reports its progress all the time.
constexpr auto update_silence = 900s;
// How long a service that is still alive may take to report again after the broker returned.
constexpr auto update_return = 60s;
// The camera service only reports changes, so its state is asked for once. It may start later than this program.
constexpr auto camera_question_interval = 5s;
constexpr int camera_questions = 12;

// Whether a wireless interface has a link. Returns `unknown` when Linux does not say.
Signal wifi_link()
{
    std::error_code error;
    bool unknown = false;
    for (std::filesystem::directory_iterator it("/sys/class/net", error), end; it != end && !error;
         it.increment(error)) {
        const auto path = it->path();
        std::error_code probe;
        if (!std::filesystem::exists(path / "wireless", probe) &&
            !std::filesystem::exists(path / "phy80211", probe)) {
            continue;
        }
        std::ifstream operstate(path / "operstate");
        std::string status;
        operstate >> status;
        if (status == "down" || status == "dormant") {
            continue;
        }
        std::ifstream carrier(path / "carrier");
        int link = 0;
        if (carrier >> link) {
            if (link == 1) return Signal::on;
        } else {
            unknown = true;
        }
    }
    return error || unknown ? Signal::unknown : Signal::off;
}

// Empty without a cable, or before the router has given out an address.
std::string ethernet_address()
{
    std::ifstream carrier("/sys/class/net/eth0/carrier");
    int link = 0;
    if (!(carrier >> link) || link != 1) return {};
    const int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return {};
    ifreq request{};
    std::strcpy(request.ifr_name, "eth0");
    char text[INET_ADDRSTRLEN] = "";
    if (ioctl(fd, SIOCGIFADDR, &request) == 0) {
        sockaddr_in address{};
        std::memcpy(&address, &request.ifr_addr, sizeof address);
        inet_ntop(AF_INET, &address.sin_addr, text, sizeof text);
    }
    close(fd);
    return text;
}
}

// Starts the listening thread.
DeviceIndicators::DeviceIndicators(std::string broker)
    : worker_([this, broker = std::move(broker)] { listen(broker); })
{}

// Asks the thread to end and waits for it.
DeviceIndicators::~DeviceIndicators()
{
    stopping_ = true;
    worker_.join();
}

// Copies the state under the lock.
Indicators DeviceIndicators::snapshot() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return {wifi_.load(), cloud_.load(), camera_.load(), update_, ethernet_};
}

// The body of the thread. Keeps the broker connected and hands every message to decode(). Each round
// waits at most a fraction of a second, so that the program can close quickly.
void DeviceIndicators::listen(const std::string& broker)
{
    MQTTClient client = nullptr;
    const auto name = "u1-gui-status-" + std::to_string(getpid());
    const bool created = MQTTClient_create(&client, broker.c_str(), name.c_str(),
                                           MQTTCLIENT_PERSISTENCE_NONE, nullptr) == MQTTCLIENT_SUCCESS;
    auto wifi_due = Clock::time_point{};
    auto connect_due = Clock::time_point{};
    auto question_due = Clock::time_point{};
    int questions_left = 0;
    while (!stopping_) {
        const auto now = Clock::now();
        if (now >= wifi_due) {
            wifi_ = wifi_link();
            auto address = ethernet_address();
            std::lock_guard<std::mutex> lock(mutex_);
            ethernet_ = std::move(address);
            wifi_due = now + 2s;
        }
        const bool connected = created && MQTTClient_isConnected(client);
        watch_update(now, connected);
        if (!connected) {
            cloud_ = Signal::unknown;
            camera_ = monitoring_ = timelapse_ = Signal::unknown;
            if (created && now >= connect_due) {
                MQTTClient_connectOptions options = MQTTClient_connectOptions_initializer;
                options.connectTimeout = 1;
                options.keepAliveInterval = 10;
                options.retryInterval = 0;
                options.MQTTVersion = MQTTVERSION_3_1_1;
                if (MQTTClient_connect(client, &options) == MQTTCLIENT_SUCCESS) {
                    if (MQTTClient_subscribe(client, cloud_topic, 0) != MQTTCLIENT_SUCCESS ||
                        MQTTClient_subscribe(client, camera_topic, 0) != MQTTCLIENT_SUCCESS ||
                        MQTTClient_subscribe(client, camera_response_topic, 0) != MQTTCLIENT_SUCCESS ||
                        MQTTClient_subscribe(client, system_topic, 0) != MQTTCLIENT_SUCCESS) {
                        MQTTClient_disconnect(client, 0);
                    }
                    question_due = {};
                    questions_left = camera_questions;
                }
                connect_due = Clock::now() + 3s;
            }
            std::this_thread::sleep_for(200ms);
            continue;
        }
        if (camera_ == Signal::unknown && questions_left > 0 && now >= question_due) {
            const auto question = R"({"jsonrpc":"2.0","method":"camera.get_status","params":{},"id":)" +
                                  std::to_string(camera_question_id) + "}";
            MQTTClient_publish(client, camera_request_topic, static_cast<int>(question.size()), question.data(), 0, 0, nullptr);
            question_due = now + camera_question_interval;
            --questions_left;
        }
        char* topic = nullptr;
        int length = 0;
        MQTTClient_message* message = nullptr;
        MQTTClient_receive(client, &topic, &length, &message, 200);
        if (topic && message) {
            decode(length > 0 ? std::string(topic, length) : std::string(topic),
                   message->payload, message->payloadlen);
        }
        if (message) MQTTClient_freeMessage(&message);
        if (topic) MQTTClient_free(topic);
    }
    if (created) {
        if (MQTTClient_isConnected(client)) MQTTClient_disconnect(client, 0);
        MQTTClient_destroy(&client);
    }
}

// Decides whether an update that claims to be running still is. There are two signs that it is not: nothing was heard
// for a long time, or the broker came back after an interruption and the service did not.
void DeviceIndicators::watch_update(Clock::time_point now, bool connected)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (update_.state != "upgrading") return;
    if (!connected) {
        update_lost_ = true;
        update_back_.reset();
    } else if (update_lost_ && !update_back_) {
        update_back_ = now;
    }
    const bool silent = now - update_seen_ >= update_silence;
    if (!silent && !(update_back_ && now - *update_back_ >= update_return)) return;
    update_ = {"failed", "interrupted", "The update was interrupted. Check the firmware version, then try again.", 0};
    update_lost_ = false;
    update_back_.reset();
}

// Sorts a message by its topic and stores what it says. Anything unexpected is ignored.
void DeviceIndicators::decode(const std::string& topic, const void* payload, int size)
{
    if (size <= 0 || size > 65536) return;
    const auto message = json::parse(std::string(static_cast<const char*>(payload), size));
    if (!message) return;
    const auto method = json::text(json::get(message.get(), "method"));
    auto* params = json::get(message.get(), "params");
    if (json_object_is_type(params, json_type_array)) params = json::at(params, 0);
    if (topic == cloud_topic && method == "notify_mqtt_agent_status") {
        const auto state = json::text(json::get(params, "state"));
        if (!state.empty()) cloud_ = state == "connected" ? Signal::on : Signal::off;
    }
    if (topic == system_topic && method == "notify_system_upgrade") {
        std::lock_guard<std::mutex> lock(mutex_);
        update_ = {json::text(json::get(params, "state")), json::text(json::get(params, "reason")),
                   json::text(json::get(params, "message")), json::integer(json::get(params, "percent")).value_or(0)};
        update_seen_ = Clock::now();
        update_lost_ = false;
        update_back_.reset();
    }
    if (topic == camera_topic && method == "notify_camera_status_change") read_camera(params);
    if (topic == camera_response_topic && json::integer(json::get(message.get(), "id")) == camera_question_id) {
        read_camera(json::get(message.get(), "result"));
    }
}

// The camera is in use while somebody watches it in the app, or while it records a time-lapse video.
void DeviceIndicators::read_camera(json_object* report)
{
    auto* monitoring = json::get(report, "monitoring");
    auto* timelapse = json::get(report, "timelapse");
    if (json_object_is_type(monitoring, json_type_boolean)) {
        monitoring_ = json_object_get_boolean(monitoring) ? Signal::on : Signal::off;
    }
    if (json_object_is_type(timelapse, json_type_boolean)) {
        timelapse_ = json_object_get_boolean(timelapse) ? Signal::on : Signal::off;
    }
    if (monitoring_ == Signal::on || timelapse_ == Signal::on) {
        camera_ = Signal::on;
    } else if (monitoring_ == Signal::off || timelapse_ == Signal::off) {
        camera_ = Signal::off;
    }
}
