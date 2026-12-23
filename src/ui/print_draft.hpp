// A print job while it is being set up.

#pragma once

#include "printer/moonraker.hpp"
#include "ui/preview_loader.hpp"

#include <set>
#include <string>
#include <vector>

// A job being prepared: the chosen file, its plate and the print options. The file, filament setup
// and preference screens share one draft.
class PrintDraft {
public:
    // `match_filament` picks each tool by what is loaded in it, instead of by its number.
    PrintDraft(std::string path, const PrinterState& state, Moonraker& printer, bool match_filament = true);

    // The file, relative to the print directory.
    const std::string& path() const { return path_; }
    // See is_on_usb() and is_package().
    bool on_usb() const;
    bool package() const;

    // Reads metadata and previews as they arrive. Returns true when the preview changed.
    bool update();
    // The file is understood well enough to go on.
    bool ready() const;
    // Why the file cannot be used, or empty.
    std::string error() const;

    // The plates of a package. Other files have none.
    const std::vector<PlatePreview>& plates() const { return preview_.data().plates; }
    const PlatePreview* plate() const { return preview_.plate(options.plate); }
    // Selects the plate before (-1) or after (1) this one.
    bool can_step_plate(int direction) const;
    void step_plate(int direction);

    // The filament slots that this file, or its selected plate, prints with.
    const std::vector<int>& slots() const;
    // What the file expects in one of its slots.
    struct Filament {
        std::string material;
        std::optional<uint32_t> color;
        std::optional<double> nozzle;
        // "standard" or "high_flow", or empty.
        std::string nozzle_type;
    };
    Filament expected(int slot) const;

    // Something about an assignment that needs attention.
    struct Issue {
        // The print cannot start like this. Otherwise the user may know better.
        bool blocking;
        std::string text;
    };
    // What does not fit when `slot` is printed with `tool`, the most serious first.
    std::vector<Issue> issues(int slot, int tool) const;
    // All issues of the current assignment.
    std::vector<Issue> issues() const;

    // The user picked this tool. It stays when the others are matched again.
    void choose_tool(int slot, int tool);
    // Matches the other slots with what is loaded now.
    void match_tools();

    JobOptions options;

private:
    // The toolhead that fits a slot best.
    int best_tool(int slot) const;

    std::string path_;
    const PrinterState& state_;
    PreviewLoader preview_;
    bool match_filament_;
    bool tools_assigned_ = false;
    std::set<int> chosen_slots_;
};
