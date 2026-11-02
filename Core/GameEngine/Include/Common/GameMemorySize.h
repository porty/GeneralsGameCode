#pragma once

#include <limits.h>
#include "Common/Errors.h"

// Pool sizes use the engine's signed Int contract. Reject overflow before
// evaluating arithmetic; allocation failures consistently throw the engine code.
// Keep this boundary independent of platform allocation and global operator new.
namespace GameMemorySize
{
inline int add(int a, int b)
{
    if (a < 0 || b < 0 || a > INT_MAX - b)
        throw ERROR_OUT_OF_MEMORY;
    return a + b;
}
inline int multiply(int a, int b)
{
    if (a <= 0 || b <= 0 || a > INT_MAX / b)
        throw ERROR_OUT_OF_MEMORY;
    return a * b;
}
inline int roundUp(int size, int alignment)
{
    if (size < 0 || alignment <= 0 || (alignment & (alignment - 1)))
        throw ERROR_OUT_OF_MEMORY;
    return add(size, alignment - 1) & ~(alignment - 1);
}
}
