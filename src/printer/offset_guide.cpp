// Works out the next step of the toolhead offset calibration.

#include "printer/offset_guide.hpp"

#include <algorithm>

namespace {
// Whether `text` ends with `suffix`.
bool ends_with(const std::string& text, const std::string& suffix)
{
    return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// The name of a toolhead within a sentence.
std::string tool_label(int tool) { return "toolhead " + std::to_string(tool + 1); }
}

// Checks the cases from the most to the least specific: finished, busy, homing failed, waiting for the user, cleaning
// skipped, a nozzle still dirty, and otherwise ready to measure.
OffsetGuide offset_guide(const PrinterState& state)
{
    using Next = OffsetGuide::Next;
    const auto& step = state.offset_step;
    if (step == "save_result_completed") return {Next::finished, 0, "Offsets measured and saved"};

    const bool running = step == "ready" || step == "prehoming" || step == "plate_detecting" ||
                         ends_with(step, "_heating") || ends_with(step, "_auto_cleaning") ||
                         ends_with(step, "_wait_cooling") || ends_with(step, "_calibrating");
    if (state.busy || running) {
        const auto current = phase(state);
        return {Next::wait, 0, !current.empty() ? current : ends_with(step, "_heating") ? "Heating nozzle" : "Working"};
    }
    if (!state.offset_homed) return {Next::failed, 0, "Homing did not finish. Exit and start again."};

    const auto& tools = state.offset_tools;
    for (int tool = 0; tool < tool_count; ++tool) {
        const bool waiting = step == extruder_name(tool) + "_nozzle_clean";
        // After a failed cool-down the last cleaned toolhead is the one to repeat.
        const bool retry = step == "wait_cooling_failed" && tools[tool].clean &&
                           (tool + 1 == tool_count || !tools[tool + 1].clean);
        if ((waiting && tools[tool].clean) || retry) {
            return {Next::confirm_clean, tool, "Wipe the nozzle of " + tool_label(tool) + ". It is hot."};
        }
    }
    if (state.offset_cleaning_skipped) {
        // Without the cleaning in between, the nozzles may not be as warm as the printer measures them.
        const bool cold = std::any_of(state.tools.begin(), state.tools.end(), [](const auto& tool) {
            return tool.target.value_or(0) > 0 && tool.temperature.value_or(0) < *tool.target - 2;
        });
        if (cold) return {Next::warm_up, 0, "Waiting until every nozzle is warm..."};
        return {Next::probe, 0, state.offset_plate_ok ? "Ready to measure" : "Remove the build plate"};
    }
    const auto dirty = std::find_if(tools.begin(), tools.end(), [](const auto& tool) { return !tool.clean; });
    if (dirty != tools.end()) {
        const int tool = static_cast<int>(dirty - tools.begin());
        return {Next::clean, tool, "Next: clean " + tool_label(tool)};
    }
    return {Next::probe, 0, state.offset_plate_ok ? "Ready to measure" : "Remove the build plate"};
}
