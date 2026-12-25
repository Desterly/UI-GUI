// Time-lapse recordings.

#include "ui/screens/timelapse.hpp"

#include "device/storage.hpp"
#include "ui/ui.hpp"

#include <algorithm>
#include <unistd.h>

namespace {
// LVGL lays out every row, so a very long list would slow the whole interface.
constexpr std::size_t most_rows = 50;
constexpr int row_pitch = 61;
}

// Asks for a fresh list.
TimelapseScreen::TimelapseScreen(Ui& ui) : Screen(ui), first_(state_.timelapses_generation)
{
    printer_.query(Query::timelapses);
    if (ui_.storage()) revision_ = ui_.storage()->snapshot().revision;
}

// The list, and what can be done with the selected recordings.
void TimelapseScreen::build()
{
    header("Export Time-lapse");
    list_ = make_.scroll(root_, 57, 195);
    notice(264, 14, 120, 2);
    remove_ = make_.button(root_, "Delete", 140, 261, 100, 48, [this] { remove_chosen(); });
    export_ = make_.button(root_, "Export to USB", 248, 261, 142, 48, [this] { export_chosen(); }, true);
    fill();
}

// Only as many as the list can show without getting slow.
std::vector<const Timelapse*> TimelapseScreen::videos() const
{
    std::vector<const Timelapse*> result;
    for (const auto& video : state_.timelapses) result.push_back(&video);
    std::stable_sort(result.begin(), result.end(), [](const Timelapse* left, const Timelapse* right) { return left->date > right->date; });
    if (result.size() > most_rows) result.resize(most_rows);
    return result;
}

// The progress of a copy, or how many are selected.
std::string TimelapseScreen::hint() const
{
    if (ui_.storage()) {
        const auto storage = ui_.storage()->snapshot();
        if (storage.busy && storage.total) {
            return "Exporting " + std::to_string(storage.done + 1) + " of " + std::to_string(storage.total) + "...";
        }
    }
    if (!chosen_.empty()) return std::to_string(chosen_.size()) + " selected";
    return state_.timelapses.size() > most_rows ? "The newest " + std::to_string(most_rows) + " are shown" : "";
}

// Reports finished copies, and fills the list again when it has changed.
void TimelapseScreen::update()
{
    if (ui_.storage()) {
        const auto storage = ui_.storage()->snapshot();
        if (storage.revision != revision_ && !storage.busy) {
            revision_ = storage.revision;
            say(storage.message);
        }
        Widgets::enable(export_, !chosen_.empty() && !storage.busy);
    } else {
        Widgets::enable(export_, false);
    }
    Widgets::enable(remove_, !chosen_.empty());
    if (shown_ != state_.timelapses_generation) {
        for (auto id = chosen_.begin(); id != chosen_.end();) {
            const bool gone = std::none_of(state_.timelapses.begin(), state_.timelapses.end(),
                                           [&id](const Timelapse& video) { return video.id == *id; });
            id = gone ? chosen_.erase(id) : std::next(id);
        }
        fill();
    }
}

// Keeps the position in the list.
void TimelapseScreen::fill()
{
    shown_ = state_.timelapses_generation;
    const auto scroll = lv_obj_get_scroll_y(list_);
    lv_obj_clean(list_);
    int index = 0;
    for (const auto* video : videos()) add_row(index++, *video);
    if (!index) {
        make_.text(list_, !state_.timelapses_error.empty() ? state_.timelapses_error :
                          state_.timelapses_generation == first_ ? "Loading files..." : "No timelapse videos available",
                   12, 14, 340, theme().body, theme().subtle, 3);
    }
    lv_obj_scroll_to_y(list_, scroll, LV_ANIM_OFF);
}

// One recording, with its picture, name, date and length.
void TimelapseScreen::add_row(int index, const Timelapse& video)
{
    const bool chosen = chosen_.count(video.id) != 0;
    const int width = make_.entry_width(list_);
    auto* item = make_.tile(list_, 0, index * row_pitch, width, 57, [this, id = video.id] {
        if (!chosen_.erase(id)) chosen_.insert(id);
        fill();
    });
    const auto& picture = video.picture;
    const bool drawable = picture.size() > 4 && picture.compare(picture.size() - 4, 4, ".png") == 0 &&
                          access(picture.c_str(), R_OK) == 0;
    if (drawable) {
        auto* image = lv_image_create(item);
        lv_obj_remove_flag(image, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_pos(image, make_.x(6), make_.y(4));
        lv_obj_set_size(image, make_.x(64), make_.y(48));
        lv_image_set_src(image, ("A:" + picture).c_str());
        lv_image_set_inner_align(image, LV_IMAGE_ALIGN_STRETCH);
    } else {
        make_.text(item, LV_SYMBOL_VIDEO, 28, 19, 30, theme().strong, theme().subtle);
    }
    make_.text(item, video.name.empty() ? video.id : video.name, 82, 7, width - 124, theme().strong, theme().ink);
    make_.text(item, video.date + (video.length.empty() ? "" : " | " + video.length), 82, 31, width - 124, theme().small, theme().subtle);
    make_.check_box(item, width - 33, 18, chosen);
}

// Copies the selected recordings to the USB drive.
void TimelapseScreen::export_chosen()
{
    auto* storage = ui_.storage();
    if (!storage) return;
    if (!storage->usb_ready()) {
        say("Insert a USB drive first");
        return;
    }
    if (state_.active() && chosen_.size() > 1) {
        // Copying keeps the processor busy that also feeds the print.
        say("Export one video at a time during a print");
        return;
    }
    std::vector<Storage::Video> files;
    for (const auto& video : state_.timelapses) {
        if (chosen_.count(video.id)) files.push_back({video.video, (video.name.empty() ? "" : video.name + "-") + video.id});
    }
    if (!storage->export_videos(files)) {
        say("Another file operation is still running");
        return;
    }
    say({});
    chosen_.clear();
    fill();
}

// Deletes the selected recordings after asking.
void TimelapseScreen::remove_chosen()
{
    const auto count = chosen_.size();
    dialogs_.warn("Delete Time-lapse", "Delete " + std::to_string(count) + (count == 1 ? " video" : " videos") + "? This cannot be undone.", "Delete",
                     [this] {
        const bool accepted = printer_.remove_timelapses({chosen_.begin(), chosen_.end()});
        if (accepted) chosen_.clear();
        report(accepted);
        fill();
    });
}
