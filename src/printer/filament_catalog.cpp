// The filament catalog, and questions about it.

#include "printer/filament_catalog.hpp"

#include <algorithm>
#include <iterator>

// Keep the entries of a brand together. filament_vendors() relies on it.
const std::vector<FilamentKind>& filament_catalog()
{
    static const std::vector<FilamentKind> all{
        {"Generic", "PLA", {}}, {"Generic", "PETG", {"", "HF"}}, {"Generic", "ABS", {}}, {"Generic", "ASA", {}},
        {"Generic", "TPU", {"", "95A HF", "90A"}}, {"Generic", "PEBA", {}}, {"Generic", "PVA", {}}, {"Generic", "PLA-CF", {}}, {"Generic", "PETG-CF", {}},
        {"Generic", "PA-CF", {}}, {"Generic", "PA-GF", {}}, {"Generic", "PA6-CF", {}}, {"Generic", "PA6-GF", {}},
        {"Generic", "PAHT-CF", {}}, {"Generic", "PCTG", {}}, {"Generic", "BVOH", {}}, {"Generic", "EVA", {}},
        {"Generic", "HIPS", {}}, {"Generic", "PE-CF", {}}, {"Generic", "PHA", {}}, {"Generic", "PA", {}},
        {"Generic", "PC", {}}, {"Generic", "PC-ABS", {}},
        {"Snapmaker", "PLA", {"Basic", "SnapSpeed", "Matte", "Full Spectrum", "Silk", "Wood", "Starlight", "Glow",
                              "Translucent", "Marble", "Rainbow", "Gradient", "Aero", "Support"}},
        {"Snapmaker", "PETG", {"", "HF", "Translucent"}},
        {"Snapmaker", "TPU", {"95A HF", "90A", "95A"}},
        {"Snapmaker", "PEBA", {"90A"}},
        {"Snapmaker", "ABS", {}}, {"Snapmaker", "ASA", {}}, {"Snapmaker", "PLA-CF", {}}, {"Snapmaker", "PETG-CF", {}},
        {"Snapmaker", "PAHT-CF", {}},
        {"Polymaker", "PLA", {"PolyLite", "PolySonic", "PolyTerra"}},
        {"Polymaker", "ABS", {"PolyLite"}}, {"Polymaker", "PETG", {"PolyLite"}}};
    return all;
}

// Each brand once.
std::vector<std::string> filament_vendors()
{
    std::vector<std::string> result;
    for (const auto& kind : filament_catalog()) {
        if (result.empty() || result.back() != kind.vendor) result.emplace_back(kind.vendor);
    }
    return result;
}

// What a brand offers. Empty for a brand that is not in the catalog.
std::vector<std::string> filament_materials(const std::string& vendor)
{
    std::vector<std::string> result;
    for (const auto& kind : filament_catalog()) {
        if (vendor == kind.vendor) result.emplace_back(kind.material);
    }
    return result;
}

// The variants of a material. Empty if there are none, or if the material is not known.
std::vector<std::string> filament_subtypes(const std::string& vendor, const std::string& material)
{
    for (const auto& kind : filament_catalog()) {
        if (vendor == kind.vendor && material == kind.material) return {kind.subtypes.begin(), kind.subtypes.end()};
    }
    return {};
}

// Goes by the names of the material and the variant.
bool fits_fine_nozzle(const std::string& material, const std::string& subtype)
{
    const auto starts = [&material](const char* text) { return material.rfind(text, 0) == 0; };
    if (material.find("-CF") != std::string::npos || material.find("-GF") != std::string::npos || starts("TPU") ||
        starts("PVA") || starts("PA") || starts("PC") || starts("PEBA")) return false;
    constexpr const char* solid[]{"Glow", "Marble", "Wood", "Starlight", "Aero"};
    return std::none_of(std::begin(solid), std::end(solid), [&subtype](const char* name) { return subtype == name; });
}
