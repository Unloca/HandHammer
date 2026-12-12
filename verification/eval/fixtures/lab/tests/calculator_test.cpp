#include "calculator.h"
#include "test_support.h"

#include <cstdio>
#include <string>

namespace {

int runScenario(const std::string &scenario)
{
    if (scenario == "basic") {
        CHECK(evaluate("1+2") == 3);
        CHECK(evaluate("7-2") == 5);
        CHECK(evaluate("6/2") == 3);
        CHECK(evaluate("2*3") == 6);
    } else if (scenario == "precedence") {
        CHECK(evaluate("2+3*4") == 14);
        CHECK(evaluate("(2+3)*4") == 20);
        CHECK(evaluate("10-2*3") == 4);
        CHECK(evaluate("(8-2)/3") == 2);
    } else if (scenario == "tokenizer") {
        CHECK(evaluate("12+30") == 42);
        CHECK(evaluate("7*8") == 56);
        CHECK(evaluate("100-25") == 75);
        CHECK(evaluate("144/12") == 12);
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
        std::printf("usage: calculator_test <basic|precedence|tokenizer>\n");
        return 2;
    }
    const int status = runScenario(argv[1]);
    std::printf("calculator %s %s\n", argv[1], status == 0 ? "PASS" : "FAIL");
    return status;
}
