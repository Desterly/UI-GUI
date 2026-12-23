// A print job while it is being set up: which toolhead prints which filament, and whether that fits.

#include "ui/print_draft.hpp"

#include "printer/filament_catalog.hpp"
#include "printer/job_file.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <type_traits>
#include <utility>

namespace {
// In lower case, for comparing names.
std::string lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

// Slicers and firmware spell the nozzle types differently. This turns both into one spelling.
std::string normal_nozzle_type(const std::string& text)
{
    const auto type = lower(text);
    return type.find("high") != std::string::npos ? "high_flow" : type.find("standard") != std::string::npos ? "standard" : "";
}

// How different two colors are. 0 means the same.
int color_distance(uint32_t a, uint32_t b)
{
    int sum = 0;
    for (const int shift : {0, 8, 16}) {
        const int difference = static_cast<int>(a >> shift & 255) - static_cast<int>(b >> shift & 255);
        sum += difference * difference;
    }
    return sum;
}

// With one decimal, such as "0.4 mm".
std::string millimeters(double value)
{
    char text[16];
    std::snprintf(text, sizeof text, "%.1f mm", value);
    return text;
}
}

// Asks for the file's details right away. Packages are read by the preview loader instead.
PrintDraft::PrintDraft(std::string path, const PrinterState& state, Moonraker& printer, bool match_filament)
    : path_(std::move(path)), state_(state), match_filament_(match_filament)
{
    if (package()) return;
    printer.query(Query::metadata, path_);
    if (!on_usb()) printer.query(Query::thumbnails, path_);
}

// Whether the file has to be copied before it can print.
bool PrintDraft::on_usb() const { return is_on_usb(path_); }
// Whether the file has plates to choose from.
bool PrintDraft::package() const { return is_package(path_); }

// Selects the first plate of a package, and matches the toolheads once everything is known.
bool PrintDraft::update()
{
    const bool matches = state_.file.path == path_;
    const bool changed = preview_.update(state_.gcodes_root, path_, options.plate,
                                         !package() && matches ? state_.file.thumbnail : "");
    if (changed && package() && !plates().empty() && !plate()) options.plate = plates().front().number;
    if (!tools_assigned_ && ready()) match_tools();
    return changed;
}

// Packages need a plate, and other files need their details.
bool PrintDraft::ready() const
{
    if (package()) return plate() && error().empty();
    return state_.file.path == path_ && !state_.file.pending && error().empty();
}

// From whichever part reads this kind of file.
std::string PrintDraft::error() const
{
    if (package()) return preview_.data().error;
    return state_.file.path == path_ ? state_.file.error : "";
}

// Whether there is another plate in that direction.
bool PrintDraft::can_step_plate(int direction) const
{
    const auto* current = plate();
    if (!current) return false;
    const auto index = current - plates().data() + direction;
    return index >= 0 && index < static_cast<std::ptrdiff_t>(plates().size());
}

// Another plate can use other filaments, so the toolheads are matched again.
void PrintDraft::step_plate(int direction)
{
    if (!can_step_plate(direction)) return;
    const int number = plate()[direction].number;
    // Another plate can use other filaments, so its options start fresh.
    options = {};
    options.plate = number;
    chosen_slots_.clear();
    tools_assigned_ = false;
}

// Empty as long as the file is being read.
const std::vector<int>& PrintDraft::slots() const
{
    static const std::vector<int> none;
    if (package()) return plate() ? plate()->tools : none;
    return state_.file.path == path_ ? state_.file.used_slots : none;
}

// Collects what the slicer wrote about a slot. Whatever it left out stays empty.
PrintDraft::Filament PrintDraft::expected(int slot) const
{
    Filament result;
    const auto at = [](const auto& list, std::size_t index) {
        using Value = typename std::decay_t<decltype(list)>::value_type;
        return index < list.size() ? list[index] : Value{};
    };
    const auto index = static_cast<std::size_t>(slot);
    const auto fill_nozzle = [&](const std::vector<double>& sizes, const std::vector<std::string>& types) {
        // One entry stands for every toolhead.
        const double size = sizes.size() == 1 ? sizes.front() : at(sizes, index);
        if (size > 0) result.nozzle = size;
        result.nozzle_type = normal_nozzle_type(types.size() == 1 ? types.front() : at(types, index));
    };
    if (package()) {
        const auto* current = plate();
        if (!current) return result;
        const auto entry = std::find(current->tools.begin(), current->tools.end(), slot) - current->tools.begin();
        result.material = at(current->materials, entry);
        const auto color = at(current->colors, entry);
        if (color.size() >= 7 && color.front() == '#') {
            result.color = static_cast<uint32_t>(std::strtoul(color.substr(1, 6).c_str(), nullptr, 16));
        }
        fill_nozzle(current->nozzles, current->nozzle_types);
    } else if (state_.file.path == path_) {
        result.material = at(state_.file.materials, index);
        result.color = at(state_.file.colors, index);
        fill_nozzle(state_.file.nozzles, state_.file.nozzle_types);
    }
    return result;
}

// Prefers the same material in the closest color. Without a match, the toolhead with the same number is used.
int PrintDraft::best_tool(int slot) const
{
    const int own = slot < tool_count ? slot : -1;
    const auto wanted = expected(slot);
    if (!match_filament_ || wanted.material.empty()) return own;
    int best = -1;
    int best_distance = 0;
    for (int tool = 0; tool < tool_count; ++tool) {
        const auto& loaded = state_.filament[tool];
        if (loaded.loaded == false || lower(loaded.material) != lower(wanted.material)) continue;
        // Among equals, the tool with the same number as the slot.
        const int distance = (wanted.color && loaded.color ? color_distance(*wanted.color, *loaded.color) : 0) * 2 + (tool != own);
        if (best < 0 || distance < best_distance) {
            best = tool;
            best_distance = distance;
        }
    }
    return best < 0 ? own : best;
}

// Remembered, so that match_tools() leaves this slot alone.
void PrintDraft::choose_tool(int slot, int tool)
{
    options.mapping[slot] = tool;
    chosen_slots_.insert(slot);
}

// Only touches slots that the user has not decided.
void PrintDraft::match_tools()
{
    if (!ready()) return;
    tools_assigned_ = true;
    for (const int slot : slots()) {
        if (!chosen_slots_.count(slot)) options.mapping[slot] = best_tool(slot);
    }
}

// Compares material, nozzle size and nozzle type of the file with what is installed.
std::vector<PrintDraft::Issue> PrintDraft::issues(int slot, int tool) const
{
    if (tool < 0) return {{true, "No toolhead assigned"}};
    std::vector<Issue> result;
    const auto& loaded = state_.filament[tool];
    const auto& nozzle = state_.tools[tool];
    const auto wanted = expected(slot);
    if (loaded.loaded == false) result.push_back({true, "No filament loaded"});
    else if (loaded.material.empty() || loaded.material == "NONE") {
        if (loaded.loaded) result.push_back({false, "Loaded filament is not known"});
    } else if (!wanted.material.empty() && lower(wanted.material) != lower(loaded.material)) {
        result.push_back({false, "Sliced for " + wanted.material + ", loaded " + loaded.material});
    }
    if (wanted.nozzle && nozzle.nozzle_diameter && std::abs(*wanted.nozzle - *nozzle.nozzle_diameter) > .01) {
        result.push_back({false, "Sliced for a " + millimeters(*wanted.nozzle) + " nozzle, installed " +
                                     millimeters(*nozzle.nozzle_diameter)});
    }
    const auto installed = normal_nozzle_type(nozzle.nozzle_type);
    if (!wanted.nozzle_type.empty() && !installed.empty() && wanted.nozzle_type != installed) {
        result.push_back({false, installed == "high_flow" ? "Sliced for a standard nozzle, installed high flow"
                                                          : "Sliced for a high flow nozzle, installed standard"});
    }
    if (nozzle.nozzle_diameter && *nozzle.nozzle_diameter < .3 && !fits_fine_nozzle(loaded.material, loaded.subtype)) {
        result.push_back({false, loaded.material + " can clog a 0.2 mm nozzle"});
    }
    return result;
}

// Collects the issues of every slot and of the file itself, the blocking ones first.
std::vector<PrintDraft::Issue> PrintDraft::issues() const
{
    std::vector<Issue> all;
    for (const int slot : slots()) {
        for (auto& issue : issues(slot, options.mapping[slot])) {
            issue.text = "Filament " + std::to_string(slot + 1) + ": " + issue.text;
            all.push_back(std::move(issue));
        }
    }
    if (!package() && state_.file.path == path_ && state_.file.bed_temperature == 0.) {
        all.push_back({false, "This file leaves the bed cold, so the print may come loose"});
    }
    std::stable_partition(all.begin(), all.end(), [](const Issue& issue) { return issue.blocking; });
    return all;
}
