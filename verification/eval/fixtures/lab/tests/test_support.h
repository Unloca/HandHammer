#pragma once

#include <cstdio>

namespace test_support {

inline int &failures()
{
    static int value = 0;
    return value;
}

inline void check(bool ok, const char *expression, int line)
{
    if (ok)
        return;
    std::printf("FAIL line %d: %s\n", line, expression);
    ++failures();
}

} // namespace test_support

#define CHECK(expr) test_support::check((expr), #expr, __LINE__)
