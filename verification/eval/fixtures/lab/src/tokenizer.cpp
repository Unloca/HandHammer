#include "tokenizer.h"

#include <cctype>

std::vector<Token> tokenize(const std::string &expression)
{
    std::vector<Token> tokens;
    size_t i = 0;
    while (i < expression.size()) {
        const char c = expression[i];
        if (std::isspace(static_cast<unsigned char>(c))) {
            ++i;
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c))) {
            int value = 0;
            while (i < expression.size()
                   && std::isdigit(static_cast<unsigned char>(expression[i]))) {
                value = value * 10 + (expression[i] - '0');
                ++i;
            }
            Token token;
            token.isNumber = true;
            token.value = value;
            tokens.push_back(token);
            continue;
        }
        if (c == '+' || c == '-' || c == '*' || c == '/' || c == '(' || c == ')') {
            Token token;
            token.op = c;
            tokens.push_back(token);
        }
        ++i;
    }
    return tokens;
}
