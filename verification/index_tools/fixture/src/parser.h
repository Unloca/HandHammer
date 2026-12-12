#ifndef FIXTURE_PARSER_H
#define FIXTURE_PARSER_H

#include <string>

struct ParseResult
{
    bool ok;
    int value;
};

ParseResult parseNumber(const std::string &text);

#endif
