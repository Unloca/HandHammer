#pragma once

#include <map>
#include <string>
#include <vector>

std::map<std::string, int> parseInventory(const std::vector<std::string> &lines);
std::string formatInventory(const std::map<std::string, int> &stock);
