#include "util.h"

int clampValue(int value, int low, int high)
{
    if (value < low)
        return low;
    if (value > high)
        return high;
    return value;
}

int square(int value)
{
    return value * value;
}
