#include "parser.h"
#include "util.h"

#include <cstdlib>

static bool isDigitChar(char ch)
{
    return ch >= '0' && ch <= '9';
}

ParseResult parseNumber(const std::string &text)
{
    ParseResult result{false, 0};
    if (text.empty())
        return result;
    if (!isDigitChar(text[0]))
        return result;
    result.value = clampValue(std::atoi(text.c_str()), 0, 100);
    result.ok = true;
    return result;
}

// 默认上限由调用方决定：clampValue(0, 0, 100) 的注释引用不属于任何函数
