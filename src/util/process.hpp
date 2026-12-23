// Running other programs.

#pragma once

#include <atomic>
#include <chrono>
#include <string>
#include <vector>

// Runs a program without a shell and waits for it. Returns its exit code, or -1 when it could not be
// started, was killed, or took longer than `limit`. Setting `stop` ends it early.
int run_program(const std::vector<std::string>& command, std::chrono::seconds limit, const std::atomic<bool>& stop);
