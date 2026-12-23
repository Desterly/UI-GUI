// Safe writing of small files.

#include "util/file.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>
#include <unistd.h>

// Writes a temporary file, makes sure that it has reached the disk, and only then gives it the real name.
bool write_atomically(const std::string& path, const std::string& content)
{
    const auto pattern = path + ".XXXXXX";
    std::vector<char> temporary(pattern.begin(), pattern.end());
    temporary.push_back('\0');
    const int fd = mkstemp(temporary.data());
    if (fd < 0) return false;
    const bool written = write(fd, content.data(), content.size()) == static_cast<ssize_t>(content.size());
    const bool synced = fsync(fd) == 0;
    const bool closed = close(fd) == 0;
    if (written && synced && closed && std::rename(temporary.data(), path.c_str()) == 0) return true;
    unlink(temporary.data());
    return false;
}
