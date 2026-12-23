// The start page.

#pragma once

#include "ui/screen.hpp"

#include <array>

// The start page: temperatures, filaments, the current job, and the way to everything else.
class HomeScreen : public Screen {
public:
    using Screen::Screen;
    void build() override;
    void update() override;

private:
    // The widgets of one filament card.
    struct Slot {
        lv_obj_t* material = nullptr;
        lv_obj_t* number = nullptr;
        std::array<lv_obj_t*, 4> bands{};
    };
    void build_toolbar();
    void build_filament(int index);
    void build_job();
    void update_job();
    void update_slot(int index);
    std::string headline() const;

    // To notice when a job starts.
    bool was_active_ = false;
    lv_obj_t* name_ = nullptr;
    lv_obj_t* bed_ = nullptr;
    lv_obj_t* chamber_ = nullptr;
    std::array<lv_obj_t*, 3> connections_{};
    std::array<Slot, tool_count> slots_{};
    lv_obj_t* headline_ = nullptr;
    lv_obj_t* subtitle_ = nullptr;
    // Opens the job, or the files when there is none.
    lv_obj_t* action_ = nullptr;
    // While a job runs.
    lv_obj_t* pause_ = nullptr;
    lv_obj_t* stop_ = nullptr;
    lv_obj_t* meter_ = nullptr;
};

// Temperatures and connections, over the current screen.
void show_printer_status(Ui& ui);
