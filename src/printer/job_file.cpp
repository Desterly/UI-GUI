// Questions about the names of print files.

#include "printer/job_file.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>

// Lower case, so that PART.GCODE is recognized too.
std::string file_extension(const std::string& path)
{
    auto extension = std::filesystem::path(path).extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return extension;
}

// The last part of the path.
std::string file_name(const std::string& path)
{
    return std::filesystem::path(path).filename().string();
}

// Also rejects absolute paths, "..", and characters that do not belong into a request.
bool is_job_file(const std::string& path)
{
    if (path.empty() || path.size() > 500 || path.find_first_of("\r\n\\") != std::string::npos) return false;
    const std::filesystem::path parsed(path);
    if (parsed.is_absolute()) return false;
    for (const auto& part : parsed) {
        if (part == ".." || part == ".") return false;
    }
    return file_extension(path) == ".gcode" || is_package(path);
}

// ZIP archives and 3MF projects.
bool is_package(const std::string& path)
{
    const auto extension = file_extension(path);
    return extension == ".zip" || extension == ".3mf";
}

// Drives appear under this directory.
bool is_on_usb(const std::string& path)
{
    return path.rfind(".udisk/", 0) == 0;
}
