#include "stats.h"
#include "test_support.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

int runScenario(const std::string &scenario)
{
    if (scenario == "median") {
        CHECK(std::fabs(median({5, 1, 3}) - 3.0) < 1e-9);
        CHECK(std::fabs(median({4, 1, 3, 2}) - 2.5) < 1e-9);
        CHECK(std::fabs(median({7}) - 7.0) < 1e-9);
        CHECK(std::fabs(median({}) - 0.0) < 1e-9);
    } else {
        std::printf("unknown scenario: %s\n", scenario.c_str());
        return 2;
    }
    return test_support::failures() == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 2) {
        std::printf("usage: stats_test <median>\n");
        return 2;
    }
    const int status = runScenario(argv[1]);
    std::printf("stats %s %s\n", argv[1], status == 0 ? "PASS" : "FAIL");
    return status;
}
