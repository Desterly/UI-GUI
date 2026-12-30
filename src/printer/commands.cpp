// What the user can tell the printer to do, apart from calibrations. Each function checks whether the request makes
// sense now, and explains it if it does not.

#include "printer/moonraker.hpp"

#include "printer/job_file.hpp"
#include "util/json.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>

namespace {
// The nozzle of a running job is kept at or above this, so that the filament cannot get stuck in it.
constexpr int minimum_printing_temperature = 170;
constexpr int maximum_nozzle_temperature = 300;
// SpoolLink tries a slow Spoolman server several times.
constexpr std::chrono::seconds link_timeout{20};
// Four toolheads are read one after another.
constexpr std::chrono::seconds tag_timeout{20};

// Whether this is the index of a toolhead.
bool valid_tool(int tool) { return tool >= 0 && tool < tool_count; }

// Quotes a value for a G-code parameter. Klipper splits parameters at spaces, so characters that could end the value
// early are removed.
std::string quoted(std::string value)
{
    value.erase(std::remove_if(value.begin(), value.end(), [](unsigned char c) {
        return c < 32 || c == '\'' || c == '"' || c == ';';
    }), value.end());
    return "'" + value + "'";
}
}

// Not during a print, which would be lost.
bool Moonraker::restart_klipper()
{
    refusal_.clear();
    if (!state_.connected || state_.active()) return refuse();
    request("printer.firmware_restart");
    say("Restarting...");
    return true;
}

// Sends right away, instead of waiting for the next poll().
bool Moonraker::emergency_stop()
{
    refusal_.clear();
    if (!state_.connected) return refuse();
    // Past every queue and limit. Klipper takes it while a G-code command is still running.
    request("printer.emergency_stop");
    say("Emergency stop...");
    send_pending();
    return true;
}

// Controls the current job, or the one that was interrupted by a power loss.
bool Moonraker::print(PrintAction action)
{
    refusal_.clear();
    switch (action) {
    case PrintAction::pause:
        if (state_.job != "printing") return refuse();
        return command("printer.print.pause", nullptr, Lane::print, "Pausing...", "Paused");
    case PrintAction::resume:
        if (!state_.paused()) return refuse();
        return command("printer.print.resume", nullptr, Lane::print, "Resuming...", "Resumed");
    case PrintAction::cancel:
        // Never held back by other requests.
        if (!state_.active()) return refuse();
        cancel_sequence();
        return command("printer.print.cancel", nullptr, Lane::urgent, "Stopping print...", "Print stopped");
    case PrintAction::recover:
        if (!state_.idle() || state_.recovery != true) return refuse();
        return script("SDCARD_PRINT_PL_RESTORE", Lane::motion, "Recovering print...", "Print recovered");
    case PrintAction::discard:
        if (!state_.idle() || state_.recovery != true) return refuse();
        return script("SDCARD_PRINT_PL_CLEAR_ENV", Lane::motion, "Discarding saved job...", "Saved job discarded");
    case PrintAction::acknowledge:
        if (state_.job != "complete") return refuse();
        return script("SDCARD_RESET_FILE", Lane::motion);
    }
    return false;
}

// Starts a print with the chosen toolheads and options. Files on a USB drive are copied first.
bool Moonraker::start(const std::string& path, const JobOptions& options)
{
    refusal_.clear();
    if (!state_.idle() || !is_job_file(path) || options.plate < 1 || options.plate > 35) return refuse();
    auto* mapping = json_object_new_array();
    for (std::size_t slot = 0; slot < options.mapping.size(); ++slot) {
        const int tool = options.mapping[slot];
        if (!valid_tool(tool)) continue;
        auto* pair = json_object_new_array();
        json_object_array_add(pair, json_object_new_int(static_cast<int>(slot)));
        json_object_array_add(pair, json_object_new_int(tool));
        json_object_array_add(mapping, pair);
    }
    auto* flow = json_object_new_array();
    auto* unload = json_object_new_array();
    for (int tool = 0; tool < tool_count; ++tool) {
        if (options.flow && options.flow_tools[tool]) json_object_array_add(flow, json_object_new_int(tool));
        json_object_array_add(unload, json_object_new_int(options.unload[tool] && !state_.filament[tool].soft));
    }
    auto* preferences = json::object("map_table", mapping, "flow_calibrate_extruders", flow,
                                     "end_unload_filament", unload, "bed_level", int{options.level},
                                     "time_lapse_camera", int{options.timelapse}, "flow_calibrate", int{options.flow});
    auto* params = json::object("path", path, "type", file_extension(path).substr(1),
                                "print_plate", options.plate, "options", preferences);
    if (is_on_usb(path)) return copy_and_start(path, params);
    return command("server.files.start_local_print", params, Lane::motion, "Starting print...",
                   "Print accepted");
}

// The printer only prints from its own storage, so that a removed drive cannot end a job.
bool Moonraker::copy_and_start(const std::string& path, json_object* params)
{
    const auto local = "From_Udisk_" + file_name(path);
    json::put(params, "path", local);
    const std::shared_ptr<json_object> owned(params, json_object_put);
    return command("server.files.copy", json::object("source", "gcodes/" + path, "dest", "gcodes/" + local), Lane::motion,
            "Copying from USB...", [this, owned](json_object*, const std::string& error) {
        refresh_files_ = true;
        if (!error.empty()) return say(error);
        // The printer may have started something else while the file was copied.
        if (!state_.idle() || !command("server.files.start_local_print", json_object_get(owned.get()), Lane::motion,
                                       "Starting print...", "Print accepted")) {
            say("The file was copied, but the print could not start");
        }
    });
}

// Stops printing single objects while the others go on. Only takes names that the printer has reported.
bool Moonraker::skip_objects(const std::vector<std::string>& names)
{
    refusal_.clear();
    constexpr const char* allowed = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-";
    if (!state_.active() || names.empty()) return refuse();
    std::string code;
    for (const auto& name : names) {
        const bool known = std::any_of(state_.objects.begin(), state_.objects.end(),
                                       [&name](const PrintObject& object) { return object.name == name; });
        if (!known || name.size() > 128 || name.find_first_not_of(allowed) != std::string::npos) return refuse();
        code += (code.empty() ? "" : "\n") + ("EXCLUDE_OBJECT NAME=" + name);
    }
    const auto what = names.size() == 1 ? names.front() : std::to_string(names.size()) + " objects";
    return script(code, Lane::setting, "Skipping " + what + "...", "Skipped " + what);
}

// Deletes one file from the printer.
bool Moonraker::remove_file(const std::string& path)
{
    refusal_.clear();
    if (!state_.idle() || !is_job_file(path) || is_on_usb(path)) return refuse();
    return command("server.files.delete_file", json::object("path", "gcodes/" + path), Lane::setting, "Deleting...",
                   [this, path](json_object*, const std::string& error) {
        say(error.empty() ? "File deleted" : error);
        if (!error.empty()) return;
        state_.removed_file = path;
        refresh_files_ = true;
    });
}

// Deletes several files, and says how many of them could be removed. Each deletion starts the next one when it is
// answered.
bool Moonraker::remove_files(const std::vector<std::string>& paths)
{
    refusal_.clear();
    if (!state_.idle() || paths.empty()) return refuse();
    for (const auto& path : paths) {
        if (!is_job_file(path) || is_on_usb(path)) return refuse();
    }
    // One at a time: the printer rescans the directory after each.
    auto rest = std::make_shared<std::vector<std::string>>(paths);
    const auto count = paths.size();
    auto failed = std::make_shared<std::size_t>(0);
    auto next = std::make_shared<std::function<bool()>>();
    *next = [this, rest, count, failed, weak = std::weak_ptr<std::function<bool()>>(next)] {
        const auto path = rest->back();
        rest->pop_back();
        const bool sent = command("server.files.delete_file", json::object("path", "gcodes/" + path), Lane::setting, "Deleting...",
                       [this, rest, count, failed, next = weak.lock()](json_object*, const std::string& error) {
            if (!error.empty()) ++*failed;
            if (!rest->empty() && (*next)()) return;
            const auto removed = count - *failed - rest->size();
            say(removed == count ? std::to_string(count) + (count == 1 ? " file deleted" : " files deleted") :
                std::to_string(removed) + " of " + std::to_string(count) + " files deleted. " +
                (error.empty() ? "Try the others again" : error));
            refresh_files_ = true;
        });
        if (!sent) rest->push_back(path);
        return sent;
    };
    return (*next)();
}

// Deletes recordings, one after another.
bool Moonraker::remove_timelapses(std::vector<std::string> ids)
{
    refusal_.clear();
    if (ids.empty()) return refuse();
    const auto count = ids.size();
    return remove_next_timelapse(std::make_shared<std::vector<std::string>>(std::move(ids)), count);
}

// Deletes the last entry of `rest`, and goes on until none is left or one fails. `count` is how many there were at
// the beginning.
bool Moonraker::remove_next_timelapse(std::shared_ptr<std::vector<std::string>> rest, std::size_t count)
{
    auto* params = json::object("req_id", static_cast<int>(next_id_), "date_index", rest->back());
    return command("camera.delete_timelapse_instance", params, Lane::setting, "Deleting...",
                   [this, rest, count](json_object* result, const std::string& error) {
        const auto state = json::text(json::get(result, "state"));
        const bool removed = error.empty() && (state.empty() || state == "success");
        if (removed) rest->pop_back();
        if (removed && !rest->empty() && remove_next_timelapse(rest, count)) return;
        const auto done = count - rest->size();
        say(done == count ? std::to_string(count) + (count == 1 ? " video deleted" : " videos deleted") :
            std::to_string(done) + " of " + std::to_string(count) + " videos deleted. " + (error.empty() ? "Try the others again" : error));
        query(Query::timelapses);
    });
}

// Copies a file to the printer without printing it. The time in the name keeps it from replacing another file.
bool Moonraker::import_usb(const std::string& path)
{
    refusal_.clear();
    if (!state_.idle() || !is_job_file(path) || !is_on_usb(path)) return refuse();
    const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    auto* params = json::object("source", "gcodes/" + path,
                                "dest", "gcodes/From_Udisk_" + std::to_string(stamp) + "_" + file_name(path));
    return command("server.files.copy", params, Lane::setting, "Copying from USB...",
                   [this](json_object*, const std::string& error) {
        say(error.empty() ? "Copied to local storage" : error);
        refresh_files_ = true;
    });
}

// Bed temperature, print speed, part fan and light. Values are limited to what the printer allows.
bool Moonraker::set(Control control, int value)
{
    refusal_.clear();
    switch (control) {
    case Control::bed: return command("printer.control.bed_temp", json::object("temp", std::clamp(value, 0, 100)));
    case Control::speed: return command("printer.control.print_speed", json::object("percentage", std::clamp(value, 50, 150)));
    case Control::fan: return command("printer.control.main_fan", json::object("speed", std::clamp(value, 0, 100)));
    case Control::light:
        return command("printer.control.led", json::object("name", "cavity_led", "white", value ? 1 : 0, "sync", 0));
    }
    return false;
}

// The chamber fan, or one of the two fans in the top cover. The top cover does not allow a fan that works against its
// current mode.
bool Moonraker::accessory_fan(bool purifier, bool inner, int value)
{
    refusal_.clear();
    value = std::clamp(value, 0, 100);
    if (!purifier) return command("printer.control.generic_fan", json::object("name", "cavity_fan", "speed", value));
    if (state_.purifier != true) return refuse("The top cover is not connected");
    if (value > 0 && !inner && state_.purifier_mode == 3) {
        return refuse("The exhaust fan stays off while the chamber is kept warm");
    }
    if (value > 0 && inner && state_.purifier_mode == 1) {
        return refuse("The recirculation fan stays off while the chamber is cooled");
    }
    return command("printer.control.purifier", json::object("fan", inner ? "inner" : "exhaust", "speed", value));
}

// Starts counting the filter's working time from zero.
bool Moonraker::reset_filter()
{
    refusal_.clear();
    if (state_.purifier != true) return refuse("The top cover is not connected");
    return command("printer.control.purifier", json::object("fan", "inner", "work", 0), Lane::setting, "Saving...",
                   "Filter time was reset");
}

// Starts counting toolhead changes from zero.
bool Moonraker::reset_lubrication()
{
    refusal_.clear();
    if (!state_.idle()) return refuse();
    return script("RESET_EXTRUDER_MAINTENANCE_COUNT", Lane::setting, "Saving...", "Lubrication recorded");
}

// Changes one of the print preferences.
bool Moonraker::prefer(Preference field, bool value)
{
    refusal_.clear();
    constexpr const char* keys[]{"auto_replenish_filament", "replenish_ignore_color",
                                 "end_led_turn_off", "filament_entangle_detect"};
    return command("printer.print_task_config.set_print_preferences",
                   json::object(keys[static_cast<int>(field)], int{value}));
}

// Switches AI monitoring as a whole, or one of its detectors.
bool Moonraker::ai(int field, bool value)
{
    refusal_.clear();
    if (field < 0 || field > 3 || !state_.detector[field]) return refuse();
    constexpr const char* keys[]{"main_enable", "noodle_enable", "clean_bed_enable", "wraphead_enable"};
    return command("printer.defect_detection.config", json::object(keys[field], int{value}));
}

// Sets how easily a detector reacts.
bool Moonraker::sensitivity(Detector detector, const std::string& level)
{
    refusal_.clear();
    const bool medium = detector == Detector::nozzle_clump || detector == Detector::entangle;
    if (level != "low" && level != "high" && !(medium && level == "medium")) return refuse();
    if (detector == Detector::entangle) {
        return command("printer.print_task_config.set_print_preferences", json::object("filament_entangle_sen", level));
    }
    constexpr const char* keys[]{"noodle_sensitivity", "clean_bed_sensitivity", "wraphead_sensitivity"};
    return command("printer.defect_detection.config", json::object(keys[static_cast<int>(detector)], level));
}

// Whether a feeder pulls filament in by itself.
bool Moonraker::auto_loading(int tool, bool on)
{
    refusal_.clear();
    if (!valid_tool(tool) || !state_.idle()) return refuse();
    if (state_.feeders[tool].present != true) return refuse("No feeder detected for this toolhead");
    return script("AUTO_FEEDING EXTRUDER=" + std::to_string(tool) + " AUTO=" + (on ? "1" : "0"), Lane::setting);
}

// Whether the result of the motor calibration is used.
bool Moonraker::compensate_motors(bool on)
{
    refusal_.clear();
    if (!state_.idle()) return refuse();
    return script(std::string("PHASE_STEPPING_AUTO_ENABLE ENABLE=") + (on ? "1" : "0"), Lane::setting);
}

// Ends every connection from the local network.
bool Moonraker::disconnect_clients()
{
    refusal_.clear();
    return command("server.client_manager.disconnect_all", nullptr, Lane::setting, "Disconnecting...",
                   [this](json_object*, const std::string& error) {
        say(error.empty() ? "Clients disconnected" : error);
        query(Query::account);
    });
}

// The request leaves the queue once the answer is on its way.
bool Moonraker::answer_access(bool approve)
{
    refusal_.clear();
    if (state_.access_requests.empty()) return refuse();
    const auto request = state_.access_requests.front();
    auto* params = json::object("clientid", request.client);
    json::put(params, "app_id", request.app);
    json::put(params, "approve", int{approve});
    const bool sent = command("server.client_manager.approve", params, Lane::setting, "", [this, approve](json_object*, const std::string& error) {
        say(!error.empty() ? error : approve ? "Access allowed" : "Access refused");
        query(Query::account);
    });
    if (sent) state_.access_requests.erase(state_.access_requests.begin());
    return sent;
}

// Removes a problem from the printer's message list, and reads the list again.
bool Moonraker::clear_message(const DeviceMessage& message)
{
    refusal_.clear();
    auto* params = json::object("id", message.module, "index", message.index, "code", message.code);
    return command("server.exception.clear", params, Lane::setting, "", [this](json_object*, const std::string& error) {
        if (!error.empty()) say(error);
        query(Query::messages);
    });
}

// Only the pop-up is done with.
void Moonraker::dismiss_alert()
{
    if (!state_.alerts.empty()) state_.alerts.erase(state_.alerts.begin());
}

// Switches between the local network and the cloud.
bool Moonraker::change_lan(bool lan)
{
    refusal_.clear();
    if (!state_.idle() || !state_.lan_mode) return refuse();
    return command("server.client_manager.set_link_mode", json::object("link_mode", int{lan}), Lane::setting,
                   "Changing link mode...", [this](json_object*, const std::string& error) {
        say(error.empty() ? "Link mode changed" : error);
        query(Query::account);
    });
}

// Changes the name that the printer shows on the network and in the app.
bool Moonraker::rename_device(const std::string& name)
{
    refusal_.clear();
    if (name.empty() || name.size() > 128 || name.find_first_of("\r\n") != std::string::npos) {
        return refuse("Enter a printer name");
    }
    return command("machine.set_device_name", json::object("name", name), Lane::setting, "Saving name...",
                   [this](json_object* result, const std::string& error) {
        const bool saved = error.empty() && json::text(json::get(result, "state")) == "success";
        say(saved ? "Device name saved" : error.empty() ? "Could not change device name" : error);
        query(Query::machine);
    });
}

// Tells the printer which nozzle was installed.
bool Moonraker::set_nozzle(int tool, double diameter, bool high_flow)
{
    refusal_.clear();
    if (!state_.idle() || !valid_tool(tool) ||
        (diameter != 0.2 && diameter != 0.4 && diameter != 0.6 && diameter != 0.8)) return refuse();
    return command("printer.control.nozzle_properties",
                   json::object("volume_type", high_flow ? "high_flow" : "standard", "extruder", tool,
                                "diameter", diameter));
}

// Installs a firmware file.
bool Moonraker::install_update_file(const std::string& path)
{
    refusal_.clear();
    if (!state_.idle()) return refuse("Wait until the printer is idle");
    if (path.empty() || path.front() != '/') return refuse();
    return command("system.upgrade", json::object("req_id", static_cast<int>(next_id_), "type", "local", "filepath", path),
                   Lane::motion, "Starting the update...", "The update has started.");
}

// Only goes from idle to updating and back, so that it never disturbs another mode.
bool Moonraker::mark_updating(bool on)
{
    refusal_.clear();
    if (state_.machine_state != (on ? MachineState::idle : MachineState::upgrading)) return refuse();
    // Not in the motion lane, because the update itself may still hold it.
    return command("printer.gcode.script", json::object("script", on ? "SET_MAIN_STATE MAIN_STATE=6 ACTION=0"
                                                                     : "SET_MAIN_STATE MAIN_STATE=0 ACTION=0"),
                   Lane::urgent, "", [](json_object*, const std::string&) {});
}

// The printer leaves this mode by itself when it restarts.
bool Moonraker::maintenance_mode(bool on)
{
    refusal_.clear();
    if (!state_.idle()) return refuse();
    return script(std::string("SET_MAINTENANCE_MODE VALUE=") + (on ? "1" : "0"), Lane::setting, "Saving...",
                  on ? "Maintenance mode is on" : "Maintenance mode is off");
}

// The nozzle that is printing must not get cold. All others may.
int Moonraker::minimum_tool_temperature(int tool) const
{
    const bool in_use = state_.active() && !state_.paused() && state_.is_active_tool(tool);
    return in_use ? minimum_printing_temperature : 0;
}

// Sets the target temperature, within what is safe now. 0 switches the heater off.
bool Moonraker::heat_tool(int tool, int temperature)
{
    refusal_.clear();
    if (!valid_tool(tool) || !(state_.idle() || state_.active())) return refuse();
    const int target = std::clamp(temperature, minimum_tool_temperature(tool), maximum_nozzle_temperature);
    return command("printer.control.extruder_temp", json::object("temp", target, "index", tool, "map", 0));
}

// The targets come back as 0 with the next status.
bool Moonraker::turn_off_heaters()
{
    refusal_.clear();
    if (!state_.idle()) return refuse();
    return script("TURN_OFF_HEATERS", Lane::setting, "Turning the heaters off...", "Heaters are off");
}

// Picks up a toolhead, or puts it back into its dock.
bool Moonraker::tool_action(int tool, bool attach)
{
    refusal_.clear();
    if (!state_.idle() || !valid_tool(tool)) return refuse();
    if (state_.homed.find('x') == std::string::npos || state_.homed.find('y') == std::string::npos) {
        return refuse("Home the X and Y axes first");
    }
    if (attach) return script("T" + std::to_string(tool) + " A0", Lane::motion, "Picking up toolhead...");
    if (!state_.is_active_tool(tool)) return refuse("This toolhead is not attached");
    return script(tool ? "PARK_EXTRUDER" + std::to_string(tool) : "PARK_EXTRUDER", Lane::motion, "Parking toolhead...");
}

// Pushes filament out, or pulls it back.
bool Moonraker::extrude(int tool, bool retract)
{
    refusal_.clear();
    if (!state_.can_handle_filament() || !valid_tool(tool)) return refuse();
    if (!state_.is_active_tool(tool)) return refuse("Attach this toolhead first");
    if (state_.tools[tool].can_extrude != true) return refuse("Heat the nozzle first");
    if (!retract) return script("CONTROL_EXTRUDE_ACTION", Lane::motion, "Extruding...");
    // The full action melts and shapes the tip first. Straight after another retraction that is already done.
    const auto now = Clock::now();
    const bool again = retracted_at_[tool] && now - *retracted_at_[tool] <= std::chrono::seconds(30);
    const bool sent = script(again ? "CONTROL_RETRACT_ACTION ONLY_RETRACT=1" : "CONTROL_RETRACT_ACTION", Lane::motion,
                             "Retracting...");
    if (sent) retracted_at_[tool] = now;
    return sent;
}

// The macro belongs to SpoolLink. It reads the tag at the toolhead by itself.
bool Moonraker::assign_spool(int tool, int id)
{
    refusal_.clear();
    if (!valid_tool(tool) || id < 0 || !state_.spoolman.can_link() || !(state_.idle() || state_.active())) return refuse();
    if (state_.active() && !state_.paused() && state_.is_active_tool(tool)) {
        return refuse("This toolhead is printing. Pause the print first");
    }
    if (link_) return refuse("The last change is not finished yet");
    const auto& slot = state_.filament[tool];
    if (!id && !slot.spool) return refuse("This toolhead has no spool");
    const PendingLink link{tool, id, slot.tag, Clock::now() + link_timeout, {}};
    const auto code = "SET_SPOOL_ID CHANNEL=" + std::to_string(tool) + " SPOOL_ID=" + std::to_string(id);
    if (!command("printer.gcode.script", json::object("script", code), Lane::setting, id ? "Setting spool..." : "Removing spool...",
                 Reply([this](json_object*, const std::string& error) {
        if (error.empty()) return;
        link_.reset();
        say(error);
    }))) return false;
    link_ = link;
    return true;
}

// The command returns before the tags are read. The result comes with the status.
bool Moonraker::read_tags(const std::vector<int>& tools)
{
    refusal_.clear();
    if (tools.empty() || !std::all_of(tools.begin(), tools.end(), valid_tool) || !state_.spoolman.can_link()) return refuse();
    if (state_.active() && !state_.paused()) return refuse("Pause the print to read tags");
    if (!state_.can_handle_filament()) return refuse();
    const auto reading = [](const FilamentState& slot) { return slot.tag_read == TagRead::reading; };
    if (link_ || std::any_of(state_.filament.begin(), state_.filament.end(), reading)) return refuse("The last change is not finished yet");
    std::string code;
    for (const int tool : tools) code += (code.empty() ? "" : "\n") + ("FILAMENT_DT_UPDATE CHANNEL=" + std::to_string(tool));
    if (!command("printer.gcode.script", json::object("script", code), Lane::setting, tools.size() > 1 ? "Reading tags..." : "Reading tag...",
                 Reply([this](json_object*, const std::string& error) {
        if (error.empty()) return;
        for (const int tool : tag_request_) state_.filament[tool].tag_read = TagRead::none;
        tag_request_.clear();
        say(error);
    }))) return false;
    for (const int tool : tools) {
        state_.filament[tool].tag_read = TagRead::reading;
        auto& reader = tag_readers_[tool];
        reader.started = reader.finished = false;
        reader.deadline = Clock::now() + tag_timeout;
    }
    tag_request_ = tools;
    return true;
}

// The new number comes back as an event.
bool Moonraker::activate_spool(int id)
{
    refusal_.clear();
    if (id <= 0 || !state_.spoolman.available) return refuse();
    return command("server.spoolman.post_spool_id", json::object("spool_id", id), Lane::setting, "Setting spool...", "Spool set");
}

// Tells the printer what is loaded. Only sends what has changed.
bool Moonraker::filament_profile(int tool, const Profile& profile)
{
    refusal_.clear();
    if (!valid_tool(tool) || profile.material.empty() || !(state_.idle() || state_.active())) return refuse();
    const auto& slot = state_.filament[tool];
    if (slot.official) return refuse("This spool was read from its tag and cannot be edited");
    std::string changes;
    if (profile.material != slot.material || profile.vendor != slot.vendor || profile.subtype != slot.subtype) {
        changes += " VENDOR=" + quoted(profile.vendor) + " FILAMENT_TYPE=" + quoted(profile.material) +
                   " FILAMENT_SUBTYPE=" + quoted(profile.subtype);
    }
    if (slot.color != profile.color) {
        char color[10];
        std::snprintf(color, sizeof color, "%06XFF", profile.color & 0xffffff);
        changes += std::string(" FILAMENT_COLOR_RGBA=") + color;
    }
    if (changes.empty()) return refuse("Nothing to save");
    return script("SET_PRINT_FILAMENT_CONFIG CONFIG_EXTRUDER=" + std::to_string(tool) + changes, Lane::setting,
                  "Saving profile...", "Profile saved");
}

// Checks every chosen toolhead first, then puts the steps for all of them into one sequence.
bool Moonraker::feeder(std::vector<int> tools, bool unload)
{
    refusal_.clear();
    if (!state_.can_handle_filament() || tools.empty()) return refuse();
    for (const int tool : tools) {
        if (!valid_tool(tool)) return refuse();
        const auto name = "Toolhead " + std::to_string(tool + 1);
        const auto& feeder = state_.feeders[tool];
        if (feeder.present != true) return refuse(name + ": no feeder detected");
        if (unload) continue;
        const auto& material = state_.filament[tool].material;
        if (feeder.automatic != true) return refuse(name + ": automatic loading is off");
        if (material.empty() || material == "NONE") return refuse(name + ": set the filament profile first");
    }
    Sequence sequence{};
    sequence.kind = unload ? Sequence::Kind::unload : Sequence::Kind::load;
    std::string begin;
    for (const int tool : tools) begin += "SET_FILAMENT_SENSOR SENSOR=e" + std::to_string(tool) + "_filament ENABLE=1\n";
    begin += "AUTO_FEEDING_BATCH ACTION=START";
    sequence.steps.push_back({"", begin});
    for (std::size_t item = 0; item < tools.size(); ++item) {
        const auto number = std::to_string(tools[item]);
        const auto label = " toolhead " + std::to_string(tools[item] + 1);
        const auto act = "AUTO_FEEDING_BATCH ACTION=DOING EXTRUDER=" + number;
        // The next toolhead heats while this one is worked on.
        const auto ahead = item + 1 < tools.size() ? " NEXT_EXTRUDER=" + std::to_string(tools[item + 1]) : std::string();
        if (!unload) {
            sequence.steps.push_back({"Loading" + label, act + ahead + " LOAD=1", "", item});
            continue;
        }
        // Heating and unloading are separate, so that the job can be stopped or handed over between them.
        sequence.steps.push_back({"Heating" + label, act + ahead + " STAGE=prepare UNLOAD=1", act + " STAGE=cancel UNLOAD=1", item});
        sequence.steps.push_back({"Unloading" + label, act + ahead + " STAGE=doing UNLOAD=1", "", item, true});
    }
    // Until the batch is stopped the firmware refuses to start or resume a print, so this step
    // runs after a failure too.
    sequence.cleanup = Step{"", "AUTO_FEEDING_BATCH ACTION=STOP"};
    sequence.success = unload ? "Filament unloaded" : "Filament loaded";
    if (lane_busy(Lane::motion, "")) return refuse("The printer is still working on the last request");
    state_.feeding = {FeedingJob::State::running, unload, std::move(tools), 0, {}};
    return run(std::move(sequence));
}

// Stops after the current step.
bool Moonraker::cancel_feeder()
{
    refusal_.clear();
    if (!state_.feeding.active() || state_.feeding.state == FeedingJob::State::stopping) return refuse();
    cancel_sequence();
    return true;
}

// Ends the wait for the user.
bool Moonraker::continue_feeder()
{
    refusal_.clear();
    if (!sequence_ || state_.feeding.state != FeedingJob::State::waiting_for_hand) return refuse();
    sequence_->hand_deadline.reset();
    next_step();
    return true;
}

// Forgets the result, unless the job is still running.
void Moonraker::dismiss_feeder()
{
    if (!state_.feeding.active()) state_.feeding = {};
}

// One stage of loading by hand.
bool Moonraker::feed(int tool, ManualFeed stage)
{
    refusal_.clear();
    const bool available = state_.can_handle_filament() || (state_.ready && state_.machine_state == MachineState::manual_loading);
    if (!available || !valid_tool(tool)) return refuse();
    constexpr const char* stages[]{"prepare", "extrude", "flush", "finish", "cancel"};
    constexpr const char* labels[]{"Preparing...", "Extruding...", "Purging...", "Finishing...", "Stopping..."};
    constexpr const char* results[]{"Ready for the filament", "Extruded", "Purged", "Filament loaded", "Loading stopped"};
    const auto index = static_cast<int>(stage);
    return script("MANUAL_FEEDING EXTRUDER=" + std::to_string(tool) + " STAGE=" + stages[index], Lane::motion, labels[index],
                  results[index]);
}

// Frees a feeder that holds on to its filament.
bool Moonraker::release_feeder(int tool)
{
    refusal_.clear();
    if (!state_.idle() || !valid_tool(tool)) return refuse();
    if (state_.feeders[tool].present != true) return refuse("No feeder detected for this toolhead");
    return script("FEED_HANG_NEUTRAL EXTRUDER=" + std::to_string(tool), Lane::motion, "Releasing the feeder...",
                  "The feeder is in its neutral position");
}

// Finds the home position of X and Y, or of all axes.
bool Moonraker::home_axes(bool xy)
{
    refusal_.clear();
    if (!state_.idle()) return refuse();
    return script(xy ? "G28 X Y" : "G28", Lane::motion, "Homing...", "Homed");
}

// Moves one axis a little. Stays within the limits as long as the position is known.
bool Moonraker::jog(int axis, double distance)
{
    refusal_.clear();
    if (!state_.idle() || axis < 0 || axis > 2 || !state_.position || !state_.axis_min || !state_.axis_max ||
        !std::isfinite(distance) || distance == 0 || std::abs(distance) > 10) return refuse();
    if (state_.homed.find("xyz"[axis]) == std::string::npos) {
        if (axis != 2) return refuse("Home this axis first");
        char code[48];
        std::snprintf(code, sizeof code, "UNHOMED_Z_MOVE DISTANCE=%.2f", distance);
        return script(code, Lane::motion, "Moving...");
    }
    const double target = (*state_.position)[axis] + distance;
    if (target < (*state_.axis_min)[axis] || target > (*state_.axis_max)[axis]) return refuse("The axis limit is reached");
    char code[160];
    std::snprintf(code, sizeof code,
                  "SAVE_GCODE_STATE NAME=U1_GUI_JOG\nG91\nG1 %c%.2f F%d\nM400\nRESTORE_GCODE_STATE NAME=U1_GUI_JOG",
                  "XYZ"[axis], distance, axis == 2 ? 600 : 1800);
    return script(code, Lane::motion, "Moving...");
}
