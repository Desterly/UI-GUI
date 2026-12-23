// Pages for support and service: firmware files and care guides.

#pragma once

#include "device/system.hpp"
#include "ui/screen.hpp"

#include <vector>

// Firmware files on a USB drive or on the printer. The update itself shows on the firmware page.
class FirmwareFilesScreen : public Screen {
public:
    // `install` starts the update with a path and returns whether the printer took it.
    FirmwareFilesScreen(Ui& ui, std::function<bool(const std::string& path)> install);
    void build() override;

private:
    std::function<bool(const std::string& path)> install_;
    std::vector<System::Firmware> files_;
};

// Service work that somebody does by hand, one picture after another, and then confirms.
class CareGuideScreen : public Screen {
public:
    // One page of the guide.
    struct Step {
        std::string title;
        std::string text;
        // One of the firmware's own pictures.
        std::string picture;
    };
    // The steps, and the question at the end of them.
    struct Guide {
        std::vector<Step> steps;
        std::string question;
        std::string consequence;
        // Records the work. Returns whether the printer took it.
        std::function<bool()> done;
    };
    CareGuideScreen(Ui& ui, Guide guide) : Screen(ui), guide_(std::move(guide)) {}
    void build() override;
    bool leave() override;
    bool keep_awake() const override { return true; }

private:
    const Guide guide_;
    std::size_t step_ = 0;
};
// How to replace the filter in the top cover, and how to grease the toolheads and clean their contacts.
void open_filter_guide(Ui& ui);
void open_toolhead_guide(Ui& ui);

// Regulatory information.
class CertificationScreen : public Screen {
public:
    using Screen::Screen;
    void build() override;
};
