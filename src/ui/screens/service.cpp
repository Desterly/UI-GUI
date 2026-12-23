// Pages for support and service: firmware files and care guides.

#include "ui/screens/service.hpp"

#include "printer/job_file.hpp"
#include "ui/screens/format.hpp"
#include "ui/ui.hpp"

#include <cstdio>

// Looks for files when it opens. Refresh looks again.
FirmwareFilesScreen::FirmwareFilesScreen(Ui& ui, std::function<bool(const std::string& path)> install)
    : Screen(ui), install_(std::move(install))
{
    if (ui_.system()) files_ = ui_.system()->firmware_files();
}

// One row for each file, or how to provide one.
void FirmwareFilesScreen::build()
{
    header("Local Update");
    auto* list = make_.scroll(root_, 57, 200);
    int index = 0;
    for (const auto& file : files_) {
        const auto name = file_name(file.path);
        char size[24];
        std::snprintf(size, sizeof size, "%.0f MB", static_cast<double>(file.size) / (1024 * 1024));
        make_.row(list, index++, std::string(file.usb ? "USB" : "Local") + " | " + size + " | " + name, [this, name, path = file.path] {
            dialogs_.confirm("Confirm to update file", name + "\nThis takes about 5 minutes, and the printer restarts. Keep the power on. "
                             "The update can also bring the stock interface back.", "Install", [this, path] {
                if (install_(path)) ui_.back();
                else report(false);
            });
        });
    }
    if (!index) {
        make_.text(list, "No valid upgrade file detected", 12, 14, 418, &lv_font_montserrat_16, theme::subtle);
        make_.text(list, "Put the firmware file in the top directory of a USB drive, and connect the drive to the printer.",
                   12, 44, 418, &lv_font_montserrat_14, theme::subtle, 3);
    }
    notice(271, 14, 270, 2);
    make_.button(root_, "Refresh", 322, 263, 144, 43, [this] {
        if (ui_.system()) files_ = ui_.system()->firmware_files();
        ui_.rebuild();
    });
}

// Text and picture of the current step. The last one asks whether the work is done.
void CareGuideScreen::build()
{
    const auto& step = guide_.steps[step_];
    header(step.title);
    make_.text(root_, step.text, 14, 56, 452, &lv_font_montserrat_16, theme::subtle, 2);
    ui_.picture(root_, step.picture, 14, 98, 452, 158);
    notice(271, 14, 298, 2);
    const bool last = step_ + 1 == guide_.steps.size();
    make_.button(root_, last ? "Done" : "Next", 322, 263, 144, 43, [this, last] {
        if (!last) {
            ++step_;
            ui_.rebuild();
            return;
        }
        dialogs_.confirm(guide_.question, guide_.consequence, "Confirm", [this] {
            if (guide_.done()) {
                step_ = 0;
                ui_.back();
            } else {
                report(false);
            }
        });
    }, true);
}

// Back goes one step back.
bool CareGuideScreen::leave()
{
    if (!step_) return true;
    --step_;
    ui_.rebuild();
    return false;
}

// A single step, which resets the working time.
void open_filter_guide(Ui& ui)
{
    ui.open<CareGuideScreen>(CareGuideScreen::Guide{
        {{"Replace Filter", "Open the filter cover, take the old filter out and put the new one in.", "png/change_filter.png"}},
        "Confirm Filter Replacement?", "The working time of the filter starts again from zero.",
        [&ui] { return ui.printer().reset_filter(); }});
}

// Two steps, which reset the count of toolhead changes.
void open_toolhead_guide(Ui& ui)
{
    ui.open<CareGuideScreen>(CareGuideScreen::Guide{
        {{"Apply Lithium Grease", "Put lithium grease on the 3 steel balls of each toolhead.", "png/toolhead_add_grease.png"},
         {"Clean Pogo Pins", "Wipe the contact pins of all toolheads and of the carriage with the cloth that came with the printer.",
          "png/toolhead_clean_pogo.png"}},
        "Maintenance Complete", "The count of toolhead changes since the last lubrication starts again.",
        [&ui] { return ui.printer().reset_lubrication(); }});
}

// Only text.
void CertificationScreen::build()
{
    header("Certifications", false);
    // The statement that 47 CFR 15.19 requires.
    make_.text(root_, "This device complies with part 15 of the FCC Rules. Operation is subject to the following two conditions: "
                      "(1) This device may not cause harmful interference, and (2) this device must accept any interference received, "
                      "including interference that may cause undesired operation.",
               14, 66, 452, &lv_font_montserrat_16, theme::ink, 7);
    make_.text(root_, "Marks for other regions are on the label of the printer.", 14, 216, 452, &lv_font_montserrat_14, theme::subtle, 2);
}
