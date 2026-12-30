// Everything that is known about the printer, as plain data. The Moonraker client writes it, and the interface only
// reads it.

#pragma once

#include "printer/spools.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// The U1 has four toolheads.
constexpr int tool_count = 4;

// machine_state_manager.main_state, as numbered by the firmware's MachineMainState.
enum class MachineState {
    idle = 0,
    printing = 1,
    offset_calibration = 2,
    bed_leveling = 3,
    flow_calibration = 4,
    vibration_calibration = 5,
    upgrading = 6,
    abnormal = 7,
    screw_leveling = 8,
    auto_loading = 9,
    auto_unloading = 10,
    manual_loading = 11,
    dock_calibration = 12,
    homing_calibration = 13,
    motor_calibration = 14
};

// How the last request to read the tag at a toolhead went.
enum class TagRead {
    none,
    reading,
    // The spool of this tag is set on the toolhead.
    matched,
    // The tag belongs to no spool.
    unknown,
    no_tag,
    no_answer
};

// What is loaded in a toolhead, and what the printer was told about it.
struct FilamentState {
    std::string material;
    std::string vendor;
    std::string subtype;
    // Read from a spool tag. The firmware refuses edits to these.
    bool official = false;
    // Too flexible for the feeder to pull out alone.
    bool soft = false;
    std::optional<bool> loaded;
    std::optional<uint32_t> color;
    // Spools with several colors show up to four of them as stripes. `band_count` says how many are set.
    std::array<uint32_t, 4> bands{};
    std::size_t band_count = 0;
    // Its number in Spoolman, or 0.
    int spool = 0;
    // The number of the RFID tag at this toolhead, in capital hexadecimal digits. Empty without one.
    std::string tag;
    TagRead tag_read = TagRead::none;
};

// One toolhead: its nozzle, heater and place.
struct ToolState {
    std::optional<int> temperature;
    std::optional<int> target;
    std::optional<bool> filament;
    std::optional<bool> can_extrude;
    std::optional<double> nozzle_diameter;
    // "standard" or "high_flow".
    std::string nozzle_type;
    // Its carriage is picking it up or parking it now.
    bool moving = false;
    // Where the sensors see it. `lost` is neither in its dock nor on the carriage, or both at once.
    enum class Place { dock, carriage, lost };
    std::optional<Place> place;
    // Pickups in total, and at the last lubrication.
    std::optional<int> pickups;
    std::optional<int> serviced_pickups;
};

// The feeder that pushes filament to one toolhead.
struct FeederState {
    std::optional<bool> present;
    std::optional<bool> automatic;
    // What is wrong with it, as the printer puts it. "ok" or empty when nothing is.
    std::string error;
    // The firmware's channel_state, such as "load_heating".
    std::string step;
};

// A load or unload through the feeders, for one or more tools in turn. Kept after it ends, so that
// its result can be shown.
struct FeedingJob {
    enum class State { none, running, waiting_for_hand, stopping, finished, stopped, failed };
    State state = State::none;
    bool unload = false;
    std::vector<int> tools;
    // Index into tools. The ones before it are done.
    std::size_t current = 0;
    std::string error;

    bool active() const { return state == State::running || state == State::waiting_for_hand || state == State::stopping; }
    int tool() const { return current < tools.size() ? tools[current] : -1; }
};

// How far the offset calibration of one toolhead has got.
struct OffsetToolState {
    bool clean = false;
    bool probed = false;
};

// A print file in the list.
struct FileEntry {
    std::string path;
    long long size = 0;
    // When it was last changed, in seconds since 1970.
    double modified = 0;
};

// What the slicer wrote into one print file.
struct FileDetail {
    std::string path;
    std::string slicer;
    std::string material;
    std::string error;
    std::optional<int> seconds;
    std::vector<int> used_slots;
    // One entry for each filament slot in the file, where the slicer reported it.
    std::vector<std::string> materials;
    std::vector<std::optional<uint32_t>> colors;
    std::vector<double> nozzles;
    std::vector<std::string> nozzle_types;
    std::optional<double> grams;
    std::optional<double> bed_temperature;
    bool pending = false;
    // The path of a preview picture, relative to the file.
    std::string thumbnail;
};

// A problem that the printer reported.
struct DeviceMessage {
    int code = 0;
    std::string text;
    // The module that reported it, and which of its parts.
    int module = 0;
    int index = 0;
    int level = 0;

    // As printed in Snapmaker's documentation, such as "0525-0000-0002".
    std::string number() const;
    // With the level in front, as on the screen and in support requests.
    std::string full_number() const;
    // AI monitoring found something in the print, and paused it.
    bool from_monitoring() const { return module == 532 && code > 0; }
    bool same_as(const DeviceMessage& other) const
    {
        return code == other.code && module == other.module && index == other.index;
    }
};

// A client on the local network asks to use this printer, and waits for an answer.
struct AccessRequest {
    std::string client;
    std::string app;
    std::string name;
};

// One of several objects on the build plate, with its outline in millimeters.
struct PrintObject {
    std::string name;
    std::vector<std::array<float, 2>> outline;

    bool operator==(const PrintObject& other) const { return name == other.name && outline == other.outline; }
    bool operator!=(const PrintObject& other) const { return !(*this == other); }
};

// What the last print was started with, as the firmware remembers it.
struct LastJobOptions {
    std::array<int, 32> mapping{};
    // The toolheads that it printed with. None, if the firmware did not say.
    std::array<bool, tool_count> used{};
    std::array<bool, tool_count> flow_tools{};
    std::array<bool, tool_count> unload{};
    bool level = false;
    bool flow = false;
    bool timelapse = false;
};

// A recording that the printer has finished.
struct Timelapse {
    // What the camera service calls it.
    std::string id;
    std::string name;
    std::string date;
    std::string length;
    std::string video;
    std::string picture;
};

// How a calibration ended. `text` explains a failure.
struct CalibrationResult {
    enum class State { none, running, passed, failed, stopped };
    State state = State::none;
    std::string text;
};

// Values that Klipper reports. They are only meaningful while Klipper is ready
// and are cleared when it stops.
struct KlipperStatus {
    std::string job;
    std::string filename;
    std::optional<int> progress;
    std::optional<int> elapsed;
    std::optional<int> layer;
    std::optional<int> total_layers;
    std::optional<bool> recovery;
    std::optional<int> bed;
    std::optional<int> bed_target;
    std::optional<int> chamber;
    std::optional<int> speed;
    std::optional<int> fan;
    std::optional<int> assist_fan;
    std::optional<bool> light;
    std::array<ToolState, tool_count> tools{};
    std::array<FilamentState, tool_count> filament{};
    std::array<FeederState, tool_count> feeders{};
    std::string active_tool;
    std::optional<std::array<double, 3>> position;
    std::optional<std::array<double, 3>> axis_min;
    std::optional<std::array<double, 3>> axis_max;
    std::string homed;
    std::optional<MachineState> machine_state;
    std::optional<int> action_code;
    std::optional<bool> maintenance_mode;
    std::optional<bool> purifier;
    std::optional<int> purifier_inner;
    std::optional<int> purifier_exhaust;
    // 0 idle, 1 cooling the chamber, 2 preheating it, 3 keeping it hot.
    std::optional<int> purifier_mode;
    // How long the filter has been in use, in seconds.
    std::optional<int> filter_seconds;
    std::optional<int> chamber_limit;
    std::array<std::optional<bool>, 4> preferences{};
    std::array<std::optional<bool>, 4> detector{};
    // The camera is taking pictures for a time-lapse video of this print.
    std::optional<bool> recording;
    // Spaghetti, foreign object, nozzle clumping and entanglement: "low", "medium" or "high".
    std::array<std::string, 4> sensitivity{};
    std::vector<PrintObject> objects;
    std::vector<std::string> excluded;
    std::string current_object;
    std::optional<LastJobOptions> last_options;
    // The firmware has a motor calibration for this board.
    bool motor_calibration = false;
    // Whether its result is applied. Boards with their own motor controller do not report this.
    std::optional<bool> motor_compensation;

    // Calibration
    std::string bed_probe_state;
    std::optional<int> bed_point;
    std::optional<int> bed_points;
    std::optional<int> bed_preheat_left;
    std::string screw_step;
    std::optional<int> screw_point;
    std::optional<double> screw_adjust;
    std::string offset_step;
    bool offset_homed = false;
    bool offset_plate_ok = false;
    std::array<OffsetToolState, tool_count> offset_tools{};
    // Somebody said that the nozzles are clean already.
    bool offset_cleaning_skipped = false;
};

// Everything that is known about the printer: what Klipper reports, the answers to questions, and how requests went.
struct PrinterState : KlipperStatus {
    bool connected = false;
    bool ready = false;
    // Why Klipper is not ready, in its own words.
    std::string fault;

    // The latest result of a request. The serial changes with every new message, so a
    // repeated text still counts as new.
    std::string message;
    unsigned message_serial = 0;
    std::chrono::steady_clock::time_point message_time{};
    // A motion, heating or job request is waiting for its reply.
    bool busy = false;
    FeedingJob feeding;
    // The latest result of each calibration that runs by itself, in the order of enum Calibration.
    std::array<CalibrationResult, 3> calibrations{};

    // Reported by Moonraker, and kept across a Klipper restart.
    std::vector<FileEntry> files;
    std::size_t files_generation = 0;
    bool files_pending = false;
    std::string files_error;
    std::string removed_file;
    FileDetail file;
    std::string gcodes_root;
    std::vector<DeviceMessage> messages;
    std::size_t messages_generation = 0;
    // Problems reported since the interface started that nobody has seen yet, oldest first.
    std::vector<DeviceMessage> alerts;
    std::vector<AccessRequest> access_requests;
    std::optional<bool> lan_mode;
    std::string access_code;
    std::optional<int> clients;
    std::string capacity;
    std::optional<int> total_jobs;
    std::optional<int> total_print_seconds;
    std::string device_name;
    std::string firmware_version;
    std::string serial_number;
    std::vector<Timelapse> timelapses;
    // Counts the answers, so that an empty list can be told from one that is not here yet.
    unsigned timelapses_generation = 0;
    std::string timelapses_error;
    SpoolmanState spoolman;

    bool paused() const { return job == "paused"; }
    // A print is running or paused.
    bool active() const;
    // The printer can start something new.
    bool idle() const;
    // The bed or a nozzle has a target.
    bool heating() const;
    // Something moves or heats, or is about to.
    bool working() const;
    bool chamber_too_warm() const { return chamber && chamber_limit && *chamber >= *chamber_limit; }
    // Filament work is accepted between jobs and during a pause.
    bool can_handle_filament() const { return idle() || (ready && paused()); }
    // The position of every axis is known.
    bool homed_all() const;
    // This toolhead has a tag that belongs to no spool yet.
    bool has_new_tag(int tool) const;
    // This toolhead is on the carriage.
    bool is_active_tool(int tool) const;
    // A tool is being picked up or parked: which one, or -1.
    int moving_tool() const;
};

// "extruder", "extruder1", ... as Klipper names its tools.
std::string extruder_name(int tool);

// How long the job will still take: from the slicer's estimate, or else from the progress so far.
std::optional<int> remaining_seconds(const PrinterState& state);

// What the firmware is doing now, or an empty string when it reports nothing specific.
std::string phase(const PrinterState& state);
