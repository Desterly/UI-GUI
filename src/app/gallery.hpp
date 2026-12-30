// Pictures of every screen, for looking at the interface without a printer.

#pragma once

#include <filesystem>

namespace app {
// Draws every screen, and the most important pop-ups, with sample data. Writes them as PNG images, whose names start
// with the part of the menu that they belong to. Returns an exit status.
int write_gallery(const std::filesystem::path& directory);
}
