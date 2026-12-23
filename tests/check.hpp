// A few lines of test framework, so that the project needs no further library. TEST defines a test, and CHECK and
// CHECK_EQUAL look at a result.

#pragma once

#include <exception>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace check {
// Every test in this program, in the order of the file.
inline std::vector<std::pair<std::string, std::function<void()>>>& tests()
{
    static std::vector<std::pair<std::string, std::function<void()>>> all;
    return all;
}

// Adds a test to the list. TEST creates one of these.
struct Register {
    Register(const char* name, std::function<void()> body) { tests().emplace_back(name, std::move(body)); }
};

// A value as text, for the message of a failed check.
template<class T>
std::string show(const T& value)
{
    std::ostringstream out;
    out << value;
    return out.str();
}

// Ends the test when the two values differ.
template<class A, class B>
void equal(const A& actual, const B& expected, const char* text, int line)
{
    if (actual == expected) return;
    throw std::runtime_error("line " + std::to_string(line) + ": " + text + "\n    got      " + show(actual) +
                             "\n    expected " + show(expected));
}

// Ends the test when `value` is false.
inline void truth(bool value, const char* text, int line)
{
    if (!value) throw std::runtime_error("line " + std::to_string(line) + ": " + text);
}

// Runs the tests and returns an exit status. An argument selects those whose name contains it.
inline int run(int argc, char** argv)
{
    int failed = 0;
    for (const auto& [name, body] : tests()) {
        if (argc > 1 && name.find(argv[1]) == std::string::npos) continue;
        try {
            body();
            std::cout << "ok    " << name << std::endl;
        } catch (const std::exception& error) {
            ++failed;
            std::cout << "FAIL  " << name << "\n    " << error.what() << std::endl;
        }
    }
    return failed ? 1 : 0;
}
}

#define TEST(name) \
    static void name(); \
    static const check::Register register_##name(#name, name); \
    static void name()
#define CHECK(...) check::truth(static_cast<bool>(__VA_ARGS__), #__VA_ARGS__, __LINE__)
#define CHECK_EQUAL(actual, expected) check::equal(actual, expected, #actual, __LINE__)
