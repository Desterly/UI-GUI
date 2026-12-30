// The spools of a Spoolman server: what is left on them, and which toolhead uses which.

#include "ui/screens/spools.hpp"

#include "ui/screens/filament.hpp"
#include "ui/screens/format.hpp"
#include "ui/ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
constexpr double low_grams = 300;
constexpr double very_low_grams = 200;
constexpr int page_size = 20;
constexpr int spool_pitch = 57;

std::string rounded(double value) { return std::to_string(std::lround(value)); }

std::string numbered(int id) { return "#" + std::to_string(id); }

// Brand and number, or only the number.
std::string origin(const Spool& spool) { return (spool.brand.empty() ? "" : spool.brand + " ") + numbered(spool.id); }

// How full a spool is, in percent. Unknown weights show an empty bar.
int fill_level(const Spool& spool)
{
    return spool.grams && spool.full_grams && *spool.full_grams > 0 ? static_cast<int>(std::lround(*spool.grams * 100 / *spool.full_grams)) : 0;
}

void show_level(lv_obj_t* meter, const Spool& spool)
{
    Widgets::set_meter(meter, fill_level(spool));
    Widgets::set_background(lv_obj_get_child(meter, 0), weight_color(spool));
}

lv_obj_t* to_right(lv_obj_t* label)
{
    Widgets::align_right(label);
    return label;
}
}

std::string weight_left(const Spool& spool) { return spool.grams ? rounded(*spool.grams) + " g left" : "Weight unknown"; }

std::string weight(const Spool& spool) { return spool.grams ? rounded(*spool.grams) + " g" : "--"; }

uint32_t weight_color(const Spool& spool)
{
    if (!spool.grams) return theme().subtle;
    // As it is shown, so that "300 g" is never yellow.
    const auto grams = std::lround(*spool.grams);
    return grams >= low_grams ? theme().good : grams >= very_low_grams ? theme().caution : theme().bad;
}

bool needs_spool(const PrinterState& state, int tool) { return needs_profile(state.filament[tool]) && state.has_new_tag(tool); }

// The weights may have changed since the last visit.
SpoolmanScreen::SpoolmanScreen(Ui& ui) : Screen(ui) { printer_.query(Query::spoolman); }

// An upright gauge for each toolhead. Without the server there is nothing to show but that.
void SpoolmanScreen::build()
{
    header("Spoolman", false);
    unreachable_ = state_.spoolman.connected == false;
    if (unreachable_) {
        auto* title = make_.text(root_, "Can't reach Spoolman", 14, 108, 376, theme().title, theme().ink);
        auto* detail = make_.text(root_, "Check that the Spoolman server is on and connected to the network.", 34, 146, 336,
                                  theme().body, theme().subtle, 2);
        for (auto* label : {title, detail}) Widgets::align_center(label);
        make_.button(root_, "Try again", 91, 215, 220, 56, [this] { printer_.query(Query::spoolman); });
        return;
    }
    // The tags are read again, and the weights as well.
    make_.button(root_, LV_SYMBOL_REFRESH, 220, 10, 52, 38, [this] {
        printer_.query(Query::spoolman);
        report(printer_.read_tags({0, 1, 2, 3}));
    });
    make_.button(root_, "All spools", 280, 10, 110, 38, [this] { ui_.open<SpoolsScreen>(); });
    for (int tool = 0; tool < tool_count; ++tool) {
        auto& view = cards_[tool];
        auto* card = make_.tile(root_, 14 + 96 * tool, 56, 88, 230, [this, tool] {
            if (const int id = state_.filament[tool].spool; id > 0) ui_.open<SpoolScreen>(id, tool);
            else ui_.open<SpoolsScreen>(tool);
        });
        make_.fitting_text(card, tool_title(tool), 8, 5, 76, theme().small, theme().subtle);
        view.level = make_.level(card, 8, 31, 42, 98);
        view.full = make_.text(card, "", 53, 24, 34, theme().small, theme().subtle);
        view.half = make_.text(card, "", 53, 71, 34, theme().small, theme().subtle);
        make_.text(card, "0", 53, 116, 34, theme().small, theme().subtle);
        view.weight = make_.text(card, "", 8, 134, 78, theme().title, theme().ink);
        view.title = make_.text(card, "", 8, 163, 76, theme().small, theme().ink, 2);
        view.number = make_.text(card, "", 8, 205, 76, theme().small, theme().subtle);
        view.detail = make_.text(card, "", 8, 186, 76, theme().small, theme().caution, 2);
    }
    notice(292);
}

// A spool, a tag that belongs to none, or neither.
void SpoolmanScreen::update()
{
    if (unreachable_ != (state_.spoolman.connected == false)) {
        ui_.rebuild();
        return;
    }
    if (unreachable_) return;
    for (int tool = 0; tool < tool_count; ++tool) {
        const auto& slot = state_.filament[tool];
        const auto& view = cards_[tool];
        const auto* spool = slot.spool > 0 ? state_.spoolman.find(slot.spool) : nullptr;
        const bool new_tag = state_.has_new_tag(tool);
        make_.set(view.title, spool ? spool->title() : slot.spool > 0 ? "Loading..." : new_tag ? "New tag" : "No spool");
        make_.set(view.number, slot.spool > 0 ? numbered(slot.spool) : "");
        make_.set(view.detail, slot.spool > 0 ? "" : new_tag ? "Tap to link a spool" : "Tap to choose one");
        Widgets::set_text_color(view.detail, new_tag ? theme().caution : theme().subtle);
        make_.set(view.weight, spool ? weight(*spool) : "");
        if (spool) Widgets::set_text_color(view.weight, weight_color(*spool));
        const bool scaled = spool && spool->full_grams;
        make_.set(view.full, scaled ? rounded(*spool->full_grams) : "");
        make_.set(view.half, scaled ? rounded(*spool->full_grams / 2) : "");
        Widgets::set_level(view.level, spool ? fill_level(*spool) : 0, spool ? spool->color.value_or(theme().subtle) : theme().subtle);
    }
}

SpoolsScreen::SpoolsScreen(Ui& ui, int tool) : Screen(ui), tool_(tool) { printer_.query(Query::spools); }

// The buttons at the top depend on whether there is something to match.
void SpoolsScreen::build()
{
    header(tool_ < 0 ? "Spools" : "Choose a spool", tool_ < 0);
    if (tool_ >= 0) {
        const bool new_tag = state_.has_new_tag(tool_);
        to_right(make_.fitting_text(root_, tool_title(tool_) + (new_tag ? ", new tag" : ""), 214, 20, 176, theme().small,
                            new_tag ? theme().caution : theme().subtle));
    }
    const auto refresh = [this] { printer_.query(Query::spools); };
    // The list is loaded again as well, because the spool may just have been added.
    const auto read = [this] {
        printer_.query(Query::spools);
        reading_ = printer_.read_tags({tool_});
        report(reading_);
    };
    has_matches_ = tool_ >= 0 && !matching_spools(state_.spoolman.spools, state_.filament[tool_].material, {}).empty();
    if (has_matches_) {
        make_.option(root_, "Best matches", 14, 57, 128, 40, [this] { show_matches(true); }, matches_);
        make_.option(root_, "All", 150, 57, 112, 40, [this] { show_matches(false); }, !matches_);
        make_.button(root_, "Read tag", 270, 57, 120, 40, read);
    } else if (tool_ >= 0) {
        make_.button(root_, "Read tag", 14, 57, 184, 40, read);
        // For filament that is not in Spoolman.
        make_.button(root_, "Enter by hand", 206, 57, 184, 40, [this] { ui_.open<ProfileScreen>(tool_); });
    } else {
        make_.button(root_, "Refresh", 14, 57, 376, 40, refresh);
    }
    list_ = make_.scroll(root_, 104, 164);
    notice(284, 14, 226);
    previous_ = make_.button(root_, LV_SYMBOL_LEFT, 250, 274, 44, 38, [this] { turn_page(-1); });
    page_label_ = make_.text(root_, "", 294, 284, 52, theme().small, theme().subtle);
    Widgets::align_center(page_label_);
    following_ = make_.button(root_, LV_SYMBOL_RIGHT, 346, 274, 44, 38, [this] { turn_page(1); });
    shown_.clear();
}

std::string SpoolsScreen::hint() const { return tool_ >= 0 ? "Not listed? Add it in Spoolman first." : ""; }

// Fills the list again when something in it has changed.
void SpoolsScreen::update()
{
    // Building the page again would close an open question.
    if (dialogs_.is_open()) return;
    if (reading_ && state_.filament[tool_].tag_read != TagRead::reading) {
        reading_ = false;
        // The spool is found, so there is nothing left to choose.
        if (state_.filament[tool_].tag_read == TagRead::matched) {
            ui_.back();
            return;
        }
    }
    const auto& spoolman = state_.spoolman;
    auto version = std::to_string(spoolman.generation) + "|" + std::to_string(spoolman.active) + (spoolman.pending ? "p" : "") +
                   (spoolman.connected == false ? "u" : "");
    for (const auto& slot : state_.filament) version += "|" + std::to_string(slot.spool);
    if (version == shown_) return;
    // Keep the list while it is only being refreshed.
    if (spoolman.pending && !spoolman.spools.empty() && !shown_.empty()) return;
    if (tool_ >= 0 && has_matches_ == matching_spools(spoolman.spools, state_.filament[tool_].material, {}).empty()) {
        ui_.rebuild();
        return;
    }
    shown_ = version;
    fill();
}

void SpoolsScreen::show_matches(bool on)
{
    matches_ = on;
    page_ = 0;
    ui_.rebuild();
}

void SpoolsScreen::turn_page(int direction)
{
    page_ = std::clamp(page_ + direction, 0, pages_ - 1);
    fill();
    lv_obj_scroll_to_y(list_, 0, LV_ANIM_OFF);
}

int SpoolsScreen::user_of(int id) const
{
    for (int tool = 0; tool < tool_count; ++tool) {
        if (state_.filament[tool].spool == id) return tool;
    }
    return -1;
}

// Color, name and brand on the left. What is left, and who uses it, on the right.
void SpoolsScreen::add_row(int index, const Spool& spool)
{
    const int width = make_.entry_width(list_);
    auto* row = make_.tile(list_, 0, index * spool_pitch, width, 52, [this, id = spool.id] { choose(id); });
    make_.patch(row, 8, 8, 30, 36, spool.color.value_or(theme().track));
    make_.text(row, spool.title(), 48, 5, 192, theme().strong, theme().ink);
    make_.text(row, origin(spool), 48, 28, 170, theme().small, theme().subtle);
    to_right(make_.text(row, weight(spool), width - 126, 5, 96, theme().strong, weight_color(spool)));
    const int user = state_.spoolman.can_link() ? user_of(spool.id) : -1;
    const bool active = !state_.spoolman.can_link() && state_.spoolman.active == spool.id;
    to_right(make_.fitting_text(row, user >= 0 ? tool_title(user) : active ? "In use" : spool.last_used.empty() ? "Unused" : spool.last_used,
                        width - 140, 28, 110, theme().small, user >= 0 || active ? theme().ink : theme().subtle));
    make_.text(row, LV_SYMBOL_RIGHT, width - 24, 17, 18, theme().small, theme().subtle);
}

// Shows the current part of the list, or says why it is empty.
void SpoolsScreen::fill()
{
    lv_obj_clean(list_);
    const auto& spoolman = state_.spoolman;
    std::vector<const Spool*> spools;
    if (has_matches_ && matches_) {
        spools = matching_spools(spoolman.spools, state_.filament[tool_].material, state_.filament[tool_].color);
    } else {
        for (const auto& spool : spoolman.spools) spools.push_back(&spool);
    }
    const int count = static_cast<int>(spools.size());
    pages_ = std::max(1, (count + page_size - 1) / page_size);
    page_ = std::min(page_, pages_ - 1);
    for (int index = page_ * page_size; index < std::min(count, (page_ + 1) * page_size); ++index) {
        add_row(index - page_ * page_size, *spools[index]);
    }
    if (!count) {
        make_.text(list_, spoolman.connected == false ? "Can't reach Spoolman" : spoolman.pending ? "Loading spools..." :
                          !spoolman.error.empty() ? spoolman.error : "There are no spools in Spoolman",
                   12, 14, 340, theme().body, theme().subtle, 3);
    }
    for (auto* widget : {previous_, page_label_, following_}) Widgets::show(widget, pages_ > 1);
    make_.set(page_label_, std::to_string(page_ + 1) + " / " + std::to_string(pages_));
    Widgets::enable(previous_, page_ > 0);
    Widgets::enable(following_, page_ + 1 < pages_);
}

// Says exactly what will happen, because linking a tag also changes Spoolman.
void SpoolsScreen::choose(int id)
{
    if (tool_ < 0) {
        ui_.open<SpoolScreen>(id);
        return;
    }
    const auto* spool = state_.spoolman.find(id);
    if (!spool) return;
    const auto& tag = state_.filament[tool_].tag;
    auto message = spool->title() + " (" + numbered(id) + ") will be used on " + tool_title(tool_) + ".";
    const bool linking = !tag.empty() && !spool->has_tag(tag);
    if (linking) message += " The tag is linked to it, so the printer recognizes this spool next time.";
    if (const int user = user_of(id); user >= 0 && user != tool_) message += " It is also set on " + tool_title(user) + ".";
    dialogs_.confirm(linking ? "Link this tag?" : "Use this spool?", message, linking ? "Link and use" : "Use spool", [this, id] {
        const bool accepted = printer_.assign_spool(tool_, id);
        report(accepted);
        // The page before shows how it goes on.
        if (accepted) ui_.back();
    }, "Cancel");
}

SpoolScreen::SpoolScreen(Ui& ui, int id, int tool) : Screen(ui), id_(id), tool_(tool)
{
    printer_.query(Query::spool, std::to_string(id));
}

// The spool may be changed while the page is open.
int SpoolScreen::current() const { return tool_ >= 0 ? state_.filament[tool_].spool : id_; }

std::string SpoolScreen::version() const
{
    return std::to_string(current()) + "|" + std::to_string(state_.spoolman.generation) + "|" + std::to_string(state_.spoolman.active);
}

// Everything that is known, and what can be done with it.
void SpoolScreen::build()
{
    header(tool_ >= 0 ? tool_title(tool_) : "Spool " + numbered(id_));
    shown_ = version();
    const int id = current();
    const auto* spool = id > 0 ? state_.spoolman.find(id) : nullptr;
    auto* card = make_.panel(root_, 14, 57, 376, 180);
    if (!spool) {
        make_.text(card, id > 0 ? "No details for spool " + numbered(id) : "No spool", 16, 14, 344, theme().strong, theme().subtle);
    } else {
        make_.patch(card, 10, 10, 44, 160, spool->color.value_or(theme().track));
        make_.heading(card, spool->title(), 68, 8, 226);
        to_right(make_.text(card, numbered(id), 300, 13, 64, theme().body, theme().subtle));
        auto kind = spool->brand;
        const auto add = [&kind](const std::string& part) { if (!part.empty()) kind += (kind.empty() ? "" : ", ") + part; };
        add(spool->material);
        if (spool->diameter) {
            char text[16];
            std::snprintf(text, sizeof text, "%.2f mm", *spool->diameter);
            add(text);
        }
        make_.text(card, kind, 68, 40, 296, theme().body, theme().subtle);
        make_.text(card, weight_left(*spool), 68, 67, 130, theme().strong, weight_color(*spool));
        std::string rest = spool->full_grams ? "of " + rounded(*spool->full_grams) + " g" : "";
        if (spool->meters) rest += (rest.empty() ? "" : ", ") + ("about " + rounded(*spool->meters) + " m");
        to_right(make_.text(card, rest, 198, 70, 166, theme().small, theme().subtle));
        show_level(make_.meter(card, 68, 97, 296, 11), *spool);
        make_.text(card, spool->last_used.empty() ? "Never used" : "Last used " + spool->last_used, 68, 120, 160, theme().small, theme().subtle);
        to_right(make_.text(card, spool->location, 228, 120, 136, theme().small, theme().subtle));
        make_.text(card, spool->tags.empty() ? "No tag linked" : spool->tags.size() == 1 ? "Tag linked" :
                         std::to_string(spool->tags.size()) + " tags linked", 68, 147, 200, theme().small,
                   spool->tags.empty() ? theme().subtle : theme().good);
    }
    notice(241);
    if (tool_ >= 0) {
        make_.button(root_, id > 0 ? "Change spool" : "Choose spool", 14, 262, 120, 48,
                     [this] { ui_.open<SpoolsScreen>(tool_); });
        make_.button(root_, "Read tag", 142, 262, 120, 48, [this] { report(printer_.read_tags({tool_})); });
        auto* remove = make_.button(root_, "Remove spool", 270, 262, 120, 48, [this] {
            const bool tagged = !state_.filament[tool_].tag.empty();
            dialogs_.confirm("Remove this spool?", "Its use is not counted anymore on " + tool_title(tool_) + "." +
                             (tagged ? " The tag is also unlinked in Spoolman, so the printer will not recognize it." : ""),
                             "Remove", [this] { report(printer_.assign_spool(tool_, 0)); }, "Cancel");
        });
        Widgets::enable(remove, id > 0);
    } else if (!state_.spoolman.can_link()) {
        auto* use = make_.button(root_, state_.spoolman.active == id_ ? "In use" : "Use this spool", 14, 262, 376, 48,
                                 [this] { report(printer_.activate_spool(id_)); });
        Widgets::enable(use, state_.spoolman.active != id_);
    }
}

// Building the page again would close an open question.
void SpoolScreen::update()
{
    if (!dialogs_.is_open() && version() != shown_) ui_.rebuild();
}
