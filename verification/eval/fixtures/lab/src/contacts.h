#pragma once

#include <string>
#include <vector>

struct Contact
{
    std::string name;
    std::string phone;
};

std::string canonicalPhone(const std::string &raw);
bool isValidContact(const Contact &contact);
Contact parseContact(const std::string &line);
std::string formatContact(const Contact &contact);
std::vector<Contact> loadContacts(const std::vector<std::string> &lines);
