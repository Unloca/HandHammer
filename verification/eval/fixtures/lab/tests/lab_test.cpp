#include "lab.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

int gFailures = 0;

void check(bool ok, const char *expression, int line)
{
    if (ok)
        return;
    std::printf("FAIL line %d: %s\n", line, expression);
    ++gFailures;
}

#define CHECK(expr) check((expr), #expr, __LINE__)

int runTask(const std::string &name)
{
    if (name == "task_add") {
        CHECK(add(2, 3) == 5);
        CHECK(add(-4, 4) == 0);
    } else if (name == "task_clamp") {
        CHECK(clamp(5, 0, 3) == 3);
        CHECK(clamp(-1, 0, 3) == 0);
        CHECK(clamp(2, 0, 3) == 2);
    } else if (name == "task_palindrome") {
        CHECK(isPalindrome("abcba"));
        CHECK(isPalindrome(""));
        CHECK(!isPalindrome("abcd"));
    } else if (name == "task_gcd") {
        CHECK(gcd(12, 8) == 4);
        CHECK(gcd(9, 6) == 3);
        CHECK(gcd(7, 13) == 1);
    } else if (name == "task_reverse") {
        CHECK(reverse("abcd") == "dcba");
        CHECK(reverse("ab") == "ba");
        CHECK(reverse("") == "");
    } else if (name == "task_vowels") {
        CHECK(countVowels("AEIOUaeiou") == 10);
        CHECK(countVowels("rhythm") == 0);
    } else if (name == "task_binary_search") {
        const std::vector<int> values{1, 3, 5, 7};
        CHECK(binarySearch(values, 1) == 0);
        CHECK(binarySearch(values, 7) == 3);
        CHECK(binarySearch(values, 4) == -1);
    } else if (name == "task_fib") {
        CHECK(fib(0) == 0);
        CHECK(fib(1) == 1);
        CHECK(fib(10) == 55);
    } else if (name == "task_average") {
        CHECK(std::fabs(average({1, 2}) - 1.5) < 1e-9);
        CHECK(std::fabs(average({2, 3, 4}) - 3.0) < 1e-9);
    } else if (name == "task_max") {
        CHECK(maxElement({1, 9, 3}) == 9);
        CHECK(maxElement({-5, -2, -9}) == -2);
    } else {
        std::printf("unknown task: %s\n", name.c_str());
        return 2;
    }
    return gFailures == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 2) {
        std::printf("usage: lab_test <task name>\n");
        return 2;
    }
    const int status = runTask(argv[1]);
    std::printf("%s %s\n", argv[1], status == 0 ? "PASS" : "FAIL");
    return status;
}
