#include "test_support.h"
#include "text.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {

int runScenario(const std::string &scenario)
{
    if (scenario == "roundtrip") {
        CHECK(join({"a", "b", "c"}, ";") == "a;b;c");
        const std::vector<std::string> parts = split("a;b;c", ';');
        CHECK(parts.size() == 3);
        CHECK(parts[0] == "a" && parts[1] == "b" && parts[2] == "c");
        CHECK(join(split("alpha;beta", ';'), "|") == "alpha|beta");
        CHECK(split("", ';').size() == 1);
    } else if (scenario == "config") {
        CHECK(splitFields("a;b;c").size() == 3);
        CHECK(splitFields("x;;z").size() == 3);
        CHECK(splitFields("single").size() == 1);
    } else if (scenario == "normalize") {
        CHECK(normalizeName("  My Item ") == "my-item");
        CHECK(normalizeName("Widget") == "widget");
        CHECK(normalizeName("C++ Notes") == "c++-notes");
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
        std::printf("usage: text_test <roundtrip|config|normalize>\n");
        return 2;
    }
    const int status = runScenario(argv[1]);
    std::printf("text %s %s\n", argv[1], status == 0 ? "PASS" : "FAIL");
    return status;
}
