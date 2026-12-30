// The client for Moonraker, the service that connects programs to Klipper. All requests to the printer go through it.

#pragma once

#include "printer/state.hpp"

#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct json_object;

// How to print a file.
struct JobOptions {
    // File filament slot to tool. -1 is unassigned.
    std::array<int, 32> mapping;
    // Toolheads to unload after the print, and to calibrate the flow for before it.
    std::array<bool, tool_count> unload{};
    std::array<bool, tool_count> flow_tools{};
    int plate = 1;
    bool level = true;
    bool timelapse = false;
    bool flow = false;
    JobOptions() { mapping.fill(-1); }
};

// Kinds of settings, questions and actions, for the functions below.
enum class Control { bed, speed, fan, light };
enum class Query { files, metadata, scan, messages, account, capacity, usage, machine, roots, thumbnails, access_code, fault, storage, timelapses,
                   spoolman, spools, spool, macros };
enum class PrintAction { pause, resume, cancel, recover, discard, acknowledge };
enum class Preference { refill, ignore_color, led_off, entangle };
enum class Detector { noodle, foreign_object, nozzle_clump, entangle };
enum class Calibration { bed, vibration, motor };
enum class ManualFeed { prepare, extrude, flush, finish, cancel };
enum class OffsetStep { enter, clean, skip_clean, confirm_clean, probe, abort, exit };
enum class ServiceStep {
    screws_enter, screws_home, screws_plate, screws_reset, screws_probe, screws_tune,
    screws_next, screws_abort, screws_exit
};

// Client for the printer's Moonraker socket.
//
// poll() does all input and output and never blocks. Every action returns false when the printer
// cannot take it now, and refusal() then says why if there is a specific reason. An accepted action
// reports its result through PrinterState::message when the printer replies, however long it takes.
class Moonraker {
public:
    explicit Moonraker(std::string path);
    // Starts with made-up values, for pictures without a printer. Actions are accepted as usual, but go nowhere as long
    // as poll() is not called.
    explicit Moonraker(PrinterState sample) : state_(std::move(sample)) {}
    ~Moonraker();
    Moonraker(const Moonraker&) = delete;
    Moonraker& operator=(const Moonraker&) = delete;

    // Call this often. Nothing else sends or receives anything.
    void poll();
    // Everything that is known about the printer.
    const PrinterState& state() const { return state_; }
    // Why the last action was refused. Can be empty.
    const std::string& refusal() const { return refusal_; }

    // Asks a question. The answer shows up in state(). `path` is only for questions about a file,
    // and the number for questions about a spool.
    bool query(Query kind, const std::string& path = {});
    // Starts Klipper and the controller boards again. Works while Klipper is stopped.
    bool restart_klipper();
    // Cuts motors and heaters at once, whatever the printer is doing. Klipper has to be restarted then.
    bool emergency_stop();

    // Print jobs and files

    // Pauses, resumes, stops or recovers the current job.
    bool print(PrintAction action);
    // Starts a print.
    bool start(const std::string& path, const JobOptions& options);
    // Stops printing these objects of the running job.
    bool skip_objects(const std::vector<std::string>& names);
    // Deletes print files from the printer. Files on a USB drive are left alone.
    bool remove_file(const std::string& path);
    bool remove_files(const std::vector<std::string>& paths);
    // Deletes finished time-lapse recordings, by Timelapse::id.
    bool remove_timelapses(std::vector<std::string> ids);
    // Copies a file from the USB drive.
    bool import_usb(const std::string& path);

    // Settings

    // Bed temperature in °C, or speed, fan and light in percent.
    bool set(Control control, int value);
    // A fan in the chamber or in the top cover, in percent.
    bool accessory_fan(bool purifier, bool inner, int value);
    // The filter was replaced.
    bool reset_filter();
    // The toolheads were lubricated.
    bool reset_lubrication();
    // Print preferences.
    bool prefer(Preference field, bool value);
    // AI monitoring as a whole (0), or one of its detectors (1 to 3).
    bool ai(int field, bool value);
    // "low", "medium" or "high". Not every detector has a medium level.
    bool sensitivity(Detector detector, const std::string& level);
    // Whether the feeder of a toolhead loads filament by itself.
    bool auto_loading(int tool, bool on);
    // Whether the result of the motor calibration is applied.
    bool compensate_motors(bool on);
    // Local network only, or with the cloud.
    bool change_lan(bool lan);
    // Disconnects every program on the local network.
    bool disconnect_clients();
    // Answers the oldest access request.
    bool answer_access(bool approve);
    // Removes a reported problem.
    bool clear_message(const DeviceMessage& message);
    // The oldest alert was seen. It stays in the list of messages.
    void dismiss_alert();
    // The name that others see.
    bool rename_device(const std::string& name);
    // Which nozzle is installed.
    bool set_nozzle(int tool, double diameter, bool high_flow);
    // Installs a firmware file from the printer or from a USB drive. Progress arrives through the local broker.
    bool install_update_file(const std::string& path);
    // While an update is installed nothing else, such as a print from the cloud, may start.
    bool mark_updating(bool on);
    // Drops the protections that keep service commands away from normal use.
    bool maintenance_mode(bool on);

    // Toolheads, filament and motion

    // In °C. 0 switches the heater off.
    bool heat_tool(int tool, int temperature);
    // The lowest target heat_tool accepts now. A nozzle in use by a job must stay hot.
    int minimum_tool_temperature(int tool) const;
    // The bed and all nozzles. Not during a print.
    bool turn_off_heaters();
    // Picks a toolhead up, or parks it.
    bool tool_action(int tool, bool attach);
    // Pushes a bit of filament out, or pulls it back.
    bool extrude(int tool, bool retract);
    // What is loaded in a toolhead.
    struct Profile {
        std::string vendor;
        std::string material;
        std::string subtype;
        uint32_t color = 0;
    };
    // Tells the printer what is loaded.
    bool filament_profile(int tool, const Profile& profile);
    // Gives a spool of Spoolman to a toolhead, and links the tag there to it. 0 takes the spool away and unlinks the
    // tag. The result is a message, once the printer and Spoolman have both confirmed it.
    bool assign_spool(int tool, int id);
    // Reads the tag at these toolheads again. If it belongs to a spool, SpoolLink sets that spool. Nothing changes if there
    // is no tag, so a spool that was chosen by hand stays.
    bool read_tags(const std::vector<int>& tools);
    // Counts the use of filament for this spool. For printers without a spool for each toolhead.
    bool activate_spool(int id);
    // Loads or unloads these tools, one after another.
    bool feeder(std::vector<int> tools, bool unload);
    // Stops loading or unloading after the current step.
    bool cancel_feeder();
    // The user has hold of a flexible filament, and unloading can go on.
    bool continue_feeder();
    // The result of the last load or unload was seen.
    void dismiss_feeder();
    // One stage of loading by hand.
    bool feed(int tool, ManualFeed stage);
    // Returns the feeder's drive to its neutral position.
    bool release_feeder(int tool);
    // X and Y only, or all axes.
    bool home_axes(bool xy);
    // An unhomed Z axis can still be moved, without knowing its limits.
    bool jog(int axis, double distance);

    // Calibration

    // Runs a calibration that needs no help.
    bool calibrate(Calibration kind);
    // Interrupts bed leveling.
    bool abort_bed();
    // One step of the toolhead offset calibration.
    bool offset(OffsetStep step);
    // One step of the adjustments that are meant for service.
    bool service(ServiceStep step);

private:
    using Clock = std::chrono::steady_clock;
    using Reply = std::function<void(json_object* result, const std::string& error)>;

    // Requests in different lanes do not wait for each other.
    enum class Lane {
        motion,   // One at a time: anything that moves, heats and waits, or starts a job.
        print,    // One at a time: pause and resume.
        setting,  // Several at once.
        urgent    // Always accepted, unless the same request is already on its way.
    };
    // A command that has not been answered yet.
    struct PendingCommand {
        std::string method;
        Lane lane = Lane::setting;
        Clock::time_point sent;
        bool overdue = false;
        Reply done;
    };
    // A question that has not been answered yet.
    struct PendingRead {
        Query kind;
        std::string path;
        Clock::time_point deadline;
    };
    // One step of a sequence. `label` is shown while it runs.
    struct Step {
        std::string label;
        std::string code;
        // Runs if the sequence is cancelled during or right after this step.
        std::string undo = {};
        // For feeding: the entry of FeedingJob::tools that this step works on.
        std::size_t item = 0;
        // Waits for continue_feeder() if this tool holds flexible filament.
        bool by_hand = false;
    };
    // A spool that was given to a toolhead, until that is confirmed.
    struct PendingLink {
        int tool;
        int id;
        std::string tag;
        Clock::time_point deadline;
        Clock::time_point ask_at;
        bool tag_linked = false;
    };
    // What the tag reader says about one toolhead.
    struct TagReader {
        bool busy = false;
        // The printer's clock when the last result came in. Older firmware does not have it.
        double result_at = 0;
        // The reader has worked since the last request.
        bool started = false;
        bool finished = false;
        // Until when the reader has to answer, and after that, until when the spool has to be set.
        Clock::time_point deadline;
        Clock::time_point ask_at;
        // What was known about spools when the reader finished.
        unsigned generation = 0;
    };
    // G-code steps that run one after another. A failed or cancelled sequence skips to its cleanup.
    struct Sequence {
        enum class Kind { bed, vibration, motor, offset, load, unload } kind;
        std::deque<Step> steps;
        std::string undo = {};
        // Runs after the last step, and also after a failure or a stop.
        std::optional<Step> cleanup;
        std::string success;
        std::string error;
        bool cancelled = false;
        std::optional<Clock::time_point> hand_deadline = {};
    };

    // Connection (connection.cpp). These functions are described where they are defined.
    void disconnect();
    void klipper_stopped();
    void subscribe();
    void send_pending();
    bool receive_pending();
    void receive(const std::string& frame);
    void expire(Clock::time_point now);
    unsigned request(const char* method, json_object* params = nullptr);
    void say(std::string text);
    bool refuse(std::string reason = {});
    bool lane_busy(Lane lane, const char* method) const;
    bool command(const char* method, json_object* params, Lane lane, std::string started, Reply done);
    bool command(const char* method, json_object* params = nullptr, Lane lane = Lane::setting,
                 std::string started = "Sending request...", std::string success = "Done");
    bool script(const std::string& code, Lane lane = Lane::motion, std::string started = "Working...",
                std::string success = "Done");
    bool run(Sequence sequence);
    void next_step();
    void sequence_ended(const Sequence& sequence);
    void cancel_sequence();
    void track(Calibration kind, CalibrationResult::State state, std::string text = {});
    bool remove_next_timelapse(std::shared_ptr<std::vector<std::string>> rest, std::size_t count);
    bool copy_and_start(const std::string& path, json_object* params);
    bool running(Sequence::Kind kind) const { return sequence_ && sequence_->kind == kind; }

    // Status (status.cpp)
    void update_status(json_object* status);
    void update_motion(json_object* status);
    void update_job(json_object* status);
    void update_tools(json_object* status);
    void update_accessories(json_object* status);
    void update_calibration(json_object* status);

    // Queries (queries.cpp)
    void query_reply(const PendingRead& read, json_object* result, std::string error);
    void query_expired(const PendingRead& read, const std::string& reason);
    void read_metadata(json_object* result);
    void read_storage(json_object* result);
    void raise(int code, const std::string& text, int level);
    void read_timelapses(json_object* list);
    void read_spools(json_object* list, const std::string& error);
    void refresh_spools();
    void check_link(Clock::time_point now);
    void update_tag_reader(int tool, json_object* detector);
    void check_tags(Clock::time_point now);
    void report_tags();
    void notification(const std::string& method, json_object* payload);
    void update_messages(json_object* list);
    void access_requested(json_object* request);

    // The socket, and what has been received or still has to be sent.
    std::string path_;
    int fd_ = -1;
    PrinterState state_;
    std::string refusal_;

    std::string incoming_;
    // How much of `incoming_` was already searched for the end of a message.
    std::size_t scanned_ = 0;
    // The rest of a message that was too large is thrown away.
    bool skipping_frame_ = false;
    std::string outgoing_;

    // Numbers for requests. The two requests that open the connection are remembered by themselves.
    unsigned next_id_ = 1;
    unsigned info_id_ = 0;
    unsigned subscribe_id_ = 0;
    std::map<unsigned, PendingCommand> commands_;
    std::map<unsigned, PendingRead> reads_;
    std::optional<Sequence> sequence_;
    std::optional<PendingLink> link_;
    std::array<TagReader, tool_count> tag_readers_;
    // The toolheads of the last request to read tags.
    std::vector<int> tag_request_;
    // The list of files is out of date.
    bool refresh_files_ = false;
    Clock::time_point check_storage_at_ = Clock::time_point::max();
    // What was last reported about the storage.
    std::optional<bool> storage_full_;
    // When each toolhead last pulled its filament back.
    std::array<std::optional<Clock::time_point>, tool_count> retracted_at_{};

    // When to connect next, when to give up on the first answers, and when to ask for Klipper again.
    Clock::time_point connect_at_{};
    Clock::time_point handshake_deadline_{};
    Clock::time_point probe_at_{};
};
