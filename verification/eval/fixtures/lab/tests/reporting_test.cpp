#include "contacts.h"
#include "reporting.h"
#include "test_support.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {

int runScenario(const std::string &scenario)
{
    if (scenario == "summary") {
        const std::vector<std::string> lines = {
            "Alice;555-1234",
            "Bob; 777 888 9999",
            "not-a-contact",
        };
        CHECK(buildContactReport(lines) == "Alice <5551234>\nBob <7778889999>");
        CHECK(buildContactReport({}) == "");
        const std::vector<Contact> loaded = loadContacts(lines);
        CHECK(loaded.size() == 2);
        CHECK(loaded.front().name == "Alice");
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
        std::printf("usage: reporting_test <summary>\n");
        return 2;
    }
    const int status = runScenario(argv[1]);
    std::printf("reporting %s %s\n", argv[1], status == 0 ? "PASS" : "FAIL");
    return status;
}
