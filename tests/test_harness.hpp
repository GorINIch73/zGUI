#pragma once

#include <cstdlib>
#include <iostream>
#include <string_view>

namespace test {

inline int failures = 0;

inline void expect(bool condition, std::string_view message) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

} // namespace test

#define EXPECT_TRUE(expr) ::test::expect((expr), #expr)
#define EXPECT_EQ(lhs, rhs) ::test::expect(((lhs) == (rhs)), #lhs " == " #rhs)

