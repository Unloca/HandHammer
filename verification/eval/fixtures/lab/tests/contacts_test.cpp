#include "contacts.h"
#include "test_support.h"

#include <cstdio>
#include <string>

namespace {

int runScenario(const std::string &scenario)
{
    if (scenario == "phone") {
        CHECK(canonicalPhone("(555) 123-4567") == "5551234567");
        CHECK(canonicalPhone("+1-555-123-4567") == "15551234567");
        CHECK(canonicalPhone("n/a") == "");
    } else if (scenario == "parse") {
        const Contact alice = parseContact("Alice; 555-1234");
        CHECK(alice.name == "Alice");
        CHECK(alice.phone == "5551234");
        const Contact invalid = parseContact("no separator here");
        CHECK(invalid.name == "");
        const Contact tooShort = parseContact("Bob;12");
        CHECK(tooShort.name == "");
    } else if (scenario == "format") {
        const Contact contact{"Alice", "555-1234"};
        CHECK(formatContact(contact) == "Alice <5551234>");
        CHECK(isValidContact(contact));
        CHECK(!isValidContact(Contact{"", "5551234"}));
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
        std::printf("usage: contacts_test <phone|parse|format>\n");
        return 2;
    }
    const int status = runScenario(argv[1]);
    std::printf("contacts %s %s\n", argv[1], status == 0 ? "PASS" : "FAIL");
    return status;
}
