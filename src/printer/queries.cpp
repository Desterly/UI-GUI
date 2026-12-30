// Questions to Moonraker and their answers, and the events that it sends by itself.

#include "printer/moonraker.hpp"

#include "printer/job_file.hpp"
#include "util/json.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace {
using namespace std::chrono_literals;
using json::get;

// Reads one reported problem.
DeviceMessage read_message(json_object* record)
{
    const auto field = [record](const char* key) { return json::integer(get(record, key)).value_or(0); };
    return {field("code"), json::text(get(record, "message")), field("id"), field("index"), field("level")};
}

// Reads a list of texts. The slicer's per-filament lists arrive as an array or as "a;b;c".
std::vector<std::string> strings(json_object* value)
{
    std::vector<std::string> result;
    if (json_object_is_type(value, json_type_array)) {
        for (std::size_t index = 0; index < std::min<std::size_t>(json::size(value), 32); ++index) {
            result.push_back(json::text(json::at(value, index)));
        }
        return result;
    }
    const auto all = json::text(value);
    for (std::size_t start = 0; !all.empty() && start <= all.size() && result.size() < 32;) {
        const auto end = std::min(all.find(';', start), all.size());
        result.push_back(all.substr(start, end - start));
        start = end + 1;
    }
    return result;
}

// How long SpoolLink gets to find the spool of a tag.
constexpr auto spool_timeout = 8s;

// The module number for files and storage in the printer's messages.
constexpr int storage_module = 531;

// Reads "#RRGGBB", with or without the hash and an alpha part. Empty if it is not a color.
std::optional<uint32_t> parse_color(std::string text)
{
    if (!text.empty() && text.front() == '#') text.erase(0, 1);
    if ((text.size() != 6 && text.size() != 8) || text.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return {};
    return static_cast<uint32_t>(std::strtoul(text.substr(0, 6).c_str(), nullptr, 16));
}
}

// Asks one question. Returns false if it cannot be asked now, or if the same question is still open. The answer
// arrives in query_reply().
bool Moonraker::query(Query kind, const std::string& path)
{
    if (!state_.connected || reads_.size() >= 12) return false;
    for (const auto& read : reads_) {
        if (read.second.kind == kind && read.second.path == path) return false;
    }
    const char* method = nullptr;
    json_object* params = nullptr;
    switch (kind) {
    case Query::files:
        method = "server.files.list";
        params = json::object("root", "gcodes");
        state_.files_pending = true;
        state_.files_error.clear();
        break;
    case Query::metadata:
        if (!is_job_file(path)) return false;
        method = "server.files.metadata";
        params = json::object("filename", path);
        state_.file = {};
        state_.file.path = path;
        state_.file.pending = true;
        break;
    case Query::scan:
        if (!is_job_file(path) || is_package(path)) return false;
        method = "server.files.metascan";
        params = json::object("filename", path);
        break;
    case Query::thumbnails:
        if (!is_job_file(path) || file_extension(path) != ".gcode") return false;
        method = "server.files.thumbnails";
        params = json::object("filename", path);
        break;
    case Query::storage: method = "server.files.get_userdata_space"; break;
    case Query::messages: method = "server.exception.query"; break;
    case Query::account: method = "server.client_manager.info"; break;
    case Query::access_code: method = "server.client_manager.refresh_access_code"; break;
    case Query::capacity: method = "server.files.get_userdata_space"; break;
    case Query::usage: method = "server.history.totals"; break;
    case Query::roots: method = "server.files.roots"; break;
    case Query::machine: method = "machine.system_info"; break;
    case Query::fault: method = "printer.info"; break;
    case Query::spoolman: method = "server.spoolman.status"; break;
    case Query::spools:
        method = "server.spoolman.proxy";
        params = json::object("request_method", "GET", "path", "/v1/spool", "query", "limit=1000");
        state_.spoolman.pending = true;
        break;
    case Query::spool:
        method = "server.spoolman.proxy";
        params = json::object("request_method", "GET", "path", "/v1/spool/" + path);
        break;
    case Query::macros: method = "printer.objects.list"; break;
    case Query::timelapses:
        method = "camera.get_timelapse_instance";
        params = json::object("req_id", static_cast<int>(next_id_));
        break;
    }
    reads_[request(method, params)] = {kind, path, Clock::now() + 30s};
    return true;
}

// No answer came. Pages that wait for this answer learn about it, so that they do not wait forever.
void Moonraker::query_expired(const PendingRead& read, const std::string& reason)
{
    if (read.kind == Query::files) {
        state_.files_pending = false;
        state_.files_error = reason;
        ++state_.files_generation;
    } else if (read.kind == Query::metadata || read.kind == Query::scan) {
        if (state_.file.path != read.path) return;
        state_.file.pending = false;
        state_.file.error = reason;
    } else if (read.kind == Query::timelapses) {
        state_.timelapses_error = reason;
        ++state_.timelapses_generation;
    } else if (read.kind == Query::spools) {
        read_spools(nullptr, reason);
    } else if (read.kind == Query::spoolman) {
        state_.spoolman.connected = false;
    } else if (read.kind != Query::spool && read.kind != Query::macros && read.kind != Query::fault && read.kind != Query::storage && read.kind != Query::roots) {
        say(reason);
    }
}

// Stores the answer to a question. An error is shown where the page has a place for it, and as a message otherwise.
void Moonraker::query_reply(const PendingRead& read, json_object* result, std::string error)
{
    switch (read.kind) {
    case Query::files:
        state_.files_pending = false;
        ++state_.files_generation;
        if (!json_object_is_type(result, json_type_array)) {
            state_.files_error = error.empty() ? "File list unavailable" : error;
            return;
        }
        state_.files.clear();
        for (std::size_t index = 0; index < json::size(result); ++index) {
            auto* entry = json::at(result, index);
            auto path = json::text(get(entry, "path"));
            if (is_job_file(path)) {
                state_.files.push_back({std::move(path), json_object_get_int64(get(entry, "size")),
                                        json::number(get(entry, "modified")).value_or(0)});
            }
        }
        std::sort(state_.files.begin(), state_.files.end(),
                  [](const FileEntry& lhs, const FileEntry& rhs) {
            // The newest first. That is most likely the one to print.
            return lhs.modified != rhs.modified ? lhs.modified > rhs.modified : lhs.path < rhs.path;
        });
        return;
    case Query::metadata:
        // The printer has not read this file yet, for instance because it is on a USB drive.
        if (state_.file.path == read.path && !state_.active() && (!json::size(get(result, "filament_used_mm")) || !error.empty()) &&
            query(Query::scan, read.path)) return;
        [[fallthrough]];
    case Query::scan:
        if (state_.file.path != read.path) return;
        state_.file.pending = false;
        if (!json_object_is_type(result, json_type_object) || !error.empty()) {
            state_.file.error = error.empty() ? "Metadata unavailable" : error;
        } else {
            read_metadata(result);
        }
        return;
    case Query::thumbnails:
        if (state_.file.path == read.path) {
            int best = 10000;
            for (std::size_t index = 0; index < json::size(result); ++index) {
                auto* thumbnail = json::at(result, index);
                const int distance = std::abs(json::integer(get(thumbnail, "width")).value_or(0) - 240);
                auto path = json::text(get(thumbnail, "relative_path"));
                if (path.empty() || distance >= best) continue;
                state_.file.thumbnail = std::move(path);
                best = distance;
            }
        }
        return;
    case Query::roots:
        for (std::size_t index = 0; index < json::size(result); ++index) {
            auto* entry = json::at(result, index);
            const auto path = json::text(get(entry, "path"));
            if (json::text(get(entry, "name")) == "gcodes" && !path.empty() && path.front() == '/') {
                state_.gcodes_root = path;
            }
        }
        return;
    case Query::fault:
        if (!state_.ready) state_.fault = json::text(get(result, "state_message"));
        return;
    case Query::storage:
        read_storage(result);
        return;
    case Query::timelapses:
        ++state_.timelapses_generation;
        state_.timelapses_error = error;
        if (!error.empty()) return;
        read_timelapses(get(result, "instances"));
        return;
    case Query::spoolman:
        state_.spoolman.connected = json::flag(get(result, "spoolman_connected")).value_or(false);
        state_.spoolman.active = json::integer(get(result, "spool_id")).value_or(0);
        refresh_spools();
        return;
    case Query::spools:
        read_spools(result, error);
        return;
    case Query::spool:
        // An unknown number is an error, and leaves the details empty.
        if (auto spool = read_spool(result); spool.id && std::to_string(spool.id) == read.path) {
            if (link_ && link_->id == spool.id && spool.has_tag(link_->tag)) link_->tag_linked = true;
            state_.spoolman.details[spool.id] = std::move(spool);
            ++state_.spoolman.generation;
        }
        return;
    case Query::macros: {
        auto* objects = get(result, "objects");
        for (std::size_t index = 0; index < json::size(objects); ++index) {
            if (json::text(json::at(objects, index)) == "gcode_macro SET_SPOOL_ID") state_.spoolman.link_command = true;
        }
        return;
    }
    case Query::messages:
        update_messages(get(result, "exceptions"));
        break;
    case Query::account:
        if (result) {
            const auto mode = json::integer(get(result, "link_mode"));
            if (mode) state_.lan_mode = *mode == 1;
            state_.access_code = json::text(get(result, "access_code"));
            state_.clients = json::integer(get(result, "client_count"));
        }
        break;
    case Query::access_code:
        if (const auto code = json::text(get(result, "access_code")); !code.empty()) state_.access_code = code;
        else if (error.empty()) error = "Access code unavailable";
        break;
    case Query::capacity:
        if (const auto total = json::integer(get(result, "total_space"))) {
            state_.capacity = std::to_string(json::integer(get(result, "free_space")).value_or(0)) + " MiB free / " +
                              std::to_string(*total) + " MiB";
        }
        break;
    case Query::machine:
        if (auto* product = get(get(result, "system_info"), "product_info")) {
            state_.device_name = json::text(get(product, "device_name"));
            state_.firmware_version = json::text(get(product, "firmware_version"));
            state_.serial_number = json::text(get(product, "serial_number"));
        }
        break;
    case Query::usage:
        if (auto* totals = get(result, "job_totals")) {
            state_.total_jobs = json::integer(get(totals, "total_jobs"));
            state_.total_print_seconds = json::integer(get(totals, "total_print_time"));
        }
        break;
    }
    if (!error.empty()) say(std::move(error));
}

// Takes over what the slicer wrote into the file. Filament slots that the print does not use are left out.
void Moonraker::read_metadata(json_object* result)
{
    state_.file.slicer = json::text(get(result, "slicer"));
    state_.file.seconds = json::integer(get(result, "estimated_time"));
    state_.file.materials = strings(get(result, "filament_type"));
    for (const auto& color : strings(get(result, "filament_colour"))) state_.file.colors.push_back(parse_color(color));
    state_.file.nozzle_types = strings(get(result, "filament_volume_type"));
    auto* nozzles = get(result, "nozzle_diameter_list");
    for (std::size_t index = 0; index < std::min<std::size_t>(json::size(nozzles), 32); ++index) {
        state_.file.nozzles.push_back(json::number(json::at(nozzles, index)).value_or(0));
    }
    if (state_.file.nozzles.empty()) {
        if (const auto nozzle = json::number(get(result, "nozzle_diameter"))) state_.file.nozzles.push_back(*nozzle);
    }
    state_.file.grams = json::number(get(result, "filament_weight_total"));
    state_.file.bed_temperature = json::number(get(result, "first_layer_bed_temp"));
    auto* lengths = get(result, "filament_used_mm");
    for (std::size_t slot = 0; slot < std::min<std::size_t>(json::size(lengths), 32); ++slot) {
        if (json::number(json::at(lengths, slot)).value_or(0) > 0) {
            state_.file.used_slots.push_back(static_cast<int>(slot));
        }
    }
    for (const int slot : state_.file.used_slots) {
        const auto index = static_cast<std::size_t>(slot);
        if (index >= state_.file.materials.size() || state_.file.materials[index].empty()) continue;
        const auto& material = state_.file.materials[index];
        if (state_.file.material.find(material) == std::string::npos) {
            state_.file.material += (state_.file.material.empty() ? "" : " / ") + material;
        }
    }
}

// The recordings that are finished. Others have no video yet.
void Moonraker::read_timelapses(json_object* list)
{
    state_.timelapses.clear();
    for (std::size_t index = 0; index < std::min<std::size_t>(json::size(list), 200); ++index) {
        auto* entry = json::at(list, index);
        const auto field = [entry](const char* key) { return json::text(get(entry, key)); };
        Timelapse video{field("date_index"), field("gcode_name"), field("generate_date"), field("video_duration"),
                        field("video_path"), field("thumbnail_path")};
        // Without these it is not finished, or cannot be handled.
        if (!video.id.empty() && !video.video.empty()) state_.timelapses.push_back(std::move(video));
    }
}

// Replaces the list of spools. Those that were just used or added come first.
void Moonraker::read_spools(json_object* list, const std::string& error)
{
    auto& spoolman = state_.spoolman;
    spoolman.pending = false;
    ++spoolman.generation;
    spoolman.error = error;
    if (!json_object_is_type(list, json_type_array)) {
        if (error.empty()) spoolman.error = "Spool list unavailable";
        return;
    }
    spoolman.spools.clear();
    for (std::size_t index = 0; index < json::size(list); ++index) {
        if (auto spool = read_spool(json::at(list, index)); spool.id) spoolman.spools.push_back(std::move(spool));
    }
    std::sort(spoolman.spools.begin(), spoolman.spools.end(), [](const Spool& left, const Spool& right) {
        return left.touched != right.touched ? left.touched > right.touched : left.id > right.id;
    });
}

// Asks for the details of the spools in use, because their weight changes with every print.
void Moonraker::refresh_spools()
{
    if (state_.spoolman.connected != true) return;
    for (const auto& slot : state_.filament) {
        if (slot.spool > 0) query(Query::spool, std::to_string(slot.spool));
    }
    if (state_.spoolman.active > 0) query(Query::spool, std::to_string(state_.spoolman.active));
}

// The command of assign_spool() returns before anything has happened. So this waits until the toolhead shows the
// spool, and until Spoolman shows the tag.
void Moonraker::check_link(Clock::time_point now)
{
    if (!link_) return;
    const bool assigned = state_.filament[link_->tool].spool == link_->id;
    if (assigned && (!link_->id || link_->tag.empty() || link_->tag_linked)) {
        say(!link_->id ? "Spool removed" : link_->tag.empty() ? "Spool set" : "Spool set and tag linked");
        link_.reset();
    } else if (now >= link_->deadline) {
        say(assigned ? "The spool is set, but its tag could not be linked" : "Spoolman did not confirm the change");
        link_.reset();
    } else if (assigned && now >= link_->ask_at) {
        link_->ask_at = now + 1s;
        query(Query::spool, std::to_string(link_->id));
    }
}

// A new time, or the end of the reader's work, says that there is a result.
void Moonraker::update_tag_reader(int tool, json_object* detector)
{
    if (!detector) return;
    auto& reader = tag_readers_[tool];
    const bool was_busy = reader.busy;
    if (auto* states = get(detector, "state")) reader.busy = json::integer(json::at(states, tool)).value_or(0) != 0;
    const auto at = json::number(get(json::at(get(detector, "info"), tool), "CARD_EVENT_TIME")).value_or(reader.result_at);
    const bool new_result = at != reader.result_at;
    reader.result_at = at;
    if (state_.filament[tool].tag_read != TagRead::reading || reader.finished) return;
    reader.started = reader.started || reader.busy;
    if (reader.busy || (!new_result && !(reader.started && was_busy))) return;
    reader.finished = true;
    reader.deadline = Clock::now() + spool_timeout;
    reader.ask_at = {};
    reader.generation = state_.spoolman.generation;
}

// After the reader, SpoolLink looks for the spool. It does not say so when there is none, so this waits a little.
void Moonraker::check_tags(Clock::time_point now)
{
    if (tag_request_.empty()) return;
    bool waiting = false;
    for (const int tool : tag_request_) {
        auto& slot = state_.filament[tool];
        auto& reader = tag_readers_[tool];
        if (slot.tag_read != TagRead::reading) continue;
        if (!reader.finished) {
            if (now >= reader.deadline) slot.tag_read = TagRead::no_answer;
        } else if (slot.tag.empty()) {
            slot.tag_read = TagRead::no_tag;
        } else {
            const auto* spool = slot.spool > 0 ? state_.spoolman.find(slot.spool) : nullptr;
            // Only news counts, because the tag may have moved to another spool.
            const bool fresh = state_.spoolman.generation != reader.generation;
            if (fresh && spool && std::find(spool->tags.begin(), spool->tags.end(), slot.tag) != spool->tags.end()) {
                slot.tag_read = TagRead::matched;
            } else if (now >= reader.deadline) {
                slot.tag_read = TagRead::unknown;
            } else if (slot.spool > 0 && now >= reader.ask_at) {
                reader.ask_at = now + 1s;
                query(Query::spool, std::to_string(slot.spool));
            }
        }
        waiting = waiting || slot.tag_read == TagRead::reading;
    }
    if (!waiting) report_tags();
}

// One toolhead gets a full answer. For several, only what the user should look at is named.
void Moonraker::report_tags()
{
    const auto tools = std::move(tag_request_);
    tag_request_.clear();
    std::string unknown;
    int matched = 0, silent = 0;
    for (const int tool : tools) {
        const auto result = state_.filament[tool].tag_read;
        matched += result == TagRead::matched;
        silent += result == TagRead::no_answer;
        if (result == TagRead::unknown) unknown += (unknown.empty() ? "" : ", ") + std::to_string(tool + 1);
    }
    if (tools.size() > 1) {
        if (!unknown.empty()) say("New tag on toolhead " + unknown);
        else if (matched) say(matched == 1 ? "1 tag matched" : std::to_string(matched) + " tags matched");
        else say(silent ? "The tag reader did not answer" : "No tags found");
        return;
    }
    const auto& slot = state_.filament[tools.front()];
    if (matched) say("Tag matched to spool #" + std::to_string(slot.spool));
    else if (silent) say("The tag reader did not answer");
    else if (unknown.empty()) say("No tag found. Nothing was changed.");
    else say("New tag. Choose a spool to link it.");
}

// Reports to the printer's message list when the storage is full, and clears that again when there is space. Other
// programs learn about it from there.
void Moonraker::read_storage(json_object* result)
{
    const auto free = json::integer(get(result, "free_space"));
    if (!free || !json::integer(get(result, "total_space"))) return;
    const bool full = *free <= 0;
    if (storage_full_ == full) return;
    storage_full_ = full;
    if (full) {
        raise(9, "Storage space is full", 2);
    } else {
        // Also after a restart, when an earlier report may still be there.
        command("server.exception.clear", json::object("id", storage_module, "index", 0, "code", 9), Lane::setting, "",
                [this](json_object*, const std::string&) { if (state_.messages_generation) query(Query::messages); });
    }
}

// Adds a problem to the printer's message list, where every program can see it.
void Moonraker::raise(int code, const std::string& text, int level)
{
    command("server.exception.raise", json::object("id", storage_module, "index", 0, "code", code, "level", level,
                                                   "oneshot", 0, "message", text),
            Lane::setting, "", [](json_object*, const std::string&) {});
}

// Replaces the list of reported problems.
void Moonraker::update_messages(json_object* list)
{
    if (!json_object_is_type(list, json_type_array)) return;
    state_.messages.clear();
    for (std::size_t index = 0; index < std::min<std::size_t>(json::size(list), 100); ++index) {
        state_.messages.push_back(read_message(json::at(list, index)));
    }
    ++state_.messages_generation;
}

// Handles an event that Moonraker sends without being asked.
void Moonraker::notification(const std::string& method, json_object* payload)
{
    if (method == "notify_filelist_changed") {
        refresh_files_ = state_.files_generation != 0 || state_.files_pending;
        check_storage_at_ = std::min(check_storage_at_, Clock::now());
    } else if (method == "notify_exception_status") {
        update_messages(get(json::at(payload, 0), "exceptions"));
    } else if (method == "notify_exception_notification") {
        auto* record = json::at(payload, 0);
        if (json::integer(get(record, "code"))) {
            const auto message = read_message(record);
            // The same problem can be reported again and again.
            state_.messages.erase(std::remove_if(state_.messages.begin(), state_.messages.end(),
                                                 [&](const DeviceMessage& old) { return old.same_as(message); }),
                                  state_.messages.end());
            if (state_.messages.size() >= 100) state_.messages.erase(state_.messages.begin());
            state_.messages.push_back(message);
            ++state_.messages_generation;
            const bool waiting = std::any_of(state_.alerts.begin(), state_.alerts.end(),
                                             [&](const DeviceMessage& old) { return old.same_as(message); });
            // In a flood of errors the first ones tell the cause. The others stay in the list above.
            if (!waiting && state_.alerts.size() < 10) state_.alerts.push_back(message);
        }
    } else if (method == "notify_spoolman_status_changed") {
        state_.spoolman.connected = json::flag(get(json::at(payload, 0), "spoolman_connected")).value_or(false);
        refresh_spools();
    } else if (method == "notify_active_spool_set") {
        state_.spoolman.active = json::integer(get(json::at(payload, 0), "spool_id")).value_or(0);
        refresh_spools();
    } else if (method == "notify_client_access") {
        access_requested(json_object_is_type(payload, json_type_array) ? json::at(payload, 0) : payload);
    }
}

// A client wants to use the printer. The request waits until the user has answered it.
void Moonraker::access_requested(json_object* request)
{
    const auto first = [request](std::initializer_list<const char*> keys) {
        for (const char* key : keys) {
            if (auto text = json::text(get(request, key)); !text.empty()) return text;
        }
        return std::string();
    };
    AccessRequest access{first({"clientid"}), first({"app_id"}), first({"username", "nickname", "name", "device_name"})};
    if (access.client.empty()) return;
    auto& queue = state_.access_requests;
    // A client that asks again replaces its earlier request.
    queue.erase(std::remove_if(queue.begin(), queue.end(), [&access](const AccessRequest& old) {
        return old.client == access.client;
    }), queue.end());
    if (queue.size() < 5) queue.push_back(std::move(access));
}
