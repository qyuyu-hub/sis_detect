#pragma once

#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace test {

struct TestCase {
    std::string name;
    std::function<void()> function;
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> tests;
    return tests;
}

struct Registrar {
    Registrar(std::string name, std::function<void()> function) {
        registry().push_back(TestCase{std::move(name), std::move(function)});
    }
};

inline void fail(const std::string& file, int line, const std::string& message) {
    throw std::runtime_error(file + ":" + std::to_string(line) + ": " + message);
}

}  // namespace test

#define TEST_CASE(name) \
    static void name(); \
    static ::test::Registrar name##_registrar(#name, name); \
    static void name()

#define REQUIRE(condition) \
    do { if (!(condition)) ::test::fail(__FILE__, __LINE__, "REQUIRE failed: " #condition); } while (false)

#define REQUIRE_THROWS(expression) \
    do { \
        bool thrown = false; \
        try { (void)(expression); } catch (...) { thrown = true; } \
        if (!thrown) ::test::fail(__FILE__, __LINE__, "REQUIRE_THROWS failed: " #expression); \
    } while (false)
