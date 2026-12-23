// Pictures and build plates of print files.

#pragma once

#include <string>
#include <vector>

// One build plate of a print file. A plain G-code file has exactly one.
struct PlatePreview {
    // Counted from 1, as in the slicer.
    int number = 1;
    // The filament slots that this plate prints with.
    std::vector<int> tools;
    // The names of all its materials, ready to show.
    std::string material;
    // Of each entry in `tools`, as "#RRGGBB" for the color. Empty where the file does not say.
    std::vector<std::string> materials;
    std::vector<std::string> colors;
    // What the file was sliced for.
    std::vector<double> nozzles;
    std::vector<std::string> nozzle_types;
    // The picture as a PNG file, and its size. Empty if there is none.
    std::vector<unsigned char> png;
    unsigned width = 0;
    unsigned height = 0;
};

// What was read from one file.
struct PreviewData {
    std::string path;
    // Why the file cannot be printed or read, or empty.
    std::string error;
    // The file is an archive with plates, instead of plain G-code.
    bool package = false;
    std::vector<PlatePreview> plates;
};

// Reads a file and the picture of one plate. This takes a moment, so call it from a background thread. `root` is the
// print directory, and `thumbnail` a picture that was already extracted.
PreviewData read_preview(const std::string& root, const std::string& path, int plate,
                         const std::string& thumbnail = {});
