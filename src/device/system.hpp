// Everything that needs the printer's operating system instead of a request to the printer: SSH and
// firmware files.

#pragma once

#include "device/job_runner.hpp"

#include <string>
#include <utility>
#include <vector>

// Work on the printer's operating system that has no Moonraker request. It runs the firmware's own
// scripts and programs in the background, one at a time.
class System {
public:
    // What the background thread is working on.
    enum class Task { none, advanced, ssh };
    // The state of a job, together with what the job is.
    struct Status : JobStatus {
        // What `message` is about.
        Task task = Task::none;
    };
    // A firmware package that was found on a drive or on the printer.
    struct Firmware {
        std::string path;
        long long size = 0;
        bool usb = false;
    };

    // `root` is put before every path, for the tests. Programs then come from its bin directory.
    explicit System(std::string root = {}) : root_(std::move(root)) {}

    // The progress or the result of the last job.
    Status snapshot() const;

    // Lets Fluidd and other programs change the printer's configuration files. Moonraker restarts.
    bool set_advanced(bool on);
    // Whether that is allowed now.
    bool advanced() const;
    // Starts or stops the SSH server.
    bool set_ssh(bool on);
    // Whether an SSH server is running, whoever started it.
    bool ssh_running() const;
    // Firmware files on the USB drive and on the printer.
    std::vector<Firmware> firmware_files() const;

private:
    bool start(Task task, std::string success, JobRunner::Work work);
    int run(std::vector<std::string> command, int seconds);
    bool drive_mounted() const;
    // The path inside `root_`.
    std::string at(const std::string& path) const { return root_ + path; }

    const std::string root_;
    Task task_ = Task::none;
    // Last, so that its work ends before the rest goes away.
    JobRunner jobs_;
};
