// Copying print files and recordings to a USB drive.

#pragma once

#include "device/job_runner.hpp"

#include <string>
#include <utility>
#include <vector>

// Copies files in the background, one job at a time.
class Storage {
public:
    // `root` is put before every absolute path, for the tests.
    explicit Storage(std::string root = {}) : root_(std::move(root)) {}

    // The progress or the result of the last job.
    JobStatus snapshot() const { return jobs_.snapshot(); }
    // A USB drive is really mounted, instead of the empty directory behind it.
    bool usb_ready() const;
    // Copies print files, named relative to the print directory, to the USB drive.
    bool export_to_usb(const std::vector<std::string>& files);
    // A recording to export.
    struct Video {
        std::string path;
        // The name on the drive, without an extension.
        std::string title;
    };
    // Copies recordings to the USB drive.
    bool export_videos(const std::vector<Video>& videos);

private:
    // One file to copy, and its name on the drive.
    struct Copy {
        std::string from;
        std::string name;
    };
    bool copy_to_usb(std::vector<Copy> files, std::string success);
    std::string at(const std::string& path) const { return root_ + path; }

    const std::string root_;
    // Last, so that its work ends before the rest goes away.
    JobRunner jobs_;
};
