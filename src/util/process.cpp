// Running other programs.

#include "util/process.hpp"

#include <algorithm>
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

// Starts the program in a process group of its own and checks on it every 50 ms. When time is up, the whole group is
// ended, including anything that a script has started.
int run_program(const std::vector<std::string>& command, std::chrono::seconds limit, const std::atomic<bool>& stop)
{
    if (command.empty()) return -1;
    // Everything is prepared before fork(): the child of a threaded program may not allocate.
    std::vector<std::string> candidates;
    if (command.front().find('/') != std::string::npos) candidates.push_back(command.front());
    else for (const char* directory : {"/sbin/", "/usr/sbin/", "/bin/", "/usr/bin/"}) candidates.push_back(directory + command.front());
    std::vector<char*> arguments;
    for (const auto& argument : command) arguments.push_back(const_cast<char*>(argument.c_str()));
    arguments.push_back(nullptr);
    const long open_files = std::min(sysconf(_SC_OPEN_MAX), 4096L);

    const pid_t child = fork();
    if (child < 0) return -1;
    if (child == 0) {
        // A group of its own, so that the whole script can be stopped.
        setpgid(0, 0);
        const int nothing = open("/dev/null", O_RDWR);
        for (int fd = 0; nothing >= 0 && fd < 3; ++fd) dup2(nothing, fd);
        // Services that a script starts must not keep the display and the printer's socket open.
        for (long fd = 3; fd < open_files; ++fd) close(static_cast<int>(fd));
        std::signal(SIGINT, SIG_DFL);
        std::signal(SIGTERM, SIG_DFL);
        for (const auto& path : candidates) execv(path.c_str(), arguments.data());
        _exit(127);
    }
    const auto deadline = std::chrono::steady_clock::now() + limit;
    int status = 0;
    while (true) {
        const auto ended = waitpid(child, &status, WNOHANG);
        if (ended == child) return WIFEXITED(status) && WEXITSTATUS(status) != 127 ? WEXITSTATUS(status) : -1;
        if (ended < 0) return -1;
        if (stop || std::chrono::steady_clock::now() >= deadline) {
            kill(-child, SIGKILL);
            kill(child, SIGKILL);
            waitpid(child, &status, 0);
            return -1;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}
