#include "reporting.h"

#include "contacts.h"

#include <string>

std::string buildContactReport(const std::vector<std::string> &lines)
{
    const std::vector<Contact> contacts = loadContacts(lines);
    std::string report;
    for (const Contact &contact : contacts) {
        if (!report.empty())
            report += "\n";
        report += contact.name + " <" + canonicalPhone(contact.phone) + ">";
    }
    return report;
}
