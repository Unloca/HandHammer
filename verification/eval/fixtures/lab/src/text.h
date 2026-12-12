#pragma once

#include <string>
#include <vector>

std::string trim(const std::string &s);
std::vector<std::string> split(const std::string &s, char delimiter);
std::string join(const std::vector<std::string> &parts, const std::string &separator);
std::vector<std::string> splitFields(const std::string &line);
std::string normalizeName(const std::string &name);
std::string legacyNormalizeName(const std::string &name);
