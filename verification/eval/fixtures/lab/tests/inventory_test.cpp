#include "inventory.h"
#include "test_support.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {

int runScenario(const std::string &scenario)
{
    if (scenario == "report") {
        const std::vector<std::string> lines = {
            "apple;3",
            "pear;2",
            " apple ;4",
            "not-a-valid-line",
            "pear;1",
        };
        const std::map<std::string, int> stock = parseInventory(lines);
        CHECK(stock.size() == 2);
        CHECK(stock.count("apple") == 1);
        CHECK(stock.count("pear") == 1);
        if (stock.count("apple") == 1)
            CHECK(stock.at("apple") == 7);
        if (stock.count("pear") == 1)
            CHECK(stock.at("pear") == 3);
        CHECK(formatInventory(stock) == "apple=7;pear=3");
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
        std::printf("usage: inventory_test <report>\n");
        return 2;
    }
    const int status = runScenario(argv[1]);
    std::printf("inventory %s %s\n", argv[1], status == 0 ? "PASS" : "FAIL");
    return status;
}
