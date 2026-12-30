// The pages from choosing filaments to the finished print.

#pragma once

#include "device/device_indicators.hpp"
#include "ui/print_draft.hpp"
#include "ui/screen.hpp"
#include "ui/screens/status.hpp"
#include "ui/screens/filament.hpp"
#include "ui/thumbnail.hpp"

#include <memory>
#include <set>

// The loaded filaments, to correct them before a print.
class JobFilamentScreen : public Screen {
public:
    JobFilamentScreen(Ui& ui, std::shared_ptr<PrintDraft> draft) : Screen(ui), draft_(std::move(draft)) {}
    void build() override;
    void update() override;

protected:
    std::string hint() const override;

private:
    void next();

    std::shared_ptr<PrintDraft> draft_;
    FilamentCards cards_;
};

// Which toolhead prints each filament in the file.
class MappingScreen : public Screen {
public:
    MappingScreen(Ui& ui, std::shared_ptr<PrintDraft> draft) : Screen(ui), draft_(std::move(draft)) {}
    void build() override;
    void update() override;

protected:
    std::string hint() const override;

private:
    void add_row(int index, int slot);
    void choose_tool(int slot);

    std::shared_ptr<PrintDraft> draft_;
    lv_obj_t* list_ = nullptr;
    std::string shown_;
};

// Options for this print, and the button that starts it.
class JobOptionsScreen : public Screen {
public:
    JobOptionsScreen(Ui& ui, std::shared_ptr<PrintDraft> draft) : Screen(ui), draft_(std::move(draft)) {}
    void build() override;
    void update() override;

private:
    // Checks everything and asks. send() then starts the print.
    void start();
    void send();

    std::shared_ptr<PrintDraft> draft_;
    bool advanced_ = false;
    lv_obj_t* print_ = nullptr;
};

// The running, paused, finished or recoverable job.
class PrintScreen : public Screen {
public:
    using Screen::Screen;
    Section section() const override { return Section::home; }
    void build() override;
    void update() override;
    // The print has failed, or can be saved.
    bool stays_open() const override { return state_.job == "error" || state_.recovery == true; }

private:
    // What the page is about at the moment.
    enum class Mode { none, recovery, active, complete };
    Mode mode() const;
    Mode built_for_ = Mode::none;
    std::string headline() const;
    void update_times();
    void update_temperatures();
    void primary_action();
    void stop_action();
    void reprint();

    PreviewLoader preview_;
    Thumbnail thumbnail_;
    // A small dial with its value and name next to it.
    struct Gauge {
        lv_obj_t* dial = nullptr;
        lv_obj_t* value = nullptr;
        lv_obj_t* name = nullptr;
    };
    void set_gauge(int index, const std::string& name, std::optional<int> value, std::optional<int> target);

    lv_obj_t* progress_ = nullptr;
    lv_obj_t* percent_ = nullptr;
    lv_obj_t* filename_ = nullptr;
    StatusIcons status_;
    // The time that is left, or what the printer is doing. Only one of them is shown.
    lv_obj_t* time_ = nullptr;
    lv_obj_t* headline_ = nullptr;
    lv_obj_t* details_ = nullptr;
    lv_obj_t* layer_ = nullptr;
    std::array<Gauge, 3> gauges_{};
    lv_obj_t* primary_ = nullptr;
    lv_obj_t* stop_ = nullptr;
    lv_obj_t* skip_ = nullptr;
};

// Skips objects of the running job, picked from a view of the bed or from a list.
class ObjectsScreen : public Screen {
public:
    using Screen::Screen;
    void build() override;
    void update() override;

protected:
    std::string hint() const override;

private:
    bool skipped(const std::string& name) const;
    void toggle(const std::string& name);
    void fill();
    void draw_map();
    void skip();

    lv_obj_t* map_ = nullptr;
    lv_obj_t* list_ = nullptr;
    lv_obj_t* skip_ = nullptr;
    // What the list and the map show now, to notice changes.
    bool filled_ = false;
    std::set<std::string> chosen_;
    // LVGL lines refer to their points.
    std::vector<std::vector<lv_point_precise_t>> outlines_;
    std::vector<PrintObject> objects_;
    std::vector<std::string> excluded_;
    std::string current_;
};
