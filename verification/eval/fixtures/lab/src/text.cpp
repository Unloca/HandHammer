#include "text.h"

#include "config.h"

#include <algorithm>
#include <cctype>

std::string trim(const std::string &s)
{
    size_t begin = 0;
    while (begin < s.size() && std::isspace(static_cast<unsigned char>(s[begin])))
        ++begin;
    size_t end = s.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(s[end - 1])))
        --end;
    return s.substr(begin, end - begin);
}

std::vector<std::string> split(const std::string &s, char delimiter)
{
    std::vector<std::string> parts;
    std::string current;
    for (char c : s) {
        if (c == delimiter) {
            parts.push_back(current);
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    parts.push_back(current);
    return parts;
}

std::string join(const std::vector<std::string> &parts, const std::string &separator)
{
    std::string result;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i > 0)
            result += separator;
        result += parts[i];
    }
    return result;
}

std::vector<std::string> splitFields(const std::string &line)
{
    return split(line, config::kFieldSeparator);
}

std::string normalizeName(const std::string &name)
{
    std::string result = trim(name);
    for (char &c : result)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    std::replace(result.begin(), result.end(), ' ', '-');
    return result;
}

std::string legacyNormalizeName(const std::string &name)
{
    std::string result;
    bool previousSpace = false;
    for (char c : name) {
        if (std::isspace(static_cast<unsigned char>(c))) {
            if (!previousSpace && !result.empty())
                result.push_back('-');
            previousSpace = true;
        } else {
            result.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            previousSpace = false;
        }
    }
    return result;
}
