// The list of print files, and the page for one of them.

#pragma once

#include "ui/print_draft.hpp"
#include "ui/screen.hpp"
#include "ui/thumbnail.hpp"

#include <array>
#include <map>
#include <memory>
#include <set>

// Printable files on local storage or a USB drive.
class FilesScreen : public Screen {
public:
    // Asks for a fresh list when it opens.
    explicit FilesScreen(Ui& ui, bool usb = false);
    Section section() const override { return Section::files; }
    void build() override;
    void update() override;
    bool leave() override;

protected:
    std::string hint() const override;

private:
    void select(bool usb);
    void fill();
    void add_row(int index, const FileEntry& file);
    void turn_page(int direction);
    void set_choosing(bool on);
    void remove_chosen();
    void export_chosen();
    std::vector<std::string> chosen_files() const { return {chosen_.begin(), chosen_.end()}; }
    std::string thumbnail_file(const std::string& path);

    bool usb_;
    int page_ = 0;
    int pages_ = 1;
    // Picking several files to delete or export.
    bool choosing_ = false;
    std::set<std::string> chosen_;
    unsigned storage_revision_ = 0;
    // The names in each thumbnail directory, read once per list.
    std::map<std::string, std::vector<std::string>> thumbnails_;
    lv_obj_t* list_ = nullptr;
    lv_obj_t* page_label_ = nullptr;
    lv_obj_t* previous_ = nullptr;
    lv_obj_t* following_ = nullptr;
    lv_obj_t* remove_ = nullptr;
    lv_obj_t* export_ = nullptr;
    // Which version of the list is on the page.
    std::string shown_;
};

// One file: its preview and details, and what can be done with it.
class FileScreen : public Screen {
public:
    // `path` is relative to the print directory.
    FileScreen(Ui& ui, std::string path);
    void build() override;
    void update() override;

protected:
    std::string hint() const override;

private:
    void build_plate_selector();
    void copy_to_local();
    void remove();
    void next();
    void step_plate(int direction);

    std::shared_ptr<PrintDraft> draft_;
    bool removing_ = false;
    Thumbnail thumbnail_;
    // Slicer, filament and time.
    std::array<lv_obj_t*, 3> details_{};
    lv_obj_t* previous_ = nullptr;
    lv_obj_t* following_ = nullptr;
    lv_obj_t* plate_ = nullptr;
    lv_obj_t* next_ = nullptr;
};
