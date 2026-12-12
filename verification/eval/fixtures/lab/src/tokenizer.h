#pragma once

#include <string>
#include <vector>

struct Token
{
    bool isNumber = false;
    int value = 0;
    char op = '\0';
};

std::vector<Token> tokenize(const std::string &expression);
