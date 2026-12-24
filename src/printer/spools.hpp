// Spools of filament that a Spoolman server keeps track of.

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

struct json_object;

// One spool, as Spoolman describes it.
struct Spool {
    int id = 0;
    std::string name;
    std::string brand;
    std::string material;
    std::string location;
    // The day of the last use, such as "2026-12-19". Empty if it was never used.
    std::string last_used;
    // When it was last used or added, whichever is later. Later times sort after earlier ones.
    std::string touched;
    std::optional<uint32_t> color;
    // What is left on it, and what was on it when it was new.
    std::optional<double> grams;
    std::optional<double> full_grams;
    std::optional<double> meters;
    std::optional<double> diameter;
    // The numbers of its RFID tags, in capital hexadecimal digits.
    std::vector<std::string> tags;

    // The name, with the material in front unless the name says it already.
    std::string title() const;
    bool has_tag(const std::string& tag) const;
};

// What Moonraker says about Spoolman, and the spools that were asked for.
struct SpoolmanState {
    // Moonraker was set up to use a Spoolman server.
    bool available = false;
    // The two parts of SpoolLink, which gives every toolhead its own spool: one in Moonraker and one in Klipper.
    bool link_component = false;
    bool link_command = false;
    // Moonraker can reach the server. Empty until it has said so.
    std::optional<bool> connected;
    // The spool whose use is counted, or 0.
    int active = 0;
    // Every spool that is not archived, the last used or added first.
    std::vector<Spool> spools;
    bool pending = false;
    std::string error;
    // The latest details of single spools, by number.
    std::map<int, Spool> details;
    // Goes up with every change to the spools above.
    unsigned generation = 0;

    // Spools can be given to toolheads, and tags can be linked to them.
    bool can_link() const { return available && link_component && link_command; }
    // Null if nothing is known about it.
    const Spool* find(int id) const;
};

// Reads one spool from Spoolman's answer. Its number is 0 if it is not valid.
Spool read_spool(json_object* record);

// The spools of this material, those with the closest color first.
std::vector<const Spool*> matching_spools(const std::vector<Spool>& spools, const std::string& material,
                                          std::optional<uint32_t> color);
