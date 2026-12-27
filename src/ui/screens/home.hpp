// The start page.

#pragma once

#include "ui/screen.hpp"
#include "ui/screens/status.hpp"

#include <array>

// The start page: temperatures, filaments, and the way to a new print. A running job has a page of its own, which
// takes the place of this one.
class HomeScreen : public Screen {
public:
    using Screen::Screen;
    Section section() const override { return Section::home; }
    void build() override;
    void update() override;

private:
    // The widgets of one filament card.
    struct Slot {
        lv_obj_t* material = nullptr;
        lv_obj_t* detail = nullptr;
        std::array<lv_obj_t*, 4> bands{};
    };
    // A dial with the number in the middle and its name below.
    struct Gauge {
        lv_obj_t* dial = nullptr;
        lv_obj_t* value = nullptr;
        lv_obj_t* name = nullptr;
    };
    void build_gauge(int index, int high, Click action);
    void build_filament(int index);
    void set_gauge(int index, const std::string& name, std::optional<int> value, std::optional<int> target);
    void update_slot(int index);
    std::string headline() const;
    // The printer stopped with an error, and only a restart helps.
    bool broken() const { return !state_.ready && !state_.fault.empty(); }

    // The messages were asked for since the printer became ready.
    bool asked_ = false;
    lv_obj_t* headline_ = nullptr;
    StatusIcons status_;
    lv_obj_t* messages_ = nullptr;
    std::array<Gauge, 3> gauges_{};
    std::array<Slot, tool_count> slots_{};
    // Opens the files, or the last job while there is something to do about it.
    lv_obj_t* action_ = nullptr;
};
