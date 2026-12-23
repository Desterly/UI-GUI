// Questions about the names of print files. None of these functions touches the disk.

#pragma once

#include <string>

// The lower-case extension with its dot.
std::string file_extension(const std::string& path);
// The name without its directory.
std::string file_name(const std::string& path);
// A relative path to something the printer can print, with nothing that could leave the root.
bool is_job_file(const std::string& path);
// .zip and .3mf jobs, whose plates come from the archive instead of Moonraker metadata.
bool is_package(const std::string& path);
// The file is on the USB drive, which shows up as a directory among the print files.
bool is_on_usb(const std::string& path);
