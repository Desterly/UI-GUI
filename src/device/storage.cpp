// Copies files from the printer's own storage to USB drives.

#include "device/storage.hpp"

#include "printer/job_file.hpp"

#include <cstring>
#include <filesystem>
#include <utility>
#include <sys/stat.h>
#include <unistd.h>

namespace {
namespace fs = std::filesystem;
// Where the printer keeps its print files and mounts a USB drive.
constexpr const char* print_files = "/home/lava/printer_data/gcodes";
constexpr const char* usb_mount = "/mnt/udisk";
}

// Compares the device numbers of the mount point and its parent. They only differ while something is mounted there.
bool Storage::usb_ready() const
{
    struct stat mount{};
    struct stat parent{};
    const auto path = at(usb_mount);
    if (stat(path.c_str(), &mount) || stat((path + "/..").c_str(), &parent)) return false;
    return S_ISDIR(mount.st_mode) && (mount.st_dev != parent.st_dev || !root_.empty());
}

// Turns the names into full paths and starts copying. Refuses names that could lead outside the print directory.
bool Storage::export_to_usb(const std::vector<std::string>& files)
{
    std::vector<Copy> copies;
    for (const auto& file : files) {
        if (!is_job_file(file) || is_on_usb(file)) return false;
        copies.push_back({at(print_files) + "/" + file, file_name(file)});
    }
    const auto count = files.size();
    return copy_to_usb(std::move(copies), count == 1 ? "File exported" : std::to_string(count) + " files exported");
}

// Names each recording after its title, without the characters that Windows drives do not allow.
bool Storage::export_videos(const std::vector<Video>& videos)
{
    std::vector<Copy> copies;
    for (const auto& video : videos) {
        if (video.path.empty() || video.path.front() != '/') return false;
        auto name = video.title;
        // Drives are usually formatted for Windows, which refuses these.
        for (auto& letter : name) {
            if (static_cast<unsigned char>(letter) < 32 || std::strchr("/\\:*?\"<>|", letter)) letter = '_';
        }
        copies.push_back({at(video.path), name + ".mp4"});
    }
    const auto count = videos.size();
    return copy_to_usb(std::move(copies), count == 1 ? "Export successful" : std::to_string(count) + " videos exported");
}

// Copies the files one by one in the background. Each is written under a temporary name first and gets its real name
// once it is complete.
bool Storage::copy_to_usb(std::vector<Copy> files, std::string success)
{
    if (files.empty()) return false;
    const int count = static_cast<int>(files.size());
    return jobs_.start(count, std::move(success), [this, files = std::move(files)] {
        for (const auto& file : files) {
            if (jobs_.stopping()) return std::string("Stopped");
            if (!usb_ready()) return std::string("Insert a USB drive first");
            const fs::path target = fs::path(at(usb_mount)) / file.name;
            // A drive that is pulled out or full must not leave half a file under the real name.
            const fs::path partial = target.string() + ".part";
            std::error_code error;
            fs::copy_file(file.from, partial, fs::copy_options::overwrite_existing, error);
            if (!error) fs::rename(partial, target, error);
            if (error) {
                std::error_code ignored;
                fs::remove(partial, ignored);
                return "Could not export " + file.name + ": " + error.message();
            }
            jobs_.advance();
        }
        sync();
        return std::string();
    });
}
