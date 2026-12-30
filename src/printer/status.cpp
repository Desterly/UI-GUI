// Copies Klipper's status updates into PrinterState. Updates only contain what has changed, so a field that is
// missing keeps its value.

#include "printer/moonraker.hpp"

#include "util/json.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>

namespace {
using json::get;

// Takes over a value if there is one.
template<class T>
void update(std::optional<T>& target, std::optional<T> value)
{
    if (value) target = value;
}

// Texts are taken over even when they are empty.
void update(std::string& target, json_object* value)
{
    if (value) target = json::text(value);
}

// A position needs all three coordinates.
void update(std::optional<std::array<double, 3>>& target, json_object* array)
{
    const auto x = json::number(json::at(array, 0));
    const auto y = json::number(json::at(array, 1));
    const auto z = json::number(json::at(array, 2));
    if (x && y && z) target = {*x, *y, *z};
}

// The corners of an object on the build plate. Very detailed outlines are cut short.
std::vector<std::array<float, 2>> read_outline(json_object* polygon)
{
    std::vector<std::array<float, 2>> outline;
    for (std::size_t index = 0; index < std::min<std::size_t>(json::size(polygon), 200); ++index) {
        const auto x = json::number(json::at(json::at(polygon, index), 0));
        const auto y = json::number(json::at(json::at(polygon, index), 1));
        if (x && y) outline.push_back({static_cast<float>(*x), static_cast<float>(*y)});
    }
    return outline;
}

// The settings of the last print, for printing it again.
LastJobOptions read_last_options(json_object* info)
{
    LastJobOptions result;
    for (std::size_t slot = 0; slot < result.mapping.size(); ++slot) {
        const int tool = json::integer(json::at(get(info, "extruder_map_table"), slot)).value_or(-1);
        result.mapping[slot] = tool >= 0 && tool < tool_count ? tool : -1;
    }
    for (int tool = 0; tool < tool_count; ++tool) {
        result.used[tool] = json::flag(json::at(get(info, "extruders_used"), tool)).value_or(false);
        result.flow_tools[tool] = json::flag(json::at(get(info, "flow_calib_extruders"), tool)).value_or(false);
        result.unload[tool] = json::flag(json::at(get(info, "end_unload_filament"), tool)).value_or(false);
    }
    result.level = json::flag(get(info, "auto_bed_leveling")).value_or(false);
    result.flow = json::flag(get(info, "flow_calibrate")).value_or(false);
    result.timelapse = json::flag(get(info, "time_lapse_camera")).value_or(false);
    return result;
}

// Reads a color that arrives either as a number or as hexadecimal text.
std::optional<uint32_t> rgb(json_object* value)
{
    if (json_object_is_type(value, json_type_int)) {
        // Klipper exposes its numeric representation as AARRGGBB.
        const auto encoded = json_object_get_int64(value);
        if (encoded < 0 || encoded > UINT32_MAX) return {};
        return static_cast<uint32_t>(encoded) & 0xffffff;
    }
    // String representations are RRGGBB or RRGGBBAA.
    const auto hex = json::text(value);
    if (hex.size() != 6 && hex.size() != 8) return {};
    uint32_t decoded = 0;
    const auto* end = hex.data() + hex.size();
    const auto result = std::from_chars(hex.data(), end, decoded, 16);
    if (result.ec != std::errc{} || result.ptr != end) return {};
    return hex.size() == 8 ? decoded >> 8 : decoded;
}

// A tag's number is a list of bytes. Without a tag it is 0, or a list of zeros.
std::string tag_number(json_object* bytes)
{
    std::string result;
    bool present = false;
    for (std::size_t index = 0; index < std::min<std::size_t>(json::size(bytes), 16); ++index) {
        const int byte = json::integer(json::at(bytes, index)).value_or(0) & 255;
        char digits[3];
        std::snprintf(digits, sizeof digits, "%02X", byte);
        result += digits;
        present = present || byte;
    }
    return present ? result : "";
}

// One toolhead's entry in the lists that describe the loaded filaments.
void update_filament(FilamentState& slot, json_object* config, std::size_t index)
{
    if (auto* types = get(config, "filament_type")) slot.material = json::text(json::at(types, index));
    if (auto* vendors = get(config, "filament_vendor")) slot.vendor = json::text(json::at(vendors, index));
    if (auto* subtypes = get(config, "filament_sub_type")) slot.subtype = json::text(json::at(subtypes, index));
    if (auto* official = get(config, "filament_official")) {
        slot.official = json::flag(json::at(official, index)).value_or(false);
    }
    if (auto* soft = get(config, "filament_soft")) slot.soft = json::flag(json::at(soft, index)).value_or(false);
    if (auto* spools = get(config, "filament_spool_id")) slot.spool = json::integer(json::at(spools, index)).value_or(0);
    if (auto* loaded = get(config, "filament_exist")) slot.loaded = json::flag(json::at(loaded, index));
    auto* colors = get(config, "filament_color");
    auto* fallback = get(config, "filament_color_rgba");
    if (colors || fallback) {
        slot.color = rgb(json::at(colors, index));
        if (!slot.color) slot.color = rgb(json::at(fallback, index));
        // A color-only update replaces any previously shown bands.
        slot.band_count = 0;
    }
    if (auto* multicolor = get(config, "filament_color_multi")) {
        slot.band_count = 0;
        auto* bands = get(json::at(multicolor, index), "colors");
        for (std::size_t band = 0; band < std::min(slot.bands.size(), json::size(bands)); ++band) {
            if (const auto color = rgb(json::at(bands, band))) slot.bands[slot.band_count++] = *color;
        }
    }
}
}

// Goes through one update, area by area.
void Moonraker::update_status(json_object* status)
{
    update_job(status);
    update_motion(status);
    update_tools(status);
    update_accessories(status);
    update_calibration(status);
}

// The print itself, its objects, the preferences that affect it, and AI monitoring.
void Moonraker::update_job(json_object* status)
{
    auto* print = get(status, "print_stats");
    auto* info = get(print, "info");
    auto* sdcard = get(status, "virtual_sdcard");
    auto* machine = get(status, "machine_state_manager");
    update(state_.job, get(print, "state"));
    update(state_.filename, get(print, "filename"));
    update(state_.progress, json::integer(get(sdcard, "progress"), 100));
    update(state_.recovery, json::flag(get(sdcard, "pl_env_valid")));
    update(state_.elapsed, json::integer(get(print, "print_duration")));
    update(state_.layer, json::integer(get(info, "current_layer")));
    update(state_.total_layers, json::integer(get(info, "total_layer")));
    update(state_.action_code, json::integer(get(machine, "action_code")));
    update(state_.maintenance_mode, json::flag(get(machine, "maintenance_mode")));
    if (const auto value = json::integer(get(machine, "main_state"))) {
        state_.machine_state = static_cast<MachineState>(*value);
    }
    auto* exclusion = get(status, "exclude_object");
    if (auto* list = get(exclusion, "objects")) {
        state_.objects.clear();
        for (std::size_t index = 0; index < std::min<std::size_t>(json::size(list), 300); ++index) {
            auto* object = json::at(list, index);
            auto name = json::text(get(object, "name"));
            if (!name.empty()) state_.objects.push_back({std::move(name), read_outline(get(object, "polygon"))});
        }
    }
    if (auto* list = get(exclusion, "excluded_objects")) {
        state_.excluded.clear();
        for (std::size_t index = 0; index < json::size(list); ++index) {
            state_.excluded.push_back(json::text(json::at(list, index)));
        }
    }
    // Null between objects.
    json_object* current = nullptr;
    if (json_object_object_get_ex(exclusion, "current_object", &current)) state_.current_object = json::text(current);
    auto* task = get(status, "print_task_config");
    if (auto* last = get(task, "reprint_info")) state_.last_options = read_last_options(last);
    constexpr const char* preferences[]{"auto_replenish_filament", "replenish_ignore_color",
                                        "end_led_turn_off", "filament_entangle_detect"};
    for (std::size_t index = 0; index < state_.preferences.size(); ++index) {
        update(state_.preferences[index], json::flag(get(task, preferences[index])));
    }
    update(state_.sensitivity[static_cast<int>(Detector::entangle)], get(task, "filament_entangle_sen"));
    update(state_.recording, json::flag(get(get(status, "timelapse"), "is_active")));
    auto* detector = get(status, "defect_detection");
    update(state_.detector[0], json::flag(get(detector, "main_enable")));
    update(state_.detector[1], json::flag(get(get(detector, "noodle"), "enable")));
    update(state_.detector[2], json::flag(get(get(detector, "clean_bed"), "enable")));
    update(state_.detector[3], json::flag(get(get(detector, "wraphead"), "enable")));
    constexpr const char* parts[]{"noodle", "clean_bed", "wraphead"};
    for (int index = 0; index < 3; ++index) update(state_.sensitivity[index], get(get(detector, parts[index]), "sensitivity"));
}

// Position, limits, homing and speed.
void Moonraker::update_motion(json_object* status)
{
    auto* toolhead = get(status, "toolhead");
    update(state_.homed, get(toolhead, "homed_axes"));
    update(state_.active_tool, get(toolhead, "extruder"));
    update(state_.position, get(toolhead, "position"));
    update(state_.axis_min, get(toolhead, "axis_minimum"));
    update(state_.axis_max, get(toolhead, "axis_maximum"));
    update(state_.speed, json::integer(get(get(status, "gcode_move"), "speed_factor"), 100));
}

// Heaters, nozzles, places, feeders and filaments of the four toolheads.
void Moonraker::update_tools(json_object* status)
{
    auto* task = get(status, "print_task_config");
    auto* detector = get(status, "filament_detect");
    auto* tags = get(detector, "info");
    bool new_spool = false;
    for (int index = 0; index < tool_count; ++index) {
        const auto number = std::to_string(index);
        auto& tool = state_.tools[index];
        auto* extruder = get(status, extruder_name(index).c_str());
        update(tool.temperature, json::integer(get(extruder, "temperature")));
        update(tool.target, json::integer(get(extruder, "target")));
        update(tool.can_extrude, json::flag(get(extruder, "can_extrude")));
        tool.moving = json::flag(get(extruder, "activating_move")).value_or(tool.moving);
        if (const auto place = json::text(get(extruder, "state")); !place.empty()) {
            tool.place = place == "PARKED" ? ToolState::Place::dock :
                         place == "ACTIVATE" ? ToolState::Place::carriage : ToolState::Place::lost;
        }
        update(tool.pickups, json::integer(get(extruder, "switch_count")));
        update(tool.serviced_pickups, json::integer(get(extruder, "last_maintenance_count")));
        update(tool.nozzle_type, get(extruder, "nozzle_volume_type"));
        if (const auto mm = json::number(get(extruder, "nozzle_diameter")); mm && *mm > 0 && *mm <= 2) {
            tool.nozzle_diameter = mm;
        }
        const auto sensor = "filament_motion_sensor e" + number + "_filament";
        update(tool.filament, json::flag(get(get(status, sensor.c_str()), "filament_detected")));

        // The feeder modules name their channels extruder0 to extruder3.
        auto& feeder = state_.feeders[index];
        for (const char* side : {"filament_feed left", "filament_feed right"}) {
            auto* channel = get(get(status, side), ("extruder" + number).c_str());
            update(feeder.present, json::flag(get(channel, "module_exist")));
            if (const auto disabled = json::flag(get(channel, "disable_auto"))) feeder.automatic = !*disabled;
            update(feeder.error, get(channel, "channel_error"));
            update(feeder.step, get(channel, "channel_state"));
        }
        const int spool = state_.filament[index].spool;
        update_filament(state_.filament[index], task, index);
        if (tags) state_.filament[index].tag = tag_number(get(json::at(tags, index), "CARD_UID"));
        update_tag_reader(index, detector);
        new_spool = new_spool || state_.filament[index].spool != spool;
    }
    if (new_spool) refresh_spools();
}

// The bed, the fans, the chamber, the top cover and the light.
void Moonraker::update_accessories(json_object* status)
{
    auto* bed = get(status, "heater_bed");
    auto* purifier = get(status, "purifier");
    update(state_.bed, json::integer(get(bed, "temperature")));
    update(state_.bed_target, json::integer(get(bed, "target")));
    update(state_.chamber, json::integer(get(get(status, "temperature_sensor cavity"), "temperature")));
    update(state_.fan, json::integer(get(get(status, "fan"), "speed"), 100));
    update(state_.assist_fan, json::integer(get(get(status, "fan_generic cavity_fan"), "speed"), 100));
    update(state_.purifier, json::flag(get(purifier, "power_detected")));
    update(state_.purifier_mode, json::integer(get(purifier, "mode")));
    update(state_.purifier_inner, json::integer(get(get(purifier, "inner_fan"), "speed"), 100));
    update(state_.purifier_exhaust, json::integer(get(get(purifier, "exhaust_fan"), "speed"), 100));
    update(state_.filter_seconds, json::integer(get(purifier, "inner_fan_work_time")));
    update(state_.chamber_limit, json::integer(get(purifier, "critical_chamber_temp")));
    if (auto* pixels = get(get(status, "led cavity_led"), "color_data")) {
        bool on = false;
        for (std::size_t pixel = 0; pixel < json::size(pixels); ++pixel) {
            auto* channels = json::at(pixels, pixel);
            for (std::size_t channel = 0; channel < json::size(channels); ++channel) {
                on = on || json::number(json::at(channels, channel)).value_or(0) > 0;
            }
        }
        state_.light = on;
    }
}

// The progress of bed leveling, screw leveling and the offset calibration.
void Moonraker::update_calibration(json_object* status)
{
    auto* mesh = get(get(status, "bed_mesh"), "progress");
    update(state_.bed_probe_state, get(mesh, "probe_state"));
    update(state_.bed_point, json::integer(get(mesh, "current_point")));
    update(state_.bed_points, json::integer(get(mesh, "total_points")));
    update(state_.bed_preheat_left, json::integer(get(mesh, "preheat_remaining_time")));
    auto* motors = get(status, "stepper_resonance_calibrate");
    if (!json::text(get(motors, "state")).empty()) state_.motor_calibration = true;
    update(state_.motor_compensation, json::flag(get(motors, "auto_enable")));

    auto* screws = get(status, "auto_screws_tilt_adjust");
    update(state_.screw_step, get(screws, "probe_step"));
    update(state_.screw_point, json::integer(get(screws, "current_point")));
    update(state_.screw_adjust, json::number(get(screws, "need_adjusted_z")));

    auto* offset = get(status, "extruder_offset_calibration");
    update(state_.offset_step, get(offset, "calibration_step"));
    state_.offset_homed = json::flag(get(offset, "is_prehoming")).value_or(state_.offset_homed);
    state_.offset_plate_ok = json::flag(get(offset, "bed_plate_check")).value_or(state_.offset_plate_ok);
    for (int index = 0; index < tool_count; ++index) {
        auto& tool = state_.offset_tools[index];
        const auto name = extruder_name(index);
        tool.clean = json::flag(get(offset, (name + "_nozzle_clean").c_str())).value_or(tool.clean);
        // A null result means the tool has not been measured, so look for the key itself.
        json_object* probe = nullptr;
        if (offset && json_object_object_get_ex(offset, (name + "_last_xyz_result").c_str(), &probe)) {
            tool.probed = json::size(probe) >= 3;
        }
    }
}
