// Values as text, in the way all pages show them.

#pragma once

#include "printer/job_file.hpp"
#include "printer/state.hpp"

#include <optional>
#include <string>

// "57%" or "--"
inline std::string reading(std::optional<int> value, const char* unit)
{
    return value ? std::to_string(*value) + unit : "--";
}

// "On", "Off", or "--" while it is not known.
inline std::string on_off(std::optional<bool> value)
{
    return value ? (*value ? "On" : "Off") : "--";
}

// Toolheads are counted from 1 on the screen.
inline std::string tool_title(int tool) { return "Toolhead " + std::to_string(tool + 1); }

// The toolhead that is on the carriage or on its way there, or -1.
inline int shown_tool(const PrinterState& state)
{
    if (const int moving = state.moving_tool(); moving >= 0) return moving;
    for (int tool = 0; tool < tool_count; ++tool) {
        if (state.is_active_tool(tool)) return tool;
    }
    return -1;
}

// "2 h 05 min" or "40 min"
inline std::string duration(int seconds)
{
    const int minutes = seconds / 60;
    if (minutes < 60) return std::to_string(minutes) + " min";
    const auto rest = std::to_string(minutes % 60);
    return std::to_string(minutes / 60) + " h " + (rest.size() < 2 ? "0" : "") + rest + " min";
}

// "PLA Silk", or "--" when nothing is set.
inline std::string filament_name(const FilamentState& filament)
{
    if (filament.material.empty() || filament.material == "NONE") return "--";
    const bool plain = filament.subtype.empty() || filament.subtype == "NONE" || filament.subtype == filament.material;
    return plain ? filament.material : filament.material + " " + filament.subtype;
}

// The sensitivity of a detector.
inline std::string level_name(const std::string& level)
{
    return level == "low" ? "Low" : level == "medium" ? "Medium" : level == "high" ? "High" : "--";
}

// The name of a file without ".gcode", which says nothing new here.
inline std::string file_title(const std::string& path)
{
    const auto name = file_name(path);
    const auto extension = file_extension(path);
    return extension == ".gcode" ? name.substr(0, name.size() - extension.size()) : name;
}
