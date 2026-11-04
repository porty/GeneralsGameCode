#pragma once

// Windows compilers retain their native calling convention, including x86 ABI.
#if !defined(_WIN32) && !defined(__fastcall)
#if defined(__i386__) && (defined(__GNUC__) || defined(__clang__))
#define __fastcall __attribute__((fastcall))
#else
#define __fastcall
#endif
#endif
