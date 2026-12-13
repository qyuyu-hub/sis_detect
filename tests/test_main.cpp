#include "test_framework.hpp"

#include <exception>

int main() {
    int failures = 0;
    for (const auto& test : test::registry()) {
        try {
            test.function();
            std::cout << "[PASS] " << test.name << '\n';
        } catch (const std::exception& error) {
            ++failures;
            std::cerr << "[FAIL] " << test.name << ": " << error.what() << '\n';
        }
    }
    std::cout << test::registry().size() - static_cast<std::size_t>(failures) << "/" << test::registry().size()
              << " tests passed\n";
    return failures == 0 ? 0 : 1;
}
