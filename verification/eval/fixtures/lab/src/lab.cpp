#include "lab.h"

#include <algorithm>

int add(int a, int b)
{
    return a + b;
}

int clamp(int v, int lo, int hi)
{
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

bool isPalindrome(const std::string &s)
{
    for (size_t i = 0; i < s.size() / 2; ++i) {
        if (s[i] != s[s.size() - 1 - i])
            return false;
    }
    return true;
}

int gcd(int a, int b)
{
    while (b != 0) {
        int t = a % b;
        a = b;
        b = t;
    }
    return a;
}

std::string reverse(const std::string &s)
{
    std::string r = s;
    for (size_t i = 0; i < s.size() / 2; ++i)
        std::swap(r[i], r[s.size() - 1 - i]);
    return r;
}

int countVowels(const std::string &s)
{
    int n = 0;
    for (char c : s) {
        if (std::string("aeiouAEIOU").find(c) != std::string::npos)
            ++n;
    }
    return n;
}

int binarySearch(const std::vector<int> &values, int target)
{
    int lo = 0;
    int hi = int(values.size()) - 1;
    while (lo <= hi) {
        const int mid = lo + (hi - lo) / 2;
        if (values[mid] == target)
            return mid;
        if (values[mid] < target)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

long long fib(int n)
{
    if (n <= 0)
        return 0;
    long long a = 0;
    long long b = 1;
    for (int i = 1; i < n; ++i) {
        const long long t = a + b;
        a = b;
        b = t;
    }
    return b;
}

double average(const std::vector<int> &values)
{
    if (values.empty())
        return 0.0;
    double sum = 0.0;
    for (int v : values)
        sum += v;
    return sum / double(values.size());
}

int maxElement(const std::vector<int> &values)
{
    if (values.empty())
        return 0;
    int best = values.front();
    for (int v : values) {
        if (v > best)
            best = v;
    }
    return best;
}
