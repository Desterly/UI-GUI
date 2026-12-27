// Calibrations: the checklist, the page that runs them, and the adjustments that need a helping hand.

#include "ui/screens/calibration.hpp"

#include "printer/offset_guide.hpp"
#include "ui/screens/format.hpp"
#include "ui/ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

// In the order of CalibrationTask.
const char* calibration_title(CalibrationTask task)
{
    constexpr const char* titles[]{"Multi-toolhead offset calibration", "Heated bed leveling", "Vibration compensation",
                                   "Motor vibration compensation"};
    return titles[static_cast<int>(task)];
}

// Only the motor calibration depends on the printer.
bool calibration_available(const PrinterState& state, CalibrationTask task)
{
    return task != CalibrationTask::motor || state.motor_calibration;
}

namespace {
// The request behind a task. Empty for the offset calibration, which has a page of its own.
std::optional<Calibration> automatic(CalibrationTask task)
{
    switch (task) {
    case CalibrationTask::bed: return Calibration::bed;
    case CalibrationTask::vibration: return Calibration::vibration;
    case CalibrationTask::motor: return Calibration::motor;
    default: return {};
    }
}
}

// The checklist first, then the adjustments with their own pages.
void CalibrationScreen::build()
{
    header("Device calibration");
    auto* list = make_.scroll(root_, 57, 196);
    const int width = make_.entry_width(list);
    int index = 0;
    for (; index < 4; ++index) {
        const auto title = calibration_title(static_cast<CalibrationTask>(index));
        auto* item = make_.tile(list, 0, index * 50, width, 46, [this, index] {
            chosen_[index] = !chosen_[index];
            ui_.rebuild();
        });
        make_.check_box(item, 12, 12, chosen_[index]);
        make_.fitting_text(item, title, 44, 12, width - 134, theme().strong, theme().ink);
        results_[index] = make_.text(item, "", width - 92, 14, 80, theme().small, theme().subtle);
        Widgets::align_right(results_[index]);
    }
    motor_ = make_.value_row(list, index++, "Use motor vibration compensation", [this] {
        report(state_.motor_compensation && printer_.compensate_motors(!*state_.motor_compensation));
    });
    make_.row(list, index++, "Manual leveling", [this] { ui_.open<ScrewsScreen>(); });
    notice(266, 14, 220, 2);
    start_ = make_.button(root_, "Start", 246, 261, 144, 48, [this] { start(); }, true);
}

// Shows how each one ended. The offset calibration keeps no result here.
void CalibrationScreen::update()
{
    for (int index = 1; index < 4; ++index) {
        constexpr const char* names[]{"", "Running", "Passed", "Failed", "Stopped"};
        const bool available = calibration_available(state_, static_cast<CalibrationTask>(index));
        make_.set(results_[index], available || !state_.ready ? names[static_cast<int>(state_.calibrations[index - 1].state)]
                                                              : "Unavailable");
    }
    make_.set_switch(motor_, state_.motor_compensation);
    Widgets::enable(start_, state_.idle() && !state_.busy &&
                            !tasks().empty());
}

// The selected ones, in the order in which they should run.
std::vector<CalibrationTask> CalibrationScreen::tasks() const
{
    std::vector<CalibrationTask> tasks;
    for (int index = 0; index < 4; ++index) {
        const auto task = static_cast<CalibrationTask>(index);
        if (chosen_[index] && calibration_available(state_, task)) tasks.push_back(task);
    }
    return tasks;
}

// The question depends on whether the build plate has to be on or off.
void CalibrationScreen::start()
{
    const auto tasks = this->tasks();
    if (tasks.empty()) return;
    const bool plate = std::any_of(tasks.begin(), tasks.end(), [](CalibrationTask task) { return task != CalibrationTask::offset; });
    dialogs_.confirm("Device calibration", tasks.front() == CalibrationTask::offset
                                               ? "The printer asks you to take the build plate off and put it back. Is the printer clear?"
                                               : plate ? "The toolheads move by themselves. Is the build plate on, and the printer clear?" : "", "Start",
                     [this, tasks] { ui_.open<CalibrationRunScreen>(tasks); });
}

// Nothing starts before the page is updated for the first time.
CalibrationRunScreen::CalibrationRunScreen(Ui& ui, const std::vector<CalibrationTask>& tasks) : Screen(ui)
{
    for (const auto task : tasks) items_.push_back({task, State::waiting, {}});
}

// The progress on the left, what happens now and the list next to it, and the buttons below.
void CalibrationRunScreen::build()
{
    header("Calibration");
    dial_ = make_.dial(root_, 14, 60, 176, 0, 100);
    percent_ = make_.text(dial_, "", 0, 0, 176, theme().huge, theme().ink);
    Widgets::align_center(percent_);
    lv_obj_center(percent_);
    waiting_ = make_.spinner(dial_, 0, 0, 56);
    lv_obj_center(waiting_);
    text_ = make_.text(root_, "", 208, 60, 258, theme().body, theme().ink, 3);
    rows_.clear();
    int row = 0;
    for (const auto& item : items_) {
        const int top = 134 + row * 27;
        make_.fitting_text(root_, calibration_title(item.task), 208, top, 186, theme().strong, theme().ink);
        rows_.push_back(make_.text(root_, "", 396, top, 70, theme().body, theme().subtle));
        Widgets::align_right(rows_.back());
        ++row;
    }
    secondary_ = make_.button(root_, "", 14, 252, 222, 56, [this] {
        if (ended()) ui_.back();
        else if (items_[current_].state == State::failed) go_on();
        else stop();
    });
    primary_ = make_.button(root_, "", 244, 252, 222, 56, [this] {
        if (ended()) ui_.back();
        else retry();
    }, true);
}

// Marks them as skipped, which also ends the run.
void CalibrationRunScreen::skip_rest()
{
    for (; !ended(); ++current_) items_[current_].state = State::skipped;
}

// Starts the next calibration, or opens the page for the toolhead offsets.
bool CalibrationRunScreen::begin()
{
    auto& item = items_[current_];
    const auto kind = automatic(item.task);
    if (!kind) {
        item.state = State::running;
        *offset_done_ = false;
        ui_.open<OffsetScreen>(offset_done_);
        return true;
    }
    // The previous one can still be finishing its last moves.
    if (state_.idle() && !state_.busy && printer_.calibrate(*kind)) item.state = State::running;
    return false;
}

// Goes on to the next one after a success. A failure waits for the user.
void CalibrationRunScreen::follow()
{
    auto& item = items_[current_];
    const auto kind = automatic(item.task);
    if (!kind) {
        // This page is shown again, so the offset page was closed.
        item.state = *offset_done_ ? State::passed : State::skipped;
        ++current_;
        return;
    }
    const auto& result = state_.calibrations[static_cast<int>(*kind)];
    using Result = CalibrationResult::State;
    if (result.state == Result::running) return;
    item.text = result.text;
    if (result.state == Result::passed) {
        item.state = State::passed;
        ++current_;
    } else if (stopping_ || result.state == Result::stopped) {
        skip_rest();
    } else {
        item.state = State::failed;
    }
}

// Bed leveling reports the time and the points. The others only say what they do.
std::string CalibrationRunScreen::progress() const
{
    if (items_[current_].task != CalibrationTask::bed) return phase(state_);
    if (state_.bed_probe_state == "preheating" && state_.bed_preheat_left) {
        return "Preheating the heated bed, " + std::to_string(*state_.bed_preheat_left) + " s left";
    }
    if (state_.bed_probe_state == "probing" && state_.bed_point && state_.bed_points) {
        return "Probing bed, " + std::to_string(*state_.bed_point) + " of " + std::to_string(*state_.bed_points);
    }
    return phase(state_);
}

// Moves the run forward, then shows where it stands. Returns early when another page was opened, because the widgets
// of this one are gone then.
void CalibrationRunScreen::update()
{
    if (!ended()) {
        const auto state = items_[current_].state;
        if (state == State::running) follow();
        else if (state == State::waiting && begin()) return;
    }
    for (std::size_t row = 0; row < rows_.size(); ++row) {
        constexpr const char* names[]{"Waiting", "Running", "Passed", "Failed", "Skipped"};
        const auto state = items_[row].state;
        make_.set(rows_[row], names[static_cast<int>(state)]);
        Widgets::set_text_color(rows_[row], state == State::passed ? theme().good : state == State::failed ? theme().bad :
                                            state == State::running ? theme().ink : theme().subtle);
    }
    const bool failed = !ended() && items_[current_].state == State::failed;
    const bool working = !ended() && !failed;
    std::string text;
    if (failed) {
        text = items_[current_].text;
        if (items_[current_].task == CalibrationTask::bed) text += "\nCheck that the build plate is on and flat, then try again.";
    } else if (working) {
        text = stopping_ ? "Stopping after the current step..." : progress();
        if (text.empty()) text = state_.message;
    }
    const bool passed = std::all_of(items_.begin(), items_.end(), [](const Item& item) { return item.state == State::passed; });
    if (ended()) text = passed ? "Calibration completed" : "Some calibrations did not finish";
    make_.set(text_, text);
    Widgets::set_text_color(text_, working ? theme().ink : passed ? theme().good : theme().caution);
    const bool counted = working && items_[current_].task == CalibrationTask::bed && state_.bed_point && state_.bed_points.value_or(0) > 0;
    const auto done = counted ? std::optional<int>(*state_.bed_point * 100 / *state_.bed_points)
                              : ended() ? std::optional<int>(100) : std::nullopt;
    Widgets::set_dial(dial_, done);
    make_.set(percent_, done ? std::to_string(*done) + "%" : failed ? "--" : "");
    Widgets::show(waiting_, working && !counted);
    Widgets::show(secondary_, !ended());
    Widgets::enable(secondary_, !stopping_);
    make_.set_caption(secondary_, failed ? (current_ + 1 < items_.size() ? "Skip this one" : "Close") : "Stop");
    Widgets::show(primary_, !working);
    make_.set_caption(primary_, failed ? "Try again" : "Done");
}

// Skips the one that failed.
void CalibrationRunScreen::go_on()
{
    ++current_;
    if (ended()) ui_.back();
}

// It starts again with the next update.
void CalibrationRunScreen::retry()
{
    items_[current_].state = State::waiting;
}

// Only bed leveling can be interrupted right away.
void CalibrationRunScreen::stop()
{
    if (ended()) return;
    if (items_[current_].state != State::running) {
        skip_rest();
        return;
    }
    // Leveling can be interrupted. The others only end after their measurement.
    stopping_ = items_[current_].task != CalibrationTask::bed || printer_.abort_bed();
    if (!stopping_) dialogs_.inform("Cannot stop now", printer_.refusal());
}

// Asks while something is running.
bool CalibrationRunScreen::leave()
{
    if (ended() || items_[current_].state == State::failed) return true;
    dialogs_.confirm("Stop calibration?", "The printer finishes the current step first.", "Stop", [this] { stop(); }, "Keep going");
    return false;
}

// The list is filled by fill(), because it changes with every stage.
void GuidedScreen::build()
{
    header(title_);
    text_ = make_.text(root_, "", 14, 53, 452, theme().body, theme().ink, 2);
    list_ = make_.scroll(root_, 95, 178);
    notice(279, 14, 452, 2);
    shown_.clear();
}

// Shows the current stage, or the button that enters the mode.
void GuidedScreen::update()
{
    if (leaving_ && state_.ready && !in_mode()) {
        ui_.back();
        return;
    }
    if (in_mode()) fill(stage());
    else if (state_.idle() && !state_.busy) fill({"Ready to begin", {enter_action()}});
    else fill({state_.busy ? "Working" : "Waiting for the printer to be available", {}});
}

// Turns a stage into widgets.
void GuidedScreen::fill(const Stage& stage)
{
    make_.set(text_, stage.text);
    // Keep the rows, and the scroll position, while the choices stay the same.
    std::string signature = stage.picture + "|";
    for (const auto& action : stage.actions) signature += action.title + "\n" + action.confirm + "|";
    if (signature == shown_) return;
    shown_ = signature;
    lv_obj_clean(list_);
    // A picture takes the place of the first two rows.
    int index = !stage.picture.empty() && ui_.picture(list_, stage.picture, 0, 0, 444, 96) ? 2 : 0;
    for (const auto& action : stage.actions) {
        make_.row(list_, index++, action.title, [this, action] {
            if (action.confirm.empty()) action.run();
            else dialogs_.confirm(action.title, action.confirm, "Continue", action.run);
        });
    }
}

// The mode has to be left properly, or the printer stays locked.
bool GuidedScreen::leave()
{
    if (!in_mode()) return true;
    dialogs_.confirm("Exit calibration?", "The printer must leave its current calibration mode.", "Exit", [this] { finish(); });
    return false;
}

// The page closes when the printer confirms that the mode has ended.
void GuidedScreen::finish()
{
    leaving_ = exit_mode();
    report(leaving_);
}

// The printer heats up for this, so it asks first.
GuidedScreen::Action OffsetScreen::enter_action()
{
    return {"Start calibration", "The printer homes, then heats the bed and every nozzle. Is the build area clear?",
            [this] { report(printer_.offset(OffsetStep::enter)); }};
}

// Turns the next step from offset_guide() into text, picture and buttons.
GuidedScreen::Stage OffsetScreen::stage()
{
    using Next = OffsetGuide::Next;
    const auto guide = offset_guide(state_);
    if (done_ && guide.next == Next::finished) *done_ = true;
    const auto number = std::to_string(guide.tool + 1);
    const auto step = [this](OffsetStep next) { return [this, next] { report(printer_.offset(next)); }; };
    Stage result{guide.text, {}};
    switch (guide.next) {
    case Next::clean:
        result.actions.push_back({"Heat and clean toolhead " + number,
                                  "The printer cleans the nozzle, then brings it forward for you to wipe. Keep clear while it moves.",
                                  step(OffsetStep::clean)});
        result.actions.push_back({"Skip cleaning", "Is every nozzle free of dirt and leftover filament? Otherwise the offsets can be wrong.",
                                  step(OffsetStep::skip_clean)});
        break;
    case Next::confirm_clean:
        result.picture = "gif/clean_nozzle.gif";
        result.actions.push_back({"Toolhead " + number + " is clean",
                                  "The printer moves next. Are your hands and tools clear?", step(OffsetStep::confirm_clean)});
        break;
    case Next::probe:
        result.picture = "gif/take_plate.gif";
        result.actions.push_back({"Measure the toolheads",
                                  "Is the build plate removed? The printer checks, then measures every toolhead.",
                                  step(OffsetStep::probe)});
        break;
    case Next::finished:
        result.picture = "gif/place_plate.gif";
        break;
    case Next::wait:
    case Next::warm_up:
    case Next::failed:
        break;
    }
    if (guide.next == Next::wait) result.actions.push_back({"Stop", "", step(OffsetStep::abort)});
    else result.actions.push_back({guide.next == Next::finished ? "Finish and put the build plate back" : "Exit offset calibration", "", [this] {
        // Leaving the mode also closes this page.
        finish();
    }});
    return result;
}

// Enters the mode. Nothing moves yet.
GuidedScreen::Action ScrewsScreen::enter_action()
{
    return {"Enter calibration", "Start with the build area clear.", [this] { report(printer_.service(ServiceStep::screws_enter)); }};
}

// Follows the steps that the printer reports, one button at a time. While a screw is adjusted, the page says how far
// and in which direction to turn it.
GuidedScreen::Stage ScrewsScreen::stage()
{
    const auto& step = state_.screw_step;
    Stage result;
    const auto offer = [this, &result](const char* text, const char* title, ServiceStep next, const char* confirm = "") {
        result.text = text;
        if (title) result.actions.push_back({title, confirm, [this, next] { report(printer_.service(next)); }});
    };
    if (step == "adjust_wait_manual") {
        offer("", "Confirm adjustment / next point", ServiceStep::screws_next);
        const bool known = state_.screw_point && *state_.screw_point >= 1 && *state_.screw_point <= 4;
        result.text = known ? "Adjust point " + std::to_string(*state_.screw_point) : "Waiting for the screw number";
        if (state_.screw_adjust) {
            char correction[65];
            std::snprintf(correction, sizeof correction, ", %s %.3f mm", *state_.screw_adjust > 0 ? "CW" : "CCW",
                          std::abs(*state_.screw_adjust));
            result.text += correction;
        }
    } else if (step == "adjust_start" || step == "adjust_homing_failed" || step == "adjust_idle") {
        offer("Clear the build area before homing", "Home axes", ServiceStep::screws_home);
    } else if (step == "adjust_homing_done") {
        offer("Homing complete", "Check build plate", ServiceStep::screws_plate, "Confirm that the build plate is installed.");
    } else if (step == "adjust_plate_detected") {
        offer("Build plate detected", "Set initial screw positions", ServiceStep::screws_reset);
    } else if (step == "adjust_reset_to_initial") {
        offer("Check the initial screw positions", "Probe reference points", ServiceStep::screws_probe);
    } else if (step == "adjust_refpoint_done") {
        offer("Reference probing complete", "Start manual screw adjustment", ServiceStep::screws_tune);
    } else if (step == "adjust_complete") {
        result.text = "Manual leveling complete";
    } else if (step.find("failed") != std::string::npos || step.find("error") != std::string::npos) {
        result.text = "Calibration could not complete. Go back and try again.";
    } else {
        const auto current = phase(state_);
        result.text = current.empty() ? "Waiting for leveling status" : current;
    }
    result.actions.push_back({"Abort probing", "", [this] { report(printer_.service(ServiceStep::screws_abort)); }});
    result.actions.push_back({"Exit leveling mode", "", [this] { finish(); }});
    return result;
}
