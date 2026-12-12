#include "contacts.h"

#include "config.h"
#include "text.h"

#include <cctype>

namespace {

bool isDigit(char c)
{
    return std::isdigit(static_cast<unsigned char>(c)) != 0;
}

} // namespace

std::string canonicalPhone(const std::string &raw)
{
    std::string digits;
    for (char c : raw) {
        if (isDigit(c))
            digits.push_back(c);
        else if (c == '+' && digits.empty())
            digits.push_back('+');
    }
    if (!digits.empty() && digits.front() == '+')
        digits.erase(digits.begin());
    return digits;
}

bool isValidContact(const Contact &contact)
{
    return !contact.name.empty() && canonicalPhone(contact.phone).size() >= 7;
}

Contact parseContact(const std::string &line)
{
    const std::vector<std::string> fields = split(line, config::kContactSeparator);
    if (fields.size() != 2)
        return Contact{};
    Contact contact;
    contact.name = trim(fields[0]);
    contact.phone = canonicalPhone(fields[1]);
    if (!isValidContact(contact))
        return Contact{};
    return contact;
}

std::string formatContact(const Contact &contact)
{
    return contact.name + " <" + canonicalPhone(contact.phone) + ">";
}

std::vector<Contact> loadContacts(const std::vector<std::string> &lines)
{
    std::vector<Contact> contacts;
    for (const std::string &line : lines) {
        const Contact contact = parseContact(line);
        if (!contact.name.empty())
            contacts.push_back(contact);
    }
    return contacts;
}
