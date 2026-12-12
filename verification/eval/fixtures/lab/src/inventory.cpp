#include "inventory.h"

#include "config.h"
#include "text.h"

#include <string>

std::map<std::string, int> parseInventory(const std::vector<std::string> &lines)
{
    std::map<std::string, int> stock;
    for (const std::string &line : lines) {
        const std::vector<std::string> fields = split(line, config::kFieldSeparator);
        if (fields.size() != 2)
            continue;
        const std::string name = trim(fields[0]);
        int quantity = 0;
        try {
            quantity = std::stoi(trim(fields[1]));
        } catch (...) {
            continue;
        }
        if (name.empty())
            continue;
        stock[name] += quantity;
    }
    return stock;
}

std::string formatInventory(const std::map<std::string, int> &stock)
{
    std::vector<std::string> parts;
    parts.reserve(stock.size());
    for (const auto &entry : stock)
        parts.push_back(entry.first + "=" + std::to_string(entry.second));
    return join(parts, ";");
}
