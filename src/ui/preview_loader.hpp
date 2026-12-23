// Loads previews without making the interface wait.

#pragma once

#include "preview/print_preview.hpp"

#include <memory>
#include <string>

// Reads plates and thumbnails in the background, one file at a time.
class PreviewLoader {
public:
    // Call on every update. Starts reading when the arguments change, and returns true
    // when data() has new content.
    bool update(const std::string& root, const std::string& path, int plate, const std::string& thumbnail);
    // What was read last.
    const PreviewData& data() const { return data_; }
    // The plate with this number, or null.
    const PlatePreview* plate(int number) const;

private:
    struct Task;
    std::shared_ptr<Task> task_;
    // The arguments of the last request, to notice when they change.
    std::string key_;
    PreviewData data_;
};
