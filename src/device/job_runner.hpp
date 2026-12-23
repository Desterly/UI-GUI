// A single background thread for work that would freeze the interface, such as copying files or running scripts.

#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

// Where the current job stands, or how the last one ended.
struct JobStatus {
    bool busy = false;
    // Parts that are finished, and how many there are. `total` stays 0 for work without parts.
    int done = 0;
    int total = 0;
    // The result of the last job, once it has ended.
    std::string message;
    bool failed = false;
    // Changes with every step, and when a job starts or ends.
    unsigned revision = 0;
};

// Does slow work in the background, one job at a time.
class JobRunner {
public:
    using Work = std::function<std::string()>;  // Returns what went wrong, or nothing.

    // Starts the thread, which then waits for work.
    JobRunner();
    // Waits for the current job, so long work should look at stopping().
    ~JobRunner();
    JobRunner(const JobRunner&) = delete;
    JobRunner& operator=(const JobRunner&) = delete;

    // Safe to call from any thread.
    JobStatus snapshot() const;
    // Starts `work` and shows `success` when it returns nothing. Returns false while another job runs.
    bool start(int total, std::string success, Work work);
    // One of the `total` parts is done.
    void advance();
    // The interface is closing. Long work should end.
    const std::atomic<bool>& stopping() const { return stop_; }

private:
    void run();

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    Work work_;
    std::string success_;
    JobStatus status_;
    std::atomic<bool> stop_{false};
    std::thread worker_;
};
