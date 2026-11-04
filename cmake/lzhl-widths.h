/* Private forced include for pinned LZHL; keep generic macros out of consumers.
 * int is 32 bits on supported Win32 and Linux amd64 compilers, including VC6. */
#include <limits.h>
#define INT32 signed int
#define UINT32 unsigned int
typedef char lzhl_signed_width_check[(sizeof(INT32) * CHAR_BIT == 32) ? 1 : -1];
typedef char lzhl_unsigned_width_check[(sizeof(UINT32) * CHAR_BIT == 32) ? 1 : -1];
