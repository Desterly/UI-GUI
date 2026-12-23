// The filaments that can be chosen for a toolhead.

#pragma once

#include <string>
#include <vector>

// One kind of filament that the printer has settings for.
struct FilamentKind {
    const char* vendor;
    const char* material;
    // An empty name is the plain material. No entries mean that there is nothing else.
    std::vector<const char*> subtypes;
};

// Every kind, grouped by brand.
const std::vector<FilamentKind>& filament_catalog();

// Brands, the materials of a brand, and the variants of a material, in the order of the catalog. Without repeats.
std::vector<std::string> filament_vendors();
std::vector<std::string> filament_materials(const std::string& vendor);
std::vector<std::string> filament_subtypes(const std::string& vendor, const std::string& material);

// Whether a filament can go through a 0.2 mm nozzle. Fibers, flakes and flexible materials would clog it.
bool fits_fine_nozzle(const std::string& material, const std::string& subtype);
