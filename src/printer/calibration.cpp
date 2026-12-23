// Everything that calibrates or adjusts the printer.

#include "printer/moonraker.hpp"

#include "printer/offset_guide.hpp"

namespace {
// The G-code that cleans the nozzle before it probes the bed. Leftover filament would make the bed look too high.
constexpr const char* clean_before_probing =
    "G90\nG0 Z10 F10000\nROUGHLY_CLEAN_NOZZLE_WITH_DISCARD\nG0 Z5 F10000\nFINELY_CLEAN_NOZZLE_STAGE_1\n"
    "G0 Z5 F10000\nROUGHLY_CLEAN_NOZZLE\nG0 Z5 F10000\nFINELY_CLEAN_NOZZLE_STAGE_2\nM83\nM109 S130\nM190 S55\n"
    "M106 S0\nG90\nG0 Z5 F10000\nMOVE_TO_DISCARD_FILAMENT_POSITION\nINNER_CUTOFF_BASE_DISCARD\n"
    "INNER_ROUGHLY_CLEAN_NOZZLE_BASE_DISCARD\nINNER_ROUGHLY_CLEAN_NOZZLE_BASE_DISCARD\n"
    "MOVE_TO_XY_IDLE_POSITION_EXTRUDER";
}

// Runs one of the calibrations that need no help. Each is a sequence of steps that ends with a tidy printer.
bool Moonraker::calibrate(Calibration kind)
{
    refusal_.clear();
    if (!state_.idle()) return refuse();
    Sequence sequence{};
    sequence.success = "Calibration complete";
    auto& steps = sequence.steps;
    if (kind == Calibration::motor) {
        sequence.kind = Sequence::Kind::motor;
        steps.push_back({"Measuring motor resonance", "STEPPER_RESONANCE_FACTORY_CALIBRATE"});
    } else if (kind == Calibration::bed) {
        sequence.kind = Sequence::Kind::bed;
        steps.push_back({"Heating the bed", "M140 S55"});
        if (!state_.homed_all()) steps.push_back({"Homing", "G28"});
        steps.push_back({"Picking up toolhead 1", "T0 A0"});
        steps.push_back({"Checking the build plate", "DETECT_BED_PLATE PRESENCE=1"});
        steps.push_back({"Cleaning the nozzle", clean_before_probing});
        steps.push_back({"Probing the bed", "BED_MESH_CALIBRATE"});
        // The printer leaves them on.
        sequence.cleanup = Step{"", "SET_HEATER_TEMPERATURE HEATER=heater_bed TARGET=0\n"
                                    "SET_HEATER_TEMPERATURE HEATER=extruder TARGET=0"};
    } else {
        sequence.kind = Sequence::Kind::vibration;
        steps.push_back({"Stopping the fans", "M107 P2\nM107"});
        if (!state_.homed_all()) steps.push_back({"Homing", "G28"});
        steps.push_back({"Measuring vibration", "SHAPER_CALIBRATE"});
    }
    if (!run(std::move(sequence))) return false;
    track(kind, CalibrationResult::State::running);
    return true;
}

// Interrupts the probing. The sequence then goes straight to its clean-up.
bool Moonraker::abort_bed()
{
    refusal_.clear();
    const bool probing = state_.ready && state_.machine_state == MachineState::bed_leveling;
    if (!probing && !running(Sequence::Kind::bed)) return refuse("Bed leveling is not running");
    if (running(Sequence::Kind::bed)) cancel_sequence();
    return !probing || command("printer.bed_mesh.abort_probe_mesh", nullptr, Lane::urgent, "Stopping...",
                               "Bed leveling stopped");
}

// Moves the offset calibration one step forward. offset_guide() decides which step is allowed.
bool Moonraker::offset(OffsetStep step)
{
    refusal_.clear();
    if (step == OffsetStep::enter) {
        // Homes the printer and preheats the bed and every nozzle.
        if (!state_.idle()) return refuse();
        state_.offset_cleaning_skipped = false;
        return script("EXTRUDER_OFFSET_ACTION_PRESTART", Lane::motion, "Homing and preheating...", "Ready");
    }
    if (!state_.ready || state_.machine_state != MachineState::offset_calibration) return refuse();
    const auto guide = offset_guide(state_);
    const auto tool = [](int index) { return " TOOL_ID=T" + std::to_string(index); };
    Sequence sequence{};
    sequence.kind = Sequence::Kind::offset;
    const auto clean = [&sequence, &tool](int index) {
        const auto number = std::to_string(index + 1);
        sequence.steps.push_back({"Heating toolhead " + number, "EXTRUDER_OFFSET_ACTION_HEAT" + tool(index)});
        sequence.steps.push_back({"Cleaning toolhead " + number,
                                  "EXTRUDER_OFFSET_ACTION_AUTO_CLEAN" + tool(index) + " SAFE_MOVE_Y_POS=250"});
        sequence.steps.push_back({"Bringing toolhead " + number + " forward",
                                  "EXTRUDER_OFFSET_ACTION_MANUAL_CLEAN" + tool(index)});
        sequence.success = "Wipe the nozzle, then continue";
    };
    switch (step) {
    case OffsetStep::clean:
        if (guide.next != OffsetGuide::Next::clean) return refuse();
        clean(guide.tool);
        return run(std::move(sequence));
    case OffsetStep::skip_clean:
        if (guide.next != OffsetGuide::Next::clean) return refuse();
        state_.offset_cleaning_skipped = true;
        return true;
    case OffsetStep::confirm_clean:
        if (guide.next != OffsetGuide::Next::confirm_clean) return refuse();
        sequence.steps.push_back({"Cooling toolhead " + std::to_string(guide.tool + 1),
                                  "EXTRUDER_OFFSET_ACTION_WAIT_COOL" + tool(guide.tool) + " TEMP=140"});
        if (guide.tool + 1 < tool_count) clean(guide.tool + 1);
        else sequence.success = "Remove the build plate, then continue";
        return run(std::move(sequence));
    case OffsetStep::probe: {
        if (guide.next != OffsetGuide::Next::probe) return refuse();
        sequence.success = "Offsets measured and saved";
        if (!state_.offset_plate_ok) {
            sequence.steps.push_back({"Checking that the plate is off", "EXTRUDER_OFFSET_ACTION_DETECT_PLATE PRESENCE=0"});
        }
        bool measuring = false;
        for (int index = 0; index < tool_count; ++index) {
            if (state_.offset_tools[index].probed) continue;
            measuring = true;
            sequence.steps.push_back({"Measuring toolhead " + std::to_string(index + 1),
                                      "EXTRUDER_OFFSET_ACTION_PROBE_CALIBRATE" + tool(index)});
        }
        // The firmware saves after the last measurement. This repeats a save that failed.
        if (!measuring) sequence.steps.push_back({"Saving", "EXTRUDER_OFFSET_ACTION_SAVE_RESULT FORCE_SAVE=0"});
        return run(std::move(sequence));
    }
    case OffsetStep::abort:
        // The firmware can only interrupt a measurement. Any other step ends on its own.
        if (state_.offset_step.find("_calibrating") == std::string::npos) {
            if (!running(Sequence::Kind::offset)) return refuse("This step cannot be stopped");
            cancel_sequence();
            return true;
        }
        cancel_sequence();
        return command("printer.extruder_offset_calibration.probe_abort", nullptr, Lane::urgent, "Stopping...",
                       "Stopped");
    case OffsetStep::exit:
        return script("EXTRUDER_OFFSET_ACTION_EXIT", Lane::motion, "Leaving calibration...", "Calibration closed");
    case OffsetStep::enter:
        break;
    }
    return false;
}

// Screw leveling. It has a mode of its own that has to be entered and left.
bool Moonraker::service(ServiceStep step)
{
    refusal_.clear();
    if (!state_.ready || state_.active()) return refuse();
    const auto enter = [this](const char* code) { return state_.idle() ? script(code) : refuse(); };
    const auto in = [this](MachineState mode, const char* code) {
        return state_.machine_state == mode ? script(code) : refuse();
    };
    // Each stage of screw leveling is only valid after the one before it.
    const auto after = [this](const char* previous, const char* code) {
        const bool allowed = state_.machine_state == MachineState::screw_leveling && state_.screw_step == previous;
        return allowed ? script(code) : refuse();
    };
    // These reach the printer while a stage is still running.
    const auto interrupt = [this](const char* method) {
        if (state_.machine_state != MachineState::screw_leveling) return refuse();
        return command(method, nullptr, Lane::urgent);
    };
    switch (step) {
    case ServiceStep::screws_enter: return enter("AUTO_SCREWS_TILT_ADJUST_ENTRY");
    case ServiceStep::screws_home: return in(MachineState::screw_leveling, "AUTO_SCREWS_TILT_ADJUST_HOMING");
    case ServiceStep::screws_plate: return after("adjust_homing_done", "AUTO_SCREWS_TILT_ADJUST_DETECT_PLATE");
    case ServiceStep::screws_reset: return after("adjust_plate_detected", "AUTO_SCREWS_TILT_ADJUST_RESET_TO_INITIAL");
    case ServiceStep::screws_probe: return after("adjust_reset_to_initial", "AUTO_SCREWS_TILT_ADJUST_PROBE_REFERENCE_POINTS");
    case ServiceStep::screws_tune: return after("adjust_refpoint_done", "AUTO_SCREWS_TILT_ADJUST_MANUAL_TUNING");
    case ServiceStep::screws_next:
        if (state_.screw_step != "adjust_wait_manual") return refuse();
        return interrupt("printer.auto_screws_tilt_adjust.next_point_adjust");
    case ServiceStep::screws_abort: return interrupt("printer.auto_screws_tilt_adjust.abort_screws_adjust");
    case ServiceStep::screws_exit: return in(MachineState::screw_leveling, "AUTO_SCREWS_TILT_ADJUST_EXIT");
    }
    return false;
}
