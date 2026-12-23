// Loads previews without making the interface wait.

#include "ui/preview_loader.hpp"

#include <algorithm>
#include <atomic>
#include <thread>
#include <utility>

// The reader runs detached and shares only this block, so closing a screen never waits for it.
struct PreviewLoader::Task {
    std::atomic<bool> ready{false};
    PreviewData data;
};

// Collects a finished result, then starts the next one if something else is wanted by now. A result for a file that
// is no longer shown is thrown away.
bool PreviewLoader::update(const std::string& root, const std::string& path, int plate, const std::string& thumbnail)
{
    bool changed = false;
    if (task_) {
        if (!task_->ready) return false;
        if (task_->data.path == path) {
            data_ = std::move(task_->data);
            changed = true;
        }
        task_.reset();
    }
    const auto key = path + "\n" + std::to_string(plate) + "\n" + thumbnail;
    if (root.empty() || path.empty() || key == key_) return changed;
    key_ = key;
    task_ = std::make_shared<Task>();
    std::thread([task = task_, root, path, plate, thumbnail] {
        task->data = read_preview(root, path, plate, thumbnail);
        task->ready = true;
    }).detach();
    return changed;
}

// Searches by number, because a file can leave numbers out.
const PlatePreview* PreviewLoader::plate(int number) const
{
    const auto found = std::find_if(data_.plates.begin(), data_.plates.end(),
                                    [number](const PlatePreview& plate) { return plate.number == number; });
    return found == data_.plates.end() ? nullptr : &*found;
}
