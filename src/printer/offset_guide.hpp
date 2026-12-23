// The next step of the toolhead offset calibration.

#pragma once

#include "printer/state.hpp"

#include <string>

// Where the toolhead offset calibration stands, worked out from what the firmware reports.
//
// The firmware expects this order: home and preheat, then for each toolhead heat, clean
// automatically, clean by hand and cool, then check that the build plate is off, then measure each
// toolhead. It saves the result after the last one.
struct OffsetGuide {
    // What can happen next.
    enum class Next {
        wait,           // Nothing to do until the printer reports more.
        clean,          // Heat and clean `tool`, and bring it forward for cleaning by hand.
        confirm_clean,  // `tool` is waiting for the user. Then cool it and move to the next.
        warm_up,        // Cleaning was skipped. Wait until the nozzles are warm enough to measure.
        probe,          // Every nozzle is clean. Check the plate and measure.
        finished,
        failed          // Leave the mode and start again.
    };
    Next next = Next::wait;
    // The toolhead that the step is about, counted from 0.
    int tool = 0;
    // The step in words, for the page.
    std::string text;
};

// Works out the next step from the latest status. It keeps no memory of its own, so it also fits when the interface
// starts in the middle of a calibration.
OffsetGuide offset_guide(const PrinterState& state);
