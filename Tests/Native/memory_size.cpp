#define CPP_11(code)
#include "Common/GameMemorySize.h"
#include <cassert>
int main()
{
    assert(GameMemorySize::roundUp(17, 16) == 32);
    assert(GameMemorySize::add(INT_MAX - 1, 1) == INT_MAX);
    assert(GameMemorySize::multiply(37, 19) == 703);
    int failures = 0;
    try { GameMemorySize::roundUp(INT_MAX, 4); } catch (ErrorCode e) { failures += e == ERROR_OUT_OF_MEMORY; }
    try { GameMemorySize::add(INT_MAX, 1); } catch (ErrorCode e) { failures += e == ERROR_OUT_OF_MEMORY; }
    try { GameMemorySize::multiply(INT_MAX, 2); } catch (ErrorCode e) { failures += e == ERROR_OUT_OF_MEMORY; }
    try { GameMemorySize::multiply(1, -1); } catch (ErrorCode e) { failures += e == ERROR_OUT_OF_MEMORY; }
    assert(failures == 4);
}
