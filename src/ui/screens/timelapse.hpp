// Time-lapse recordings.

#pragma once

#include "ui/screen.hpp"

#include <set>
#include <vector>

// Finished time-lapse recordings, to export to a USB drive or delete.
class TimelapseScreen : public Screen {
public:
    explicit TimelapseScreen(Ui& ui);
    Section section() const override { return Section::settings; }
    void build() override;
    void update() override;

protected:
    std::string hint() const override;

private:
    void fill();
    void add_row(int index, const Timelapse& video);
    void export_chosen();
    void remove_chosen();
    // Newest first.
    std::vector<const Timelapse*> videos() const;

    std::set<std::string> chosen_;
    unsigned shown_ = 0;
    // The answer that was already there when the page opened may be out of date.
    const unsigned first_;
    unsigned revision_ = 0;
    lv_obj_t* list_ = nullptr;
    lv_obj_t* remove_ = nullptr;
    lv_obj_t* export_ = nullptr;
};
