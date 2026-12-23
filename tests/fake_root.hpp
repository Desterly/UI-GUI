// A stand-in for the printer's file system.

#pragma once

#include "device/system.hpp"

#include <filesystem>
#include <fstream>
#include <string>

// A directory that stands in for the printer's file system. Its programs only write down their
// arguments, so that no test can restart or erase the computer it runs on.
struct FakeRoot {
    const std::filesystem::path path;

    // Creates the directories and programs that the code expects.
    explicit FakeRoot(const std::string& name) : path("/tmp/u1-gui-test-" + name)
    {
        namespace fs = std::filesystem;
        fs::remove_all(path);
        for (const char* directory : {"bin", "home/lava/bin", "etc/init.d", "oem/printer_data", "mnt/udisk", "userdata/gcodes", "tmp", "proc"}) {
            fs::create_directories(path / directory);
        }
        for (const char* program : {"etc/init.d/S61moonraker", "etc/init.d/S50dropbear"}) script(program);
    }
    ~FakeRoot() { std::filesystem::remove_all(path); }

    // Adds a program that writes down its arguments, and then runs `body`.
    void script(const std::string& program, const std::string& body = "")
    {
        const auto file = path / program;
        std::ofstream(file) << "#!/bin/sh\necho \"" << file.filename().string() << " $*\" >> " << (path / "calls").string() << "\n" << body << "\n";
        std::filesystem::permissions(file, std::filesystem::perms::owner_all);
    }
    // Adds a file.
    void write(const std::string& name, const std::string& content)
    {
        std::filesystem::create_directories((path / name).parent_path());
        std::ofstream(path / name, std::ios::binary) << content;
    }
    // Whether a file exists.
    bool has(const std::string& name) const { return std::filesystem::exists(path / name); }
    // Every program that was run, one per line.
    std::string calls() const
    {
        std::ifstream file(path / "calls");
        return {std::istreambuf_iterator<char>(file), {}};
    }
    // Whether a program was run with this in its arguments.
    bool called(const std::string& text) const { return calls().find(text) != std::string::npos; }
};
