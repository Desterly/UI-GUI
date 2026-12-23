// The background thread behind Storage and System.

#include "device/job_runner.hpp"

#include <utility>

// Starts the thread.
JobRunner::JobRunner() : worker_([this] { run(); }) {}

// Tells the running job to stop and waits until the thread has ended.
JobRunner::~JobRunner()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
    }
    wake_.notify_one();
    worker_.join();
}

// Copies the status under the lock.
JobStatus JobRunner::snapshot() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}

// Resets the status and wakes the thread. The revision only ever goes up, so that a page can tell a new job from the
// one it already knows.
bool JobRunner::start(int total, std::string success, Work work)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (status_.busy) return false;
    const auto revision = status_.revision + 1;
    status_ = {};
    status_.busy = true;
    status_.total = total;
    status_.revision = revision;
    success_ = std::move(success);
    work_ = std::move(work);
    wake_.notify_one();
    return true;
}

// Counts one more part as done. Called by the job itself.
void JobRunner::advance()
{
    std::lock_guard<std::mutex> lock(mutex_);
    ++status_.done;
    ++status_.revision;
}

// The body of the thread: waits for a job, does it without holding the lock, and records the result.
void JobRunner::run()
{
    while (true) {
        Work work;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_.wait(lock, [this] { return stop_ || work_; });
            if (stop_) return;
            work.swap(work_);
        }
        const auto error = work();
        std::lock_guard<std::mutex> lock(mutex_);
        status_.busy = false;
        status_.failed = !error.empty();
        status_.message = error.empty() ? success_ : error;
        ++status_.revision;
    }
}
