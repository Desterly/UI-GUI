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
std::string origin(const Spool& spool) { return (spool.brand.empty() ? "" : spool.brand + " | ") + numbered(spool.id); }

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

// A rounded patch of color. Taps go to what is behind it.
lv_obj_t* swatch(const Widgets& make, lv_obj_t* parent, int left, int top, int width, int height, std::optional<uint32_t> color)
{
    auto* patch = make.panel(parent, left, top, width, height);
    lv_obj_remove_flag(patch, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(patch, 8, 0);
    Widgets::set_background(patch, color.value_or(theme::border));
    return patch;
}

lv_obj_t* to_right(lv_obj_t* label)
{
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_RIGHT, 0);
    return label;
}
}

std::string weight_left(const Spool& spool) { return spool.grams ? rounded(*spool.grams) + " g left" : "Weight unknown"; }

uint32_t weight_color(const Spool& spool)
{
    if (!spool.grams) return theme::subtle;
    // As it is shown, so that "300 g" is never yellow.
    const auto grams = std::lround(*spool.grams);
    return grams >= low_grams ? theme::mint : grams >= very_low_grams ? theme::amber : theme::coral;
}

bool needs_spool(const PrinterState& state, int tool) { return needs_profile(state.filament[tool]) && state.has_new_tag(tool); }

// The weights may have changed since the last visit.
SpoolmanScreen::SpoolmanScreen(Ui& ui) : Screen(ui) { printer_.query(Query::spoolman); }

// Two rows of two toolheads. Without the server there is nothing to show but that.
void SpoolmanScreen::build()
{
    header("Spoolman");
    unreachable_ = state_.spoolman.connected == false;
    if (unreachable_) {
        auto* title = make_.text(root_, "Can't reach Spoolman", 20, 118, 440, &lv_font_montserrat_24, theme::ink);
        auto* detail = make_.text(root_, "Check that the Spoolman server is on and connected to the network.", 50, 156, 380,
                                  &lv_font_montserrat_16, theme::subtle, 2);
        for (auto* label : {title, detail}) lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        make_.button(root_, "Try Again", 129, 225, 222, 50, [this] { printer_.query(Query::spoolman); }, true);
        return;
    }
    for (int tool = 0; tool < tool_count; ++tool) {
        auto& view = cards_[tool];
        auto* card = make_.panel(root_, 14 + tool % 2 * 230, 57 + tool / 2 * 95, 222, 88);
        Widgets::on_click(card, [this, tool] {
            if (const int id = state_.filament[tool].spool; id > 0) ui_.open<SpoolScreen>(id, tool);
            else ui_.open<SpoolsScreen>(tool);
        });
        view.swatch = swatch(make_, card, 10, 11, 30, 66, {});
        make_.text(card, tool_title(tool), 51, 7, 100, &lv_font_montserrat_14, theme::subtle);
        view.number = to_right(make_.text(card, "", 152, 7, 60, &lv_font_montserrat_14, theme::subtle));
        view.title = make_.text(card, "", 51, 26, 161, &lv_font_montserrat_16, theme::ink);
        view.detail = make_.text(card, "", 51, 48, 165, &lv_font_montserrat_14, theme::subtle);
        view.meter = make_.meter(card, 51, 71, 160, 7);
    }
    notice(245);
    make_.button(root_, "All Spools", 14, 266, 222, 43, [this] { ui_.open<SpoolsScreen>(); });
    make_.button(root_, "Refresh", 244, 266, 222, 43, [this] { printer_.query(Query::spoolman); });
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
        make_.set(view.number, slot.spool > 0 ? numbered(slot.spool) : "");
        make_.set(view.title, spool ? spool->title() : slot.spool > 0 ? "Loading..." : new_tag ? "Unknown tag" : "No spool");
        make_.set(view.detail, spool ? weight_left(*spool) : slot.spool > 0 ? "" : new_tag ? "Tap to link a spool" : "Tap to choose one");
        Widgets::set_text_color(view.detail, spool ? weight_color(*spool) : new_tag ? theme::amber : theme::subtle);
        Widgets::set_background(view.swatch, spool ? spool->color.value_or(theme::border) : theme::border);
        Widgets::show(view.meter, spool && spool->grams);
        if (spool) show_level(view.meter, *spool);
    }
}

SpoolsScreen::SpoolsScreen(Ui& ui, int tool) : Screen(ui), tool_(tool) { printer_.query(Query::spools); }

// The buttons at the top depend on whether there is something to match.
void SpoolsScreen::build()
{
    header(tool_ < 0 ? "Spools" : "Choose a Spool", tool_ < 0);
    if (tool_ >= 0) {
        const bool new_tag = state_.has_new_tag(tool_);
        to_right(make_.text(root_, tool_title(tool_) + (new_tag ? " | New tag" : ""), 290, 20, 176, &lv_font_montserrat_14,
                            new_tag ? theme::amber : theme::subtle));
    }
    const auto refresh = [this] { printer_.query(Query::spools); };
    has_matches_ = tool_ >= 0 && !matching_spools(state_.spoolman.spools, state_.filament[tool_].material, {}).empty();
    if (has_matches_) {
        make_.button(root_, "Best Matches", 14, 57, 145, 40, [this] { show_matches(true); }, matches_);
        make_.button(root_, "All", 167, 57, 145, 40, [this] { show_matches(false); }, !matches_);
        make_.button(root_, "Refresh", 320, 57, 146, 40, refresh);
    } else if (tool_ >= 0) {
        make_.button(root_, "Refresh", 14, 57, 222, 40, refresh);
        // For filament that is not in Spoolman.
        make_.button(root_, "Enter by Hand", 244, 57, 222, 40, [this] { ui_.open<ProfileScreen>(tool_); });
    } else {
        make_.button(root_, "Refresh", 14, 57, 452, 40, refresh);
    }
    list_ = make_.scroll(root_, 104, 174);
    notice(290, 14, 270);
    previous_ = make_.button(root_, LV_SYMBOL_LEFT, 296, 283, 46, 32, [this] { turn_page(-1); });
    page_label_ = make_.text(root_, "", 345, 291, 72, &lv_font_montserrat_14, theme::subtle);
    lv_obj_set_style_text_align(page_label_, LV_TEXT_ALIGN_CENTER, 0);
    following_ = make_.button(root_, LV_SYMBOL_RIGHT, 420, 283, 46, 32, [this] { turn_page(1); });
    shown_.clear();
}

std::string SpoolsScreen::hint() const { return tool_ >= 0 ? "Not listed? Add it in Spoolman first." : ""; }

// Fills the list again when something in it has changed.
void SpoolsScreen::update()
{
    // Building the page again would close an open question.
    if (dialogs_.is_open()) return;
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
    auto* row = make_.button(list_, "", 0, index * spool_pitch, 447, 51, [this, id = spool.id] { choose(id); });
    swatch(make_, row, 9, 8, 34, 35, spool.color);
    make_.text(row, spool.title(), 56, 6, 250, &lv_font_montserrat_16, theme::ink);
    make_.text(row, origin(spool), 56, 28, 240, &lv_font_montserrat_14, theme::subtle);
    const auto weight = spool.grams ? rounded(*spool.grams) + " g" : "--";
    to_right(make_.text(row, weight, 310, 6, 98, &lv_font_montserrat_16, weight_color(spool)));
    const int user = state_.spoolman.can_link() ? user_of(spool.id) : -1;
    const bool active = !state_.spoolman.can_link() && state_.spoolman.active == spool.id;
    to_right(make_.text(row, user >= 0 ? tool_title(user) : active ? "In use" : spool.last_used.empty() ? "Unused" : spool.last_used,
                        298, 28, 110, &lv_font_montserrat_14, user >= 0 || active ? theme::amber : theme::subtle));
    make_.text(row, LV_SYMBOL_RIGHT, 421, 17, 18, &lv_font_montserrat_14, theme::subtle);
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
                   12, 14, 419, &lv_font_montserrat_16, theme::subtle, 3);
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
    dialogs_.confirm(linking ? "Link this tag?" : "Use this spool?", message, linking ? "Link and Use" : "Use Spool", [this, id] {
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
    auto* card = make_.panel(root_, 14, 57, 452, 180);
    if (!spool) {
        make_.text(card, id > 0 ? "No details for spool " + numbered(id) : "No spool", 16, 14, 420, &lv_font_montserrat_18, theme::subtle);
    } else {
        swatch(make_, card, 12, 12, 64, 156, spool->color);
        make_.heading(card, spool->title(), 92, 10, 280);
        to_right(make_.text(card, numbered(id), 372, 15, 66, &lv_font_montserrat_16, theme::subtle));
        auto kind = spool->brand;
        const auto add = [&kind](const std::string& part) { if (!part.empty()) kind += (kind.empty() ? "" : " | ") + part; };
        add(spool->material);
        if (spool->diameter) {
            char text[16];
            std::snprintf(text, sizeof text, "%.2f mm", *spool->diameter);
            add(text);
        }
        make_.text(card, kind, 92, 41, 346, &lv_font_montserrat_16, theme::subtle);
        make_.text(card, weight_left(*spool), 92, 69, 160, &lv_font_montserrat_18, weight_color(*spool));
        std::string rest = spool->full_grams ? "of " + rounded(*spool->full_grams) + " g" : "";
        if (spool->meters) rest += (rest.empty() ? "" : " | ") + ("about " + rounded(*spool->meters) + " m");
        to_right(make_.text(card, rest, 252, 72, 186, &lv_font_montserrat_14, theme::subtle));
        show_level(make_.meter(card, 92, 97, 346, 11), *spool);
        make_.text(card, spool->last_used.empty() ? "Never used" : "Last used " + spool->last_used, 92, 121, 190, &lv_font_montserrat_14, theme::subtle);
        to_right(make_.text(card, spool->location, 282, 121, 156, &lv_font_montserrat_14, theme::subtle));
        make_.text(card, spool->tags.empty() ? "No tag linked" : spool->tags.size() == 1 ? "Tag linked" :
                         std::to_string(spool->tags.size()) + " tags linked", 92, 147, 200, &lv_font_montserrat_14,
                   spool->tags.empty() ? theme::subtle : theme::mint);
    }
    notice(241);
    if (tool_ >= 0) {
        make_.button(root_, id > 0 ? "Change Spool" : "Choose Spool", 14, 262, 222, 47, [this] { ui_.open<SpoolsScreen>(tool_); }, true);
        auto* remove = make_.button(root_, "Remove Spool", 244, 262, 222, 47, [this] {
            const bool tagged = !state_.filament[tool_].tag.empty();
            dialogs_.confirm("Remove this spool?", "Its use is not counted anymore on " + tool_title(tool_) + "." +
                             (tagged ? " The tag is also unlinked in Spoolman, so the printer will not recognize it." : ""),
                             "Remove", [this] { report(printer_.assign_spool(tool_, 0)); }, "Cancel");
        });
        Widgets::enable(remove, id > 0);
    } else if (!state_.spoolman.can_link()) {
        auto* use = make_.button(root_, state_.spoolman.active == id_ ? "In Use" : "Use This Spool", 14, 262, 452, 47,
                                 [this] { report(printer_.activate_spool(id_)); }, true);
        Widgets::enable(use, state_.spoolman.active != id_);
    }
}

// Building the page again would close an open question.
void SpoolScreen::update()
{
    if (!dialogs_.is_open() && version() != shown_) ui_.rebuild();
}
