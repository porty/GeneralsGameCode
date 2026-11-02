#pragma once

#include <limits.h>
#include <stddef.h>
#include "Common/Errors.h"

// Pool sizes use the engine's signed Int contract. Reject overflow before
// evaluating arithmetic; allocation failures consistently throw the engine code.
// Keep this boundary independent of platform allocation and global operator new.
namespace GameMemorySize
{
inline int fromSize(size_t size)
{
    if (size > static_cast<size_t>(INT_MAX))
        throw ERROR_OUT_OF_MEMORY;
    return static_cast<int>(size);
}
inline int productFromSize(size_t a, size_t b)
{
    if (b != 0 && a > static_cast<size_t>(INT_MAX) / b)
        throw ERROR_OUT_OF_MEMORY;
    return fromSize(a * b);
}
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
