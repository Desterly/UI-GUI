// Pictures of the main screens, for looking at the interface without a printer.

#pragma once

#include <filesystem>

namespace app {
// Draws the main screens with sample data and writes them as PPM images. Returns an exit status.
int write_gallery(const std::filesystem::path& directory);
}
