// Safe writing of small files.

#pragma once

#include <string>

// Replaces a file through a temporary in the same directory, so a power cut leaves
// either the old content or the new content.
bool write_atomically(const std::string& path, const std::string& content);
