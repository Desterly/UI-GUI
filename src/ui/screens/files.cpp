// The list of print files, and the page for one of them.

#include "ui/screens/files.hpp"

#include "device/storage.hpp"
#include "printer/job_file.hpp"
#include "ui/screens/format.hpp"
#include "ui/screens/job.hpp"
#include "ui/ui.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <utility>

namespace {
// LVGL lays out every row, so a very long list would slow the whole interface.
constexpr int page_size = 50;
constexpr int row_pitch = 50;

// In KB or MB.
std::string size_text(long long bytes)
{
    char text[24];
    if (bytes < 1024 * 1024) std::snprintf(text, sizeof text, "%lld KB", (bytes + 1023) / 1024);
    else std::snprintf(text, sizeof text, "%.1f MB", static_cast<double>(bytes) / (1024 * 1024));
    return text;
}
}

// Results of earlier copies are not news, so the current revision is noted.
FilesScreen::FilesScreen(Ui& ui, bool usb) : Screen(ui), usb_(usb)
{
    printer_.query(Query::files);
    if (ui_.storage()) storage_revision_ = ui_.storage()->snapshot().revision;
}

// The buttons at the top depend on whether files are being selected.
void FilesScreen::build()
{
    previous_ = following_ = page_label_ = remove_ = export_ = nullptr;
    if (choosing_) {
        remove_ = make_.button(root_, "Delete", 14, 10, 100, 42, [this] { remove_chosen(); });
        export_ = make_.button(root_, "Export to USB", 122, 10, 146, 42, [this] { export_chosen(); });
        make_.button(root_, "Cancel", 276, 10, 114, 42, [this] { set_choosing(false); });
    } else {
        make_.option(root_, "Printer", 14, 10, 86, 42, [this] { select(false); }, !usb_);
        make_.option(root_, "USB", 108, 10, 86, 42, [this] { select(true); }, usb_);
        make_.button(root_, LV_SYMBOL_REFRESH, 242, 10, 52, 42, [this] { printer_.query(Query::files); });
        auto* pick = make_.button(root_, "Select", 302, 10, 88, 42, [this] { set_choosing(true); });
        Widgets::enable(pick, !usb_);
    }
    list_ = make_.scroll(root_, 60, 200);
    notice(279, 14, 226);
    previous_ = make_.button(root_, LV_SYMBOL_LEFT, 250, 267, 44, 42, [this] { turn_page(-1); });
    page_label_ = make_.text(root_, "", 294, 279, 52, theme().small, theme().subtle);
    Widgets::align_center(page_label_);
    following_ = make_.button(root_, LV_SYMBOL_RIGHT, 346, 267, 44, 42, [this] { turn_page(1); });
    shown_.clear();
}

// The progress of a copy, how many files are selected, or how many there are.
std::string FilesScreen::hint() const
{
    if (ui_.storage()) {
        const auto storage = ui_.storage()->snapshot();
        if (storage.busy && storage.total) {
            return "Exporting " + std::to_string(storage.done + 1) + " of " + std::to_string(storage.total) + "...";
        }
    }
    if (choosing_) return chosen_.empty() ? "Tap the files to delete or export." : std::to_string(chosen_.size()) + " selected";
    const auto count = std::count_if(state_.files.begin(), state_.files.end(),
                                     [this](const FileEntry& file) { return is_on_usb(file.path) == usb_; });
    return count ? std::to_string(count) + (count == 1 ? " file" : " files") : "";
}

// Leaving ends the selection first.
bool FilesScreen::leave()
{
    if (!choosing_) return true;
    set_choosing(false);
    return false;
}

// Switches between the printer and the USB drive.
void FilesScreen::select(bool usb)
{
    usb_ = usb;
    page_ = 0;
    lv_obj_scroll_to_y(list_, 0, LV_ANIM_OFF);
    ui_.rebuild();
}

// Starts or ends selecting files. Either way nothing is selected afterwards.
void FilesScreen::set_choosing(bool on)
{
    choosing_ = on;
    chosen_.clear();
    ui_.rebuild();
}

// Shows another part of a long list.
void FilesScreen::turn_page(int direction)
{
    page_ = std::clamp(page_ + direction, 0, pages_ - 1);
    fill();
    lv_obj_scroll_to_y(list_, 0, LV_ANIM_OFF);
}

// Deletes the selected files after asking.
void FilesScreen::remove_chosen()
{
    const auto count = chosen_.size();
    dialogs_.warn("Delete files", "Delete " + std::to_string(count) + (count == 1 ? " file" : " files") + " from the printer?", "Delete",
                     [this] {
        const bool accepted = printer_.remove_files(chosen_files());
        if (accepted) set_choosing(false);
        report(accepted);
    });
}

// Copies the selected files to the USB drive.
void FilesScreen::export_chosen()
{
    auto* storage = ui_.storage();
    if (!storage || !storage->usb_ready()) {
        say("Insert a USB drive first");
        return;
    }
    if (storage->export_to_usb(chosen_files())) set_choosing(false);
    else say("Another file operation is still running");
}

// Fills the list again when it has changed.
void FilesScreen::update()
{
    if (ui_.storage()) {
        const auto storage = ui_.storage()->snapshot();
        if (storage.revision != storage_revision_ && !storage.busy) {
            storage_revision_ = storage.revision;
            say(storage.message);
            printer_.query(Query::files);
        }
    }
    if (remove_) Widgets::enable(remove_, !chosen_.empty() && state_.idle());
    if (export_) Widgets::enable(export_, !chosen_.empty());
    const auto version = std::to_string(state_.files_generation) + (state_.files_pending ? "p" : "") +
                         (state_.connected ? "c" : "");
    if (version == shown_) return;
    // Keep the list while it is only being refreshed.
    if (state_.files_pending && !state_.files.empty() && !shown_.empty()) return;
    shown_ = version;
    thumbnails_.clear();
    // A file that was sent again has the same name, but can have another picture.
    lv_image_cache_drop(nullptr);
    fill();
}

// The smallest preview that is large enough for a row. Moonraker keeps them next to the files, as
// ".thumbs/NAME-WIDTHxHEIGHT.png".
std::string FilesScreen::thumbnail_file(const std::string& path)
{
    namespace fs = std::filesystem;
    if (state_.gcodes_root.empty() || file_extension(path) != ".gcode") return {};
    const auto directory = (fs::path(state_.gcodes_root) / path).parent_path() / ".thumbs";
    const auto [entry, inserted] = thumbnails_.try_emplace(directory.string());
    if (inserted) {
        std::error_code error;
        for (fs::directory_iterator file(directory, error), end; !error && file != end; file.increment(error)) {
            entry->second.push_back(file->path().filename().string());
        }
        std::sort(entry->second.begin(), entry->second.end());
    }
    const auto name = file_name(path);
    const auto prefix = name.substr(0, name.size() - 6) + "-";
    std::string best;
    int best_width = 0;
    const auto& names = entry->second;
    for (auto file = std::lower_bound(names.begin(), names.end(), prefix); file != names.end() && file->rfind(prefix, 0) == 0; ++file) {
        int width = 0;
        int height = 0;
        int length = 0;
        if (std::sscanf(file->c_str() + prefix.size(), "%dx%d.png%n", &width, &height, &length) != 2 || !length ||
            prefix.size() + length != file->size() || width < 1 || width > 400 || height > 400) continue;
        const bool better = best.empty() || (width >= 40 && (best_width < 40 || width < best_width)) || (best_width < 40 && width > best_width);
        if (!better) continue;
        best = *file;
        best_width = width;
    }
    return best.empty() ? "" : (directory / best).string();
}

// One file, with its picture, name and size.
void FilesScreen::add_row(int index, const FileEntry& file)
{
    const bool chosen = chosen_.count(file.path) != 0;
    const int width = make_.entry_width(list_);
    auto* item = make_.tile(list_, 0, index * row_pitch, width, 46, [this, path = file.path] {
        if (!choosing_) {
            ui_.open<FileScreen>(path);
            return;
        }
        if (!chosen_.erase(path)) chosen_.insert(path);
        const auto scroll = lv_obj_get_scroll_y(list_);
        fill();
        lv_obj_scroll_to_y(list_, scroll, LV_ANIM_OFF);
    });
    const auto thumbnail = thumbnail_file(file.path);
    if (thumbnail.empty()) {
        make_.text(item, LV_SYMBOL_FILE, 15, 12, 24, theme().strong, theme().subtle);
    } else {
        auto* image = lv_image_create(item);
        lv_obj_remove_flag(image, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_pos(image, make_.x(4), make_.y(3));
        lv_obj_set_size(image, make_.y(40), make_.y(40));
        lv_image_set_src(image, ("A:" + thumbnail).c_str());
        lv_image_set_inner_align(image, LV_IMAGE_ALIGN_STRETCH);
    }
    make_.text(item, file_name(file.path), 54, 3, width - 92, theme().strong, theme().ink);
    make_.text(item, size_text(file.size), 54, 25, width - 92, theme().small, theme().subtle);
    if (choosing_) {
        make_.check_box(item, width - 33, 12, chosen);
    } else {
        make_.text(item, LV_SYMBOL_RIGHT, width - 28, 14, 20, theme().small, theme().subtle);
    }
}

// Shows the current part of the list, or says why it is empty.
void FilesScreen::fill()
{
    lv_obj_clean(list_);
    std::vector<const FileEntry*> files;
    for (const auto& file : state_.files) {
        if (is_on_usb(file.path) == usb_) files.push_back(&file);
    }
    const int count = static_cast<int>(files.size());
    pages_ = std::max(1, (count + page_size - 1) / page_size);
    page_ = std::min(page_, pages_ - 1);
    for (int index = page_ * page_size; index < std::min(count, (page_ + 1) * page_size); ++index) {
        add_row(index - page_ * page_size, *files[index]);
    }
    if (!count) {
        make_.text(list_, !state_.connected ? "Waiting for printer" : state_.files_pending ? "Loading files..." :
                          !state_.files_error.empty() ? state_.files_error : usb_ ? "No print files on a USB drive" : "No files yet. Send one from your slicer, or connect a USB drive.",
                   12, 14, 340, theme().body, theme().subtle, 3);
    }
    for (auto* widget : {previous_, page_label_, following_}) Widgets::show(widget, pages_ > 1);
    make_.set(page_label_, std::to_string(page_ + 1) + " / " + std::to_string(pages_));
    Widgets::enable(previous_, page_ > 0);
    Widgets::enable(following_, page_ + 1 < pages_);
}

// The draft lives on in the pages that follow this one.
FileScreen::FileScreen(Ui& ui, std::string path)
    : Screen(ui), draft_(std::make_shared<PrintDraft>(std::move(path), state_, printer_, ui.settings().match_filament()))
{}

// The preview on the left and the details next to it.
void FileScreen::build()
{
    header(file_title(draft_->path()));
    auto* card = make_.panel(root_, 14, 57, 452, 141);
    thumbnail_.build(make_, card, 8, 9, 151, 123);
    thumbnail_.show(make_, draft_->plate());
    // How long it takes is what people look for first.
    details_[2] = make_.text(card, "", 175, 12, 266, theme().strong, theme().ink, 2);
    details_[1] = make_.text(card, "", 175, 62, 266, theme().body, theme().ink, 2);
    details_[0] = make_.text(card, "", 175, 111, 266, theme().small, theme().subtle);
    previous_ = following_ = plate_ = nullptr;
    if (draft_->package()) build_plate_selector();
    notice(238);
    if (draft_->on_usb()) make_.button(root_, "Copy to printer", 14, 259, 162, 47, [this] { copy_to_local(); });
    else make_.button(root_, "Delete", 14, 259, 142, 47, [this] { remove(); });
    next_ = make_.button(root_, "Next", 322, 259, 144, 47, [this] { next(); }, true);
}

// Arrows to go through the plates of a package.
void FileScreen::build_plate_selector()
{
    previous_ = make_.button(root_, LV_SYMBOL_LEFT, 179, 201, 54, 40, [this] { step_plate(-1); });
    plate_ = make_.text(root_, "", 246, 212, 146, theme().small, theme().ink);
    Widgets::align_center(plate_);
    following_ = make_.button(root_, LV_SYMBOL_RIGHT, 405, 201, 60, 40, [this] { step_plate(1); });
}

// Files on a drive cannot be printed directly.
std::string FileScreen::hint() const
{
    return draft_->on_usb() ? "The file is copied to the printer when the print starts." : "";
}

// Fills in the details as they arrive, and closes the page once its file has been deleted.
void FileScreen::update()
{
    if (removing_ && state_.removed_file == draft_->path()) {
        ui_.back();
        return;
    }
    if (draft_->update()) thumbnail_.show(make_, draft_->plate());
    if (draft_->package()) {
        const auto* plate = draft_->plate();
        const auto count = draft_->plates().size();
        make_.set(plate_, plate ? "Plate " + std::to_string(plate->number) : "");
        make_.set(details_[0], !plate ? (draft_->error().empty() ? "Reading build plates..." : "") :
                               plate->material.empty() ? "Sliced print package" : plate->material);
        make_.set(details_[1], plate ? std::to_string(count) + (count == 1 ? " build plate" : " build plates") : "");
        make_.set(details_[2], draft_->error());
        Widgets::enable(previous_, draft_->can_step_plate(-1));
        Widgets::enable(following_, draft_->can_step_plate(1));
    } else {
        const auto& file = state_.file;
        const bool pending = file.path != draft_->path() || file.pending;
        std::string filament = file.material;
        if (file.grams) filament += (filament.empty() ? "" : ", ") + std::to_string(static_cast<int>(*file.grams + .5)) + " g";
        make_.set(details_[0], pending ? "Reading the file..." : file.slicer.empty() ? "Slicer not reported" : file.slicer);
        make_.set(details_[1], pending ? "" : filament);
        make_.set(details_[2], !draft_->error().empty() ? draft_->error() :
                  !pending && file.seconds ? "Takes about " + duration(*file.seconds) : pending ? "" : "Print time not reported");
    }
    Widgets::set_text_color(details_[2], draft_->error().empty() ? theme().ink : theme().caution);
    Widgets::enable(next_, draft_->ready());
}

// Shows the plate before or after this one.
void FileScreen::step_plate(int direction)
{
    draft_->step_plate(direction);
    thumbnail_.show(make_, draft_->plate());
}

// Goes on to the filament setup. Asks first if the file or a loaded filament is unknown.
void FileScreen::next()
{
    if (!draft_->ready()) return;
    if (draft_->slots().empty()) {
        // Every file from a slicer for this printer names its filaments.
        dialogs_.confirm("Unknown kind of file", "This file does not say which filaments it needs, so it may not be made for this "
                         "printer. The print can fail or damage the printer. Continue anyway?", "Continue",
                         [this] { ui_.open<JobOptionsScreen>(draft_); });
        return;
    }
    const auto unknown = std::find_if(state_.filament.begin(), state_.filament.end(), needs_profile);
    if (unknown == state_.filament.end()) {
        ui_.open<MappingScreen>(draft_);
        return;
    }
    // It cannot be matched with the file like this.
    dialogs_.ask("Filament not recognized", "The printer does not know which filament is in toolhead " +
                 std::to_string(unknown - state_.filament.begin() + 1) + ". Say what it is, so that it can be matched with this file.",
                 "Skip", [this] { ui_.open<MappingScreen>(draft_); }, "Edit now", [this] { ui_.open<JobFilamentScreen>(draft_); });
}

// Copies the file without printing it.
void FileScreen::copy_to_local()
{
    dialogs_.confirm("Copy USB file", "Copy " + file_name(draft_->path()) + " to local storage?", "Copy", [this] {
        if (printer_.import_usb(draft_->path())) ui_.restart_at<FilesScreen>();
        else report(false);
    });
}

// Deletes the file after asking.
void FileScreen::remove()
{
    dialogs_.warn("Delete file", "Delete " + file_name(draft_->path()) + " from local storage?", "Delete", [this] {
        removing_ = printer_.remove_file(draft_->path());
        report(removing_);
    });
}
