// Starts the Python helper that reads print files, and turns its answer into data.

#include "preview/print_preview.hpp"

#include "preview/preview_script.hpp"
#include "util/json.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace {
// Runs the helper and returns what it printed. Stops it after six seconds, or when it prints too much. Returns an
// empty text if anything went wrong.
std::string invoke(const std::string& root, const std::string& path, const std::string& plate,
                   const std::string& thumbnail) {
    int pipe_fd[2];
    if (pipe2(pipe_fd, O_CLOEXEC) != 0) return {};
    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions) != 0) {
        close(pipe_fd[0]); close(pipe_fd[1]); return {};
    }
    posix_spawn_file_actions_adddup2(&actions, pipe_fd[1], STDOUT_FILENO);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    std::array<const char*, 9> args{"/usr/bin/python3", "-I", "-c", preview_script,
                                    root.c_str(), path.c_str(), plate.c_str(), thumbnail.c_str(), nullptr};
    pid_t child = 0;
    const int result = posix_spawn(&child, args[0], &actions, nullptr, const_cast<char* const*>(args.data()), environ);
    posix_spawn_file_actions_destroy(&actions);
    close(pipe_fd[1]);
    if (result != 0) { close(pipe_fd[0]); return {}; }
    std::string output;
    bool eof = false;
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(6);
    while (output.size() < 1500000 && std::chrono::steady_clock::now() < until) {
        pollfd read_fd{pipe_fd[0], POLLIN, 0};
        if (poll(&read_fd, 1, 100) <= 0) continue;
        char buffer[8192];
        const auto bytes = read(pipe_fd[0], buffer, sizeof buffer);
        if (bytes <= 0) { eof = bytes == 0; break; }
        output.append(buffer, static_cast<std::size_t>(bytes));
    }
    close(pipe_fd[0]);
    if (!eof) kill(child, SIGKILL);
    int status = 0;
    while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
    return eof && WIFEXITED(status) && WEXITSTATUS(status) == 0 ? output : std::string{};
}
}

// Reads the helper's JSON. Nothing in it is trusted: numbers are checked, lists are limited and oversized pictures
// are left out.
PreviewData read_preview(const std::string& root, const std::string& path, int plate, const std::string& thumbnail) {
    PreviewData data;
    data.path = path;
    const auto output = invoke(root, path, std::to_string(plate), thumbnail);
    const auto report = json::parse(output);
    if (!report) { data.error = "Print preview unavailable"; return data; }
    data.error = json::text(json::get(report.get(), "error"));
    data.package = json_object_get_boolean(json::get(report.get(), "package"));
    auto* plates = json::get(report.get(), "plates");
    for (std::size_t i = 0; i < json::size(plates) && i < 35; ++i) {
        auto* object = json::at(plates, i);
        PlatePreview preview;
        preview.number = json_object_get_int(json::get(object, "number"));
        preview.material = json::text(json::get(object, "material"));
        preview.width = json_object_get_uint64(json::get(object, "width"));
        preview.height = json_object_get_uint64(json::get(object, "height"));
        auto* tools = json::get(object, "tools");
        for (std::size_t tool = 0; tool < json::size(tools) && tool < 32; ++tool) {
            const int value = json_object_get_int(json::at(tools, tool));
            if (value >= 0 && value < 32) preview.tools.push_back(value);
        }
        preview.materials.resize(preview.tools.size());
        preview.colors.resize(preview.tools.size());
        auto* filaments = json::get(object, "filaments");
        for (std::size_t entry = 0; entry < json::size(filaments); ++entry) {
            auto* filament = json::at(filaments, entry);
            const auto slot = std::find(preview.tools.begin(), preview.tools.end(), json::integer(json::at(filament, 0)).value_or(-1));
            if (slot == preview.tools.end()) continue;
            preview.materials[slot - preview.tools.begin()] = json::text(json::at(filament, 1));
            preview.colors[slot - preview.tools.begin()] = json::text(json::at(filament, 2));
        }
        auto* nozzles = json::get(object, "nozzles");
        for (std::size_t entry = 0; entry < json::size(nozzles); ++entry) {
            preview.nozzles.push_back(std::atof(json::text(json::at(nozzles, entry)).c_str()));
        }
        auto* types = json::get(object, "nozzle_types");
        for (std::size_t entry = 0; entry < json::size(types); ++entry) {
            preview.nozzle_types.push_back(json::text(json::at(types, entry)));
        }
        const auto encoded = json::text(json::get(object, "png"));
        if (preview.width <= 1024 && preview.height <= 1024 && encoded.size() <= 1280 * 1024) {
            preview.png.reserve(encoded.size() / 2);
            for (std::size_t idx = 0; idx + 1 < encoded.size(); idx += 2) {
                unsigned byte = 0;
                const auto* end = encoded.data() + idx + 2;
                const auto parsed = std::from_chars(end - 2, end, byte, 16);
                if (parsed.ec != std::errc{} || parsed.ptr != end) { preview.png.clear(); break; }
                preview.png.push_back(static_cast<unsigned char>(byte));
            }
        }
        if (preview.number > 0 && preview.number <= 35) data.plates.push_back(std::move(preview));
    }
    return data;
}
