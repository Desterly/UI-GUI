// Runs the printer's own scripts and programs, and reports how they ended.

#include "device/system.hpp"

#include "util/process.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>

namespace {
namespace fs = std::filesystem;
// The files and directories of the printer that are used below.
constexpr const char* usb_mount = "/mnt/udisk";
constexpr const char* advanced_flag = "/oem/printer_data/.fluidd";

// The first bytes of every firmware package.
constexpr std::array<unsigned char, 4> firmware_mark{0x88, 0x1a, 0x47, 0xdf};

// Looks at the first bytes of a file, so that a renamed file is not offered as an update.
bool is_firmware(const fs::path& path)
{
    std::array<unsigned char, 4> start{};
    std::ifstream file(path, std::ios::binary);
    return file.read(reinterpret_cast<char*>(start.data()), start.size()) && start == firmware_mark;
}
}

// Adds the kind of task to the status of the background thread.
System::Status System::snapshot() const
{
    Status status;
    static_cast<JobStatus&>(status) = jobs_.snapshot();
    status.task = task_;
    return status;
}

// Starts a job, and remembers what it is if it was accepted.
bool System::start(Task task, std::string success, JobRunner::Work work)
{
    if (!jobs_.start(0, std::move(success), std::move(work))) return false;
    task_ = task;
    return true;
}

// Runs a program and returns its exit code. Under a test root, programs come from that root instead of the real
// system.
int System::run(std::vector<std::string> command, int seconds)
{
    auto& program = command.front();
    if (program.front() == '/') program = at(program);
    else if (!root_.empty()) program = at("/bin/" + program);
    return run_program(command, std::chrono::seconds(seconds), jobs_.stopping());
}

// Whether a USB drive is mounted, instead of the empty directory behind it.
bool System::drive_mounted() const
{
    struct stat mount{};
    struct stat parent{};
    const auto path = at(usb_mount);
    if (stat(path.c_str(), &mount) || stat((path + "/..").c_str(), &parent)) return false;
    return S_ISDIR(mount.st_mode) && (mount.st_dev != parent.st_dev || !root_.empty());
}

// The setting is simply a file that exists or not.
bool System::advanced() const { return access(at(advanced_flag).c_str(), F_OK) == 0; }

// Creates or removes that file, then restarts Moonraker, which reads it at startup.
bool System::set_advanced(bool on)
{
    return start(Task::advanced, on ? "Advanced mode enabled" : "Advanced mode disabled", [this, on] {
        if (on) std::ofstream(at(advanced_flag)).close();
        else unlink(at(advanced_flag).c_str());
        if (advanced() != on) return std::string("Could not save this setting");
        sync();
        return run({"/etc/init.d/S61moonraker", "restart"}, 60) == 0 ? "" : std::string("Restart the printer to finish");
    });
}

// Looks for the server's process by name.
bool System::ssh_running() const
{
    std::error_code error;
    for (fs::directory_iterator process(at("/proc"), error), end; !error && process != end; process.increment(error)) {
        std::ifstream file(process->path() / "comm");
        std::string name;
        if (file >> name && name == "dropbear") return true;
    }
    return false;
}

// Uses the service's own start script.
bool System::set_ssh(bool on)
{
    return start(Task::ssh, on ? "Root access granted" : "Root access closed", [this, on] {
        const int result = run({"/etc/init.d/S50dropbear", on ? "start" : "stop", "--force"}, 30);
        return result == 0 ? "" : std::string("The SSH service did not answer");
    });
}

// Looks for firmware packages on the USB drive and in the printer's firmware directory. Hidden files and anything
// that is not a package are left out.
std::vector<System::Firmware> System::firmware_files() const
{
    std::vector<Firmware> result;
    const auto scan = [this, &result](const char* directory, bool usb) {
        std::error_code error;
        for (fs::directory_iterator file(at(directory), error), end; !error && file != end; file.increment(error)) {
            std::error_code probe;
            const auto name = file->path().filename().string();
            if (name.front() == '.' || !file->is_regular_file(probe) || !is_firmware(file->path())) continue;
            result.push_back({std::string(directory) + "/" + name, static_cast<long long>(file->file_size(probe)), usb});
        }
    };
    if (drive_mounted()) scan(usb_mount, true);
    scan("/userdata/gcodes/firmware", false);
    std::sort(result.begin(), result.end(), [](const Firmware& left, const Firmware& right) { return left.path < right.path; });
    return result;
}
