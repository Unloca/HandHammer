#include "parser.h"
#include "util.h"

#include <iostream>

int main()
{
    ParseResult parsed = parseNumber("42");
    int squared = square(parsed.value);
    int doubled = squared + 1;
    std::cout << doubled << std::endl;
    return 0;
}
