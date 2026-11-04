#include "Utility/compiler_compat.h"
#include "Utility/string_compat.h"
extern "C" char *_strlwr(char *);
static void __fastcall f(int) {}
int main() { char s[]="AbC"; f(1); return _strlwr(s)[0]!='a'; }
