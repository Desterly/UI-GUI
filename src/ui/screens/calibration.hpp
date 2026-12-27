// Calibrations, from choosing them to the guided adjustments.

#pragma once

#include "ui/screen.hpp"

#include <array>
#include <memory>
#include <string>
#include <vector>

// The calibrations that can run one after another, in the order that suits the printer.
enum class CalibrationTask { offset, bed, vibration, motor };
// The name that the pages show.
const char* calibration_title(CalibrationTask task);
// Motor calibration depends on the printer's configuration. Without it, the firmware reports nothing about it.
bool calibration_available(const PrinterState& state, CalibrationTask task);

// Picks the calibrations to run, and leads to the ones for service.
class CalibrationScreen : public Screen {
public:
    explicit CalibrationScreen(Ui& ui) : Screen(ui) {}
    Section section() const override { return Section::settings; }
    void build() override;
    void update() override;

protected:
    std::string hint() const override { return phase(state_); }

private:
    void start();
    // Those that are chosen and that this printer can do.
    std::vector<CalibrationTask> tasks() const;

    std::array<bool, 4> chosen_{};
    std::array<lv_obj_t*, 4> results_{};
    lv_obj_t* motor_ = nullptr;
    lv_obj_t* start_ = nullptr;
};

// Runs calibrations in turn, with their progress and results.
class CalibrationRunScreen : public Screen {
public:
    CalibrationRunScreen(Ui& ui, const std::vector<CalibrationTask>& tasks);
    void build() override;
    void update() override;
    bool leave() override;
    bool keep_awake() const override { return !ended(); }

private:
    // How far one calibration on the list has got.
    enum class State { waiting, running, passed, failed, skipped };
    // One calibration on the list.
    struct Item {
        CalibrationTask task;
        State state = State::waiting;
        std::string text;
    };
    bool ended() const { return current_ >= items_.size(); }
    // Returns true if it opened a page over this one. The widgets of this one are gone then.
    bool begin();
    // Looks at the result of the calibration that is running.
    void follow();
    // Leaves out everything that has not run.
    void skip_rest();
    // Leaves out the one that failed.
    void go_on();
    void retry();
    void stop();
    // What is happening now, in one line.
    std::string progress() const;

    std::vector<Item> items_;
    std::size_t current_ = 0;
    // The offset calibration has a page of its own and leaves its result here.
    std::shared_ptr<bool> offset_done_ = std::make_shared<bool>(false);
    bool stopping_ = false;
    std::vector<lv_obj_t*> rows_;
    lv_obj_t* text_ = nullptr;
    lv_obj_t* dial_ = nullptr;
    lv_obj_t* percent_ = nullptr;
    // Turns in the middle of the dial while there is no percentage.
    lv_obj_t* waiting_ = nullptr;
    lv_obj_t* secondary_ = nullptr;
    lv_obj_t* primary_ = nullptr;
};

// A calibration that the printer runs as a separate machine mode. The page lists what can be done
// now, and leaving it leaves the mode.
class GuidedScreen : public Screen {
public:
    GuidedScreen(Ui& ui, std::string title, MachineState mode) : Screen(ui), title_(std::move(title)), mode_(mode) {}
    void build() override;
    void update() override;
    bool leave() override;
    bool keep_awake() const override { return in_mode() || state_.busy; }

protected:
    // Something the user can do now.
    struct Action {
        std::string title;
        // Asked before running. Empty runs at once.
        std::string confirm;
        Click run;
    };
    // What the page shows at one point of the calibration.
    struct Stage {
        std::string text;
        std::vector<Action> actions;
        // Shows what to do, from the firmware's own pictures.
        std::string picture = {};
    };
    virtual Action enter_action() = 0;
    // What to offer while the mode is active.
    virtual Stage stage() = 0;
    virtual bool exit_mode() = 0;
    // Leaves the mode, and closes the page when the printer has done so.
    void finish();
    bool in_mode() const { return state_.machine_state == mode_; }

private:
    void fill(const Stage& stage);

    std::string title_;
    MachineState mode_;
    bool leaving_ = false;
    lv_obj_t* text_ = nullptr;
    lv_obj_t* list_ = nullptr;
    std::string shown_;
};

// Measures how far the nozzles are apart, so that colors meet exactly.
class OffsetScreen : public GuidedScreen {
public:
    // `done` is set when the offsets were measured and saved.
    explicit OffsetScreen(Ui& ui, std::shared_ptr<bool> done = {})
        : GuidedScreen(ui, "Toolhead offset", MachineState::offset_calibration), done_(std::move(done)) {}

protected:
    Action enter_action() override;
    Stage stage() override;
    bool exit_mode() override { return printer_.offset(OffsetStep::exit); }

private:
    std::shared_ptr<bool> done_;
};

// Levels the bed with its four screws.
class ScrewsScreen : public GuidedScreen {
public:
    explicit ScrewsScreen(Ui& ui) : GuidedScreen(ui, "Manual leveling", MachineState::screw_leveling) {}

protected:
    Action enter_action() override;
    Stage stage() override;
    bool exit_mode() override { return printer_.service(ServiceStep::screws_exit); }
};
