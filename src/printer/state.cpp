// Questions about the printer's state that need more than one value.

#include "printer/state.hpp"

#include <algorithm>
#include <cstdio>

// The machine state covers the moment before a job reports itself.
bool PrinterState::active() const
{
    return job == "printing" || job == "paused" || machine_state == MachineState::printing;
}

// Klipper is ready, no special mode is open and no job is active.
bool PrinterState::idle() const
{
    return ready && machine_state == MachineState::idle && !active();
}

// Includes special modes such as a calibration, even while they wait for the user.
bool PrinterState::working() const
{
    return ready && (busy || active() || (machine_state && machine_state != MachineState::idle));
}

// Klipper lists the homed axes as letters.
bool PrinterState::homed_all() const
{
    return homed.find('x') != std::string::npos && homed.find('y') != std::string::npos &&
           homed.find('z') != std::string::npos;
}

// Only counts where the tag could be linked.
bool PrinterState::has_new_tag(int tool) const
{
    const auto& slot = filament[tool];
    return spoolman.can_link() && spoolman.connected == true && slot.spool == 0 && !slot.tag.empty();
}

// A heater without a target only cools down.
bool PrinterState::heating() const
{
    return bed_target.value_or(0) > 0 ||
           std::any_of(tools.begin(), tools.end(), [](const ToolState& tool) { return tool.target.value_or(0) > 0; });
}

// Compares with the name that Klipper gives.
bool PrinterState::is_active_tool(int tool) const
{
    return active_tool == extruder_name(tool);
}

// At most one toolhead moves at a time.
int PrinterState::moving_tool() const
{
    const auto moving = std::find_if(tools.begin(), tools.end(), [](const ToolState& tool) { return tool.moving; });
    return moving == tools.end() ? -1 : static_cast<int>(moving - tools.begin());
}

// Module, part and code, each with four digits.
std::string DeviceMessage::number() const
{
    char text[48];
    std::snprintf(text, sizeof text, "%04d-%04d-%04d", module, index, code);
    return text;
}

// The level comes first.
std::string DeviceMessage::full_number() const
{
    char text[16];
    std::snprintf(text, sizeof text, "%04d-", level);
    return text + number();
}

// Klipper leaves the number out for the first one.
std::string extruder_name(int tool)
{
    return tool ? "extruder" + std::to_string(tool) : "extruder";
}

// Scales the slicer's estimate with the progress. Without an estimate it goes by the time so far, but not in the
// first few percent, where that would be far off.
std::optional<int> remaining_seconds(const PrinterState& state)
{
    if (!state.active() || !state.progress) return {};
    const double left = 1 - std::clamp(*state.progress, 0, 100) / 100.;
    if (state.file.path == state.filename && state.file.seconds) return static_cast<int>(*state.file.seconds * left);
    // Too early to tell from the speed so far.
    if (*state.progress < 5 || !state.elapsed) return {};
    return static_cast<int>(*state.elapsed * left / (1 - left));
}

// Puts the firmware's action codes into words.
std::string phase(const PrinterState& state)
{
    // machine_state_manager.action_code, as numbered by the firmware's ActionCode.
    switch (state.action_code.value_or(0)) {
    case 1: return "Homing";
    case 2: return "Checking build plate";
    case 3: return "Preheating chamber";
    case 128: return "Restoring print";
    case 130: return "Resuming print";
    case 131: return "Refilling filament";
    case 132: return "Checking toolheads";
    case 133: return "Loading filament";
    case 134: return "Priming nozzle";
    case 135: return "Unloading filament";
    case 136: return "Checking bed";
    case 192: case 193: case 194: case 195: return "Waiting for nozzle cleaning";
    case 196: case 197: case 198: case 199: return "Measuring toolhead offset";
    case 200: return "Cleaning nozzle";
    case 201: return "Cooling nozzle";
    case 256: return "Probing bed";
    case 257: return "Preheating bed";
    case 258: return "Scanning build plate";
    case 320: case 321: case 322: case 323: return "Calibrating flow";
    case 384: return "Measuring vibration";
    case 512: return "Setting screw positions";
    case 513: return "Probing reference points";
    case 514: return "Waiting for screw adjustment";
    case 515: return "Checking screw adjustment";
    case 576: return "Loading filament";
    case 640: return "Unloading filament";
    case 704: return "Manual loading";
    case 768: return "Calibrating dock";
    case 769: return "Checking toolhead pickup";
    case 770: return "Checking toolhead parking";
    case 832: return "Calibrating homing";
    case 896: return "Measuring motor resonance";
    default: return {};
    }
}
