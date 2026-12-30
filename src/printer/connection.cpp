// The connection to Moonraker: the socket, the requests that wait for an answer, and sequences of G-code steps.

#include "printer/moonraker.hpp"

#include "util/json.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <utility>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {
using namespace std::chrono_literals;

constexpr char etx = '\x03';
// A printer with a few thousand files sends lists of about a megabyte.
constexpr std::size_t max_frame = 8 * 1024 * 1024;
constexpr std::size_t max_outgoing = 64 * 1024;
constexpr std::size_t max_settings = 8;
constexpr auto reconnect_delay = 3s;
constexpr auto handshake_timeout = 6s;
constexpr auto probe_interval = 3s;
constexpr auto overdue_after = 15s;
constexpr auto storage_delay = 10s;
constexpr auto storage_interval = 60s;
// How long flexible filament is kept hot for someone to pull it out.
constexpr auto hand_timeout = 6min;

// Firmware errors arrive as JSON: {"coded": "0003-0530-0000-0010", "msg": "The plate has been removed"}
std::string readable(std::string text)
{
    if (text.empty() || text.front() != '{') return text;
    const auto parsed = json::parse(text);
    auto message = json::text(json::get(parsed.get(), "msg"));
    return message.empty() ? text : message;
}

// The error in a reply, or empty if there is none. Some requests report failures inside a regular result.
std::string error_text(json_object* root)
{
    auto* result = json::get(root, "result");
    if (auto* error = json::get(root, "error")) {
        const auto text = readable(json::text(json::get(error, "message")));
        return text.empty() ? "The printer rejected the request" : text;
    }
    if (json::text(json::get(result, "state")) == "error") {
        const auto text = readable(json::text(json::get(result, "message")));
        return text.empty() ? "The printer rejected the request" : text;
    }
    return {};
}
}

// Connects on the first poll().
Moonraker::Moonraker(std::string path) : path_(std::move(path)) {}

// Closes the socket.
Moonraker::~Moonraker()
{
    if (fd_ >= 0) close(fd_);
}

// Shows a message to the user. The serial number tells a page that it is a new one, even if the text is the same.
void Moonraker::say(std::string text)
{
    state_.message = std::move(text);
    ++state_.message_serial;
    state_.message_time = Clock::now();
}

// Always returns false, so that an action can end with `return refuse("why")`.
bool Moonraker::refuse(std::string reason)
{
    refusal_ = std::move(reason);
    return false;
}

// Klipper is gone, so its values, its replies and any running sequence are gone too. Everything that was under way
// counts as failed.
void Moonraker::klipper_stopped()
{
    static_cast<KlipperStatus&>(state_) = {};
    state_.ready = false;
    state_.busy = false;
    if (state_.feeding.active()) {
        state_.feeding.state = FeedingJob::State::failed;
        state_.feeding.error = "The printer stopped";
    }
    for (auto& calibration : state_.calibrations) {
        if (calibration.state == CalibrationResult::State::running) {
            calibration = {CalibrationResult::State::failed, "The printer stopped"};
        }
    }
    subscribe_id_ = 0;
    commands_.clear();
    sequence_.reset();
    link_.reset();
    for (auto& slot : state_.filament) slot.tag_read = TagRead::none;
    tag_request_.clear();
}

// Clears everything that belonged to the connection, and plans the next attempt.
void Moonraker::disconnect()
{
    if (fd_ >= 0) close(fd_);
    fd_ = -1;
    klipper_stopped();
    state_.connected = false;
    state_.fault.clear();
    state_.access_requests.clear();
    state_.spoolman = {};
    auto lost = std::move(reads_);
    reads_.clear();
    for (const auto& read : lost) query_expired(read.second, "Connection to the printer was lost");
    refresh_files_ = state_.files_generation != 0;
    incoming_.clear();
    outgoing_.clear();
    scanned_ = 0;
    skipping_frame_ = false;
    info_id_ = 0;
    connect_at_ = Clock::now() + reconnect_delay;
}

// Puts a request into the outgoing buffer and returns its number. Takes ownership of `params`.
unsigned Moonraker::request(const char* method, json_object* params)
{
    const unsigned id = next_id_++;
    auto* object = json::object("jsonrpc", "2.0", "method", method);
    json::put(object, "id", static_cast<int>(id));
    if (params) json::put(object, "params", params);
    outgoing_ += json_object_to_json_string_ext(object, JSON_C_TO_STRING_PLAIN);
    outgoing_ += etx;
    json_object_put(object);
    return id;
}

// Asks for all the values that the interface shows. Klipper answers with their current state, and sends every change
// from then on.
void Moonraker::subscribe()
{
    if (subscribe_id_ || state_.ready) return;
    auto* objects = json_object_new_object();
    const auto add = [objects](const std::string& name, std::initializer_list<const char*> fields) {
        auto* list = json_object_new_array();
        for (const char* key : fields) json_object_array_add(list, json_object_new_string(key));
        json::put(objects, name.c_str(), list);
    };
    const auto add_all = [objects](const char* name) { json_object_object_add(objects, name, nullptr); };
    add("gcode_move", {"speed_factor"});
    add("print_stats", {"state", "filename", "print_duration", "info"});
    add("virtual_sdcard", {"progress", "pl_env_valid"});
    add("heater_bed", {"temperature", "target"});
    add("temperature_sensor cavity", {"temperature"});
    add("fan", {"speed"});
    add("fan_generic cavity_fan", {"speed"});
    add("led cavity_led", {"color_data"});
    add("toolhead", {"position", "homed_axes", "extruder", "axis_minimum", "axis_maximum"});
    add("machine_state_manager", {"main_state", "action_code", "maintenance_mode"});
    add("exclude_object", {"objects", "excluded_objects", "current_object"});
    add("bed_mesh", {"progress"});
    add("stepper_resonance_calibrate", {"state", "auto_enable"});
    add("timelapse", {"is_active"});
    add("defect_detection", {"main_enable", "noodle", "clean_bed", "wraphead"});
    add("purifier", {"power_detected", "mode", "inner_fan", "exhaust_fan", "inner_fan_work_time",
                     "critical_chamber_temp"});
    add("print_task_config", {"filament_type", "filament_vendor", "filament_sub_type", "filament_official", "filament_soft", "reprint_info",
                              "filament_spool_id",
                              "filament_color", "filament_color_rgba", "filament_color_multi", "filament_exist",
                              "auto_replenish_filament", "replenish_ignore_color", "end_led_turn_off",
                              "filament_entangle_detect", "filament_entangle_sen"});
    add("filament_detect", {"info", "state"});
    add_all("auto_screws_tilt_adjust");
    add_all("extruder_offset_calibration");
    add_all("filament_feed left");
    add_all("filament_feed right");
    for (int tool = 0; tool < tool_count; ++tool) {
        add(extruder_name(tool), {"temperature", "target", "can_extrude", "nozzle_diameter", "nozzle_volume_type",
                                  "activating_move", "state", "switch_count", "last_maintenance_count"});
        add("filament_motion_sensor e" + std::to_string(tool) + "_filament", {"filament_detected"});
    }
    subscribe_id_ = request("printer.objects.subscribe", json::object("objects", objects));
    handshake_deadline_ = Clock::now() + handshake_timeout;
}

// Does whatever can be done without waiting: connect, ask, send, receive, and give up on answers that are too late.
// Called from the main loop.
void Moonraker::poll()
{
    const auto now = Clock::now();
    if (fd_ < 0) {
        if (now < connect_at_) return;
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        if (path_.size() >= sizeof address.sun_path) {
            connect_at_ = Clock::time_point::max();
            say("Socket path is too long");
            return;
        }
        std::memcpy(address.sun_path, path_.c_str(), path_.size() + 1);
        fd_ = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (fd_ < 0 || connect(fd_, reinterpret_cast<const sockaddr*>(&address), sizeof address) < 0) {
            disconnect();
            return;
        }
        state_.connected = true;
        probe_at_ = {};
    }
    if ((info_id_ || subscribe_id_) && now >= handshake_deadline_) {
        disconnect();
        return;
    }
    // Ask again until Klipper is ready. This covers a missed notification and a failed subscription.
    if (!state_.ready && !info_id_ && !subscribe_id_ && now >= probe_at_) {
        info_id_ = request("server.info");
        handshake_deadline_ = now + handshake_timeout;
        probe_at_ = now + probe_interval;
    }
    expire(now);
    check_link(now);
    check_tags(now);
    if (refresh_files_ && query(Query::files)) refresh_files_ = false;
    if (state_.ready && now >= check_storage_at_) {
        query(Query::storage);
        check_storage_at_ = now + storage_interval;
    }
    send_pending();
    if (fd_ >= 0 && !receive_pending()) disconnect();
    state_.busy = sequence_ || std::any_of(commands_.begin(), commands_.end(), [](const auto& entry) {
        return entry.second.lane == Lane::motion;
    });
}

// Looks for answers that take too long. Questions are given up. Commands are not, because homing or heating can
// really take minutes.
void Moonraker::expire(Clock::time_point now)
{
    for (auto& [id, pending] : commands_) {
        // Homing, heating and calibration legitimately take minutes. The reply is still awaited.
        if (pending.overdue || now < pending.sent + overdue_after) continue;
        pending.overdue = true;
        if (!sequence_) say("Still waiting for the printer...");
    }
    if (sequence_ && sequence_->hand_deadline && now >= *sequence_->hand_deadline) cancel_sequence();
    for (auto it = reads_.begin(); it != reads_.end();) {
        if (now < it->second.deadline) {
            ++it;
            continue;
        }
        const auto read = it->second;
        it = reads_.erase(it);
        query_expired(read, "The printer did not answer in time");
    }
}

// Sends as much as the socket takes. The rest follows with the next poll().
void Moonraker::send_pending()
{
    if (outgoing_.empty()) return;
    const auto bytes = send(fd_, outgoing_.data(), outgoing_.size(), MSG_NOSIGNAL);
    if (bytes > 0) {
        outgoing_.erase(0, static_cast<std::size_t>(bytes));
    } else if (bytes < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
        disconnect();
    }
}

// Reads what has arrived and cuts it into messages, which end with an ETX character. Returns false when the
// connection is closed.
bool Moonraker::receive_pending()
{
    static char buffer[64 * 1024];
    for (int batch = 0; batch < 16; ++batch) {
        const auto bytes = recv(fd_, buffer, sizeof buffer, 0);
        if (bytes == 0) return false;
        if (bytes < 0) return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
        incoming_.append(buffer, static_cast<std::size_t>(bytes));
        std::size_t start = 0;
        for (std::size_t end; (end = incoming_.find(etx, scanned_)) != std::string::npos;) {
            if (!skipping_frame_) receive(incoming_.substr(start, end - start));
            skipping_frame_ = false;
            start = scanned_ = end + 1;
        }
        incoming_.erase(0, start);
        scanned_ = incoming_.size();
        if (incoming_.size() > max_frame) {
            // Drop this one message. Reconnecting would only request it again.
            if (!skipping_frame_) say("The printer sent a message that is too large to show");
            skipping_frame_ = true;
            incoming_.clear();
            scanned_ = 0;
        }
    }
    return true;
}

// Handles one message: an event, or the answer to one of our requests.
void Moonraker::receive(const std::string& frame)
{
    const auto document = json::parse(frame);
    auto* root = document.get();
    if (!root) return;

    const auto method = json::text(json::get(root, "method"));
    if (method == "notify_klippy_ready") {
        subscribe();
    } else if (method == "notify_klippy_disconnected" || method == "notify_klippy_shutdown") {
        klipper_stopped();
        query(Query::fault);
    } else if (method == "notify_status_update") {
        if (state_.ready) update_status(json::at(json::get(root, "params"), 0));
    } else if (!method.empty()) {
        notification(method, json::get(root, "params"));
    }

    const auto id = static_cast<unsigned>(json_object_get_int64(json::get(root, "id")));
    if (!id) return;
    auto* result = json::get(root, "result");
    if (id == info_id_) {
        info_id_ = 0;
        const auto klippy = json::text(json::get(result, "klippy_state"));
        auto* components = json::get(result, "components");
        for (std::size_t index = 0; index < json::size(components); ++index) {
            const auto name = json::text(json::at(components, index));
            if (name == "spoolman") state_.spoolman.available = true;
            if (name == "spoollink") state_.spoolman.link_component = true;
        }
        if (klippy == "ready") {
            subscribe();
        } else if (klippy == "error" || klippy == "shutdown") {
            query(Query::fault);
        }
    } else if (id == subscribe_id_) {
        subscribe_id_ = 0;
        auto* status = json::get(result, "status");
        if (!status) {
            probe_at_ = Clock::now() + probe_interval;
            return;
        }
        state_.ready = true;
        state_.fault.clear();
        update_status(status);
        if (state_.gcodes_root.empty()) query(Query::roots);
        if (state_.spoolman.available) query(Query::spoolman);
        if (state_.spoolman.link_component) query(Query::macros);
        check_storage_at_ = Clock::now() + storage_delay;
        refresh_files_ = refresh_files_ || state_.files_generation != 0;
    } else if (const auto read = reads_.find(id); read != reads_.end()) {
        const auto pending = read->second;
        reads_.erase(read);
        query_reply(pending, result, error_text(root));
    } else if (const auto entry = commands_.find(id); entry != commands_.end()) {
        const auto done = std::move(entry->second.done);
        commands_.erase(entry);
        done(result, error_text(root));
    }
}

// Whether a lane can take another request. The lanes keep slow movements from blocking quick settings.
bool Moonraker::lane_busy(Lane lane, const char* method) const
{
    const auto count = static_cast<std::size_t>(std::count_if(commands_.begin(), commands_.end(), [&](const auto& entry) {
        return entry.second.lane == lane && (lane != Lane::urgent || entry.second.method == method);
    }));
    if (lane == Lane::motion && sequence_) return true;
    return count >= (lane == Lane::setting ? max_settings : 1);
}

// Sends a request and calls `done` with the answer. Returns false if the lane is busy or Klipper is not ready.
bool Moonraker::command(const char* method, json_object* params, Lane lane, std::string started, Reply done)
{
    const bool busy = lane_busy(lane, method);
    if (!state_.ready || busy || outgoing_.size() >= max_outgoing) {
        if (params) json_object_put(params);
        return refuse(busy ? "The printer is still working on the last request" : "");
    }
    commands_[request(method, params)] = {method, lane, Clock::now(), false, std::move(done)};
    state_.busy = state_.busy || lane == Lane::motion;
    if (!started.empty()) say(std::move(started));
    return true;
}

// Sends a request whose answer is only shown as a message.
bool Moonraker::command(const char* method, json_object* params, Lane lane, std::string started, std::string success)
{
    return command(method, params, lane, std::move(started),
                   Reply([this, success = std::move(success)](json_object*, const std::string& error) {
        say(error.empty() ? success : error);
    }));
}

// Sends G-code.
bool Moonraker::script(const std::string& code, Lane lane, std::string started, std::string success)
{
    return command("printer.gcode.script", json::object("script", code), lane, std::move(started), std::move(success));
}

// Starts a sequence. It holds the motion lane until its last step has ended.
bool Moonraker::run(Sequence sequence)
{
    if (!state_.ready) return refuse();
    if (lane_busy(Lane::motion, "")) return refuse("The printer is still working on the last request");
    sequence_ = std::move(sequence);
    state_.busy = true;
    next_step();
    return true;
}

// Sends the next step of the sequence. After a failure or a stop only the clean-up is left to do, and when nothing is
// left the sequence ends here.
void Moonraker::next_step()
{
    if (sequence_->steps.empty() && sequence_->cleanup) {
        sequence_->steps.push_back(*sequence_->cleanup);
        sequence_->cleanup.reset();
    }
    if (sequence_->steps.empty()) {
        const auto finished = std::move(*sequence_);
        sequence_.reset();
        sequence_ended(finished);
        return;
    }
    const bool going = !sequence_->cancelled && sequence_->error.empty();
    auto& next = sequence_->steps.front();
    auto& feeding = state_.feeding;
    if (going && feeding.active()) {
        feeding.current = next.item;
        const auto& filament = state_.filament[feeding.tool()];
        if (next.by_hand && filament.soft && filament.loaded != false) {
            next.by_hand = false;
            sequence_->hand_deadline = Clock::now() + hand_timeout;
            feeding.state = FeedingJob::State::waiting_for_hand;
            say("Hold the filament, then continue");
            return;
        }
        feeding.state = FeedingJob::State::running;
    }
    const auto step = std::move(next);
    sequence_->steps.pop_front();
    sequence_->undo = step.undo;
    if (!step.label.empty() && going) say(step.label + "...");
    // Sent directly: the sequence itself holds the motion lane.
    commands_[request("printer.gcode.script", json::object("script", step.code))] = {
        "printer.gcode.script", Lane::motion, Clock::now(), false, [this](json_object*, const std::string& error) {
            if (!sequence_) return;
            if (!error.empty()) {
                if (sequence_->error.empty()) sequence_->error = error;
                sequence_->steps.clear();
            }
            next_step();
        }};
}

// Records the result where the pages look for it.
void Moonraker::sequence_ended(const Sequence& sequence)
{
    const bool failed = !sequence.error.empty();
    // Stopping often makes the interrupted step report an error. The user asked for that.
    const bool stopped = sequence.cancelled;
    if (sequence.kind == Sequence::Kind::load || sequence.kind == Sequence::Kind::unload) {
        auto& feeding = state_.feeding;
        feeding.state = failed ? FeedingJob::State::failed : stopped ? FeedingJob::State::stopped : FeedingJob::State::finished;
        feeding.error = sequence.error;
        if (!failed && !stopped) feeding.current = feeding.tools.size();
    } else if (sequence.kind != Sequence::Kind::offset) {
        const auto kind = sequence.kind == Sequence::Kind::bed ? Calibration::bed :
                          sequence.kind == Sequence::Kind::vibration ? Calibration::vibration : Calibration::motor;
        track(kind, stopped ? CalibrationResult::State::stopped : failed ? CalibrationResult::State::failed
                                                                         : CalibrationResult::State::passed, sequence.error);
    }
    say(stopped && !failed ? "Stopped" : failed ? sequence.error : sequence.success);
}

// Stores the state of a calibration.
void Moonraker::track(Calibration kind, CalibrationResult::State state, std::string text)
{
    state_.calibrations[static_cast<int>(kind)] = {state, std::move(text)};
}

// Lets the current step finish, because G-code cannot be taken back, and leaves out the rest.
void Moonraker::cancel_sequence()
{
    if (!sequence_ || sequence_->cancelled) return;
    sequence_->cancelled = true;
    sequence_->steps.clear();
    if (!sequence_->undo.empty()) sequence_->steps.push_back({"", sequence_->undo});
    const bool waiting = sequence_->hand_deadline.has_value();
    sequence_->hand_deadline.reset();
    if (state_.feeding.active()) state_.feeding.state = FeedingJob::State::stopping;
    say("Stopping after the current step...");
    // Nothing is in flight whose reply would start the next step.
    if (waiting) next_step();
}
