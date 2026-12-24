// Reading and comparing the spools of a Spoolman server.

#include "printer/spools.hpp"

#include "util/json.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace {
using json::get;

std::string upper(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char letter) { return std::toupper(letter); });
    return text;
}

// Spoolman writes colors as RRGGBB or RRGGBBAA, with or without a hash.
std::optional<uint32_t> read_color(std::string text)
{
    if (!text.empty() && text.front() == '#') text.erase(0, 1);
    if ((text.size() != 6 && text.size() != 8) || text.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return {};
    return static_cast<uint32_t>(std::strtoul(text.substr(0, 6).c_str(), nullptr, 16));
}

// The tags are in a list of their own, or in an extra field as "\"04A2,1B3C\"", which is JSON within JSON.
std::vector<std::string> read_tags(json_object* record)
{
    std::vector<std::string> result;
    auto* tags = get(record, "tags");
    for (std::size_t index = 0; index < json::size(tags); ++index) {
        if (auto tag = upper(json::text(get(json::at(tags, index), "uid"))); !tag.empty()) result.push_back(std::move(tag));
    }
    std::string tag;
    for (const char letter : json::text(get(get(record, "extra"), "card_uids")) + ",") {
        if (std::isxdigit(static_cast<unsigned char>(letter))) {
            tag += static_cast<char>(std::toupper(static_cast<unsigned char>(letter)));
        } else if (letter == ',' && !tag.empty()) {
            result.push_back(std::move(tag));
            tag.clear();
        }
    }
    return result;
}

// How different two colors look, roughly. Green counts most, because the eye does the same.
int distance(uint32_t left, uint32_t right)
{
    const auto part = [&](int shift) {
        const int difference = static_cast<int>(left >> shift & 255) - static_cast<int>(right >> shift & 255);
        return difference * difference;
    };
    return 2 * part(16) + 4 * part(8) + 3 * part(0);
}
}

std::string Spool::title() const
{
    if (name.empty()) return material.empty() ? "Spool" : material;
    return material.empty() || upper(name).find(upper(material)) != std::string::npos ? name : material + " " + name;
}

bool Spool::has_tag(const std::string& tag) const { return std::find(tags.begin(), tags.end(), tag) != tags.end(); }

// Single spools are asked for more often than the whole list, so their details are newer.
const Spool* SpoolmanState::find(int id) const
{
    if (const auto known = details.find(id); known != details.end()) return &known->second;
    const auto listed = std::find_if(spools.begin(), spools.end(), [id](const Spool& spool) { return spool.id == id; });
    return listed == spools.end() ? nullptr : &*listed;
}

Spool read_spool(json_object* record)
{
    Spool spool;
    auto* filament = get(record, "filament");
    spool.id = json::integer(get(record, "id")).value_or(0);
    spool.name = json::text(get(filament, "name"));
    spool.brand = json::text(get(get(filament, "vendor"), "name"));
    spool.material = json::text(get(filament, "material"));
    spool.location = json::text(get(record, "location"));
    spool.last_used = json::text(get(record, "last_used")).substr(0, 10);
    spool.touched = std::max(json::text(get(record, "last_used")), json::text(get(record, "registered")));
    // Of several colors, the first one stands for the spool.
    const auto colors = json::text(get(filament, "multi_color_hexes"));
    spool.color = read_color(colors.substr(0, colors.find(',')));
    if (!spool.color) spool.color = read_color(json::text(get(filament, "color_hex")));
    spool.grams = json::number(get(record, "remaining_weight"));
    spool.full_grams = json::number(get(record, "initial_weight"));
    if (!spool.full_grams) spool.full_grams = json::number(get(filament, "weight"));
    if (const auto millimeters = json::number(get(record, "remaining_length"))) spool.meters = *millimeters / 1000;
    spool.diameter = json::number(get(filament, "diameter"));
    spool.tags = read_tags(record);
    return spool;
}

std::vector<const Spool*> matching_spools(const std::vector<Spool>& spools, const std::string& material,
                                          std::optional<uint32_t> color)
{
    std::vector<const Spool*> result;
    if (material.empty() || material == "NONE") return result;
    for (const auto& spool : spools) {
        if (upper(spool.material) == upper(material)) result.push_back(&spool);
    }
    if (!color) return result;
    const auto rank = [&](const Spool* spool) { return spool->color ? distance(*spool->color, *color) : 1 << 30; };
    std::stable_sort(result.begin(), result.end(), [&](const Spool* left, const Spool* right) { return rank(left) < rank(right); });
    return result;
}
