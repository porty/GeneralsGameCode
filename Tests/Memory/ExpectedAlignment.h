// Alignment the allocator tests require of every pointer the engine allocator
// returns. Derived here from the compiler, independently of GameMemory.cpp's
// MEM_BOUND_ALIGNMENT, so a too-weak production constant fails the tests: the
// compiler assumes ::operator new returns __STDCPP_DEFAULT_NEW_ALIGNMENT__
// (16 on arm64 macOS, where alignof(std::max_align_t) is only 8).
#pragma once
#include <cstddef>
#include <cstdint>

constexpr std::size_t expectedAllocatorAlignment()
{
#if defined(EXPECTED_ALLOCATOR_ALIGNMENT)
	// Set by hand to check a stricter build, e.g. 32 with -mavx2.
	return EXPECTED_ALLOCATOR_ALIGNMENT;
#elif defined(__STDCPP_DEFAULT_NEW_ALIGNMENT__)
	return __STDCPP_DEFAULT_NEW_ALIGNMENT__ > alignof(std::max_align_t)
		? __STDCPP_DEFAULT_NEW_ALIGNMENT__ : alignof(std::max_align_t);
#else
	return alignof(std::max_align_t);
#endif
}

inline bool isAllocatorAligned(const void* p)
{
	return reinterpret_cast<std::uintptr_t>(p) % expectedAllocatorAlignment() == 0;
}
