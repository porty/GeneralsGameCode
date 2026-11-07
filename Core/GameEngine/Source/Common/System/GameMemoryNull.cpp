/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 TheSuperHackers
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#ifdef _WIN32
#include "PreRTS.h"
#else
#include "Precompiled/PreRTSPortable.h"
#endif

#ifdef DISABLE_GAMEMEMORY

#include <stdlib.h>

#include "Common/GameMemory.h"

static Bool theMainInitFlag = false;

// ----------------------------------------------------------------------------
// PUBLIC DATA
// ----------------------------------------------------------------------------

MemoryPoolFactory *TheMemoryPoolFactory = nullptr;
DynamicMemoryAllocator *TheDynamicMemoryAllocator = nullptr;

//-----------------------------------------------------------------------------
// METHODS for DynamicMemoryAllocator
//-----------------------------------------------------------------------------

/**
	allocate a chunk-o-bytes from this DMA and return it, but don't bother zeroing
	out the block. if unable to allocate, throw ERROR_OUT_OF_MEMORY. this
	function will never return null.

  added code to make sure we're on a DWord boundary, throw exception if not
*/
void *DynamicMemoryAllocator::allocateBytesDoNotZeroImplementation(Int numBytes)
{
	void *p = malloc(numBytes);
	if (p == nullptr)
		throw ERROR_OUT_OF_MEMORY;
	return p;
}

/**
	allocate a chunk-o-bytes from this DMA and return it, and zero out the contents first.
	if unable to allocate, throw ERROR_OUT_OF_MEMORY.
	this function will never return null.
*/
void *DynamicMemoryAllocator::allocateBytesImplementation(Int numBytes)
{
	void* p = allocateBytesDoNotZeroImplementation(numBytes);	// throws on failure
	memset(p, 0, numBytes);
	return p;
}

/**
	free a chunk-o-bytes allocated by this dma. it's ok to pass null.
*/
void DynamicMemoryAllocator::freeBytes(void* pBlockPtr) noexcept
{
	free(pBlockPtr);
}

Int DynamicMemoryAllocator::getActualAllocationSize(Int numBytes)
{
	return numBytes;
}

#ifdef MEMORYPOOL_DEBUG
void DynamicMemoryAllocator::debugIgnoreLeaksForThisBlock(void* pBlockPtr)
{
}
#endif

//-----------------------------------------------------------------------------
// METHODS for MemoryPoolFactory
//-----------------------------------------------------------------------------

void MemoryPoolFactory::memoryPoolUsageReport( const char* filename, FILE *appendToFileInstead )
{
}

#ifdef MEMORYPOOL_DEBUG
void MemoryPoolFactory::debugMemoryReport(Int flags, Int startCheckpoint, Int endCheckpoint, FILE *fp )
{
}
void MemoryPoolFactory::debugSetInitFillerIndex(Int index)
{
}
#endif

//-----------------------------------------------------------------------------
// GLOBAL FUNCTIONS
//-----------------------------------------------------------------------------

/**
	Initialize the memory manager, and create TheMemoryPoolFactory and TheDynamicMemoryAllocator.
*/
#ifndef _WIN32
// The allocator shutdownMemoryManager left in place natively (see there).
static DynamicMemoryAllocator *theRetainedDynamicMemoryAllocator = nullptr;
#endif

void initMemoryManager()
{
#ifndef _WIN32
	if (TheMemoryPoolFactory == nullptr && TheDynamicMemoryAllocator == theRetainedDynamicMemoryAllocator)
	{
		TheMemoryPoolFactory = new (malloc(sizeof(MemoryPoolFactory))) MemoryPoolFactory;
		if (TheDynamicMemoryAllocator == nullptr)
			TheDynamicMemoryAllocator = new (malloc(sizeof(DynamicMemoryAllocator))) DynamicMemoryAllocator;
#else
	if (TheMemoryPoolFactory == nullptr && TheDynamicMemoryAllocator == nullptr)
	{
		TheMemoryPoolFactory = new (malloc(sizeof(MemoryPoolFactory))) MemoryPoolFactory;
		TheDynamicMemoryAllocator = new (malloc(sizeof(DynamicMemoryAllocator))) DynamicMemoryAllocator;
#endif

		GAME_DEBUG_INIT(DEBUG_FLAGS_DEFAULT);
		DEBUG_LOG(("*** Initialized the Null Memory Manager"));
	}
	else
	{
			DEBUG_CRASH(("Null Memory Manager is already initialized"));
	}

	theMainInitFlag = true;
}

//-----------------------------------------------------------------------------
Bool isMemoryManagerOfficiallyInited()
{
	return theMainInitFlag;
}

//-----------------------------------------------------------------------------
/**
	shutdown the memory manager and discard all memory. Note: if preMainInitMemoryManager()
	was called prior to initMemoryManager(), this call will do nothing.
*/
void shutdownMemoryManager()
{
#ifndef _WIN32
	// Natively the allocator stays: function-local statics (the many "static
	// AudioEventRTS sound(...)" in the game) are destroyed at exit, after this,
	// and free their strings through TheDynamicMemoryAllocator. The game allocator
	// keeps working then (it is initialized before main and skips its shutdown);
	// this one is only malloc and free. Windows DISABLE_GAMEMEMORY builds still
	// delete it here and would crash in those destructors the same way.
	theRetainedDynamicMemoryAllocator = TheDynamicMemoryAllocator;
#else
	if (TheDynamicMemoryAllocator != nullptr)
	{
		TheDynamicMemoryAllocator->~DynamicMemoryAllocator();
		free((void *)TheDynamicMemoryAllocator);
		TheDynamicMemoryAllocator = nullptr;
	}
#endif

	if (TheMemoryPoolFactory != nullptr)
	{
		TheMemoryPoolFactory->~MemoryPoolFactory();
		free((void *)TheMemoryPoolFactory);
		TheMemoryPoolFactory = nullptr;
	}

	theMainInitFlag = false;

	DEBUG_SHUTDOWN();
}


#ifndef DISABLE_GAMEMEMORY_NEW_OPERATORS

void * __cdecl operator new(size_t size)
{
	void *p = malloc(size);
	if (p == nullptr)
		throw ERROR_OUT_OF_MEMORY;
	memset(p, 0, size);
	return p;
}

void __cdecl operator delete(void *p)
{
	free(p);
}

void __cdecl operator delete(void *p, size_t)
{
	free(p);
}

void * __cdecl operator new[](size_t size)
{
	void *p = malloc(size);
	if (p == nullptr)
		throw ERROR_OUT_OF_MEMORY;
	memset(p, 0, size);
	return p;
}

void __cdecl operator delete[](void *p)
{
	free(p);
}

void __cdecl operator delete[](void *p, size_t)
{
	free(p);
}

// additional overloads to account for VC/MFC funky versions
void* __cdecl operator new(size_t size, const char *, int)
{
	void *p = malloc(size);
	if (p == nullptr)
		throw ERROR_OUT_OF_MEMORY;
	memset(p, 0, size);
	return p;
}

void __cdecl operator delete(void *p, const char *, int)
{
	free(p);
}

void* __cdecl operator new[](size_t size, const char *, int)
{
	void *p = malloc(size);
	if (p == nullptr)
		throw ERROR_OUT_OF_MEMORY;
	memset(p, 0, size);
	return p;
}

void __cdecl operator delete[](void *p, const char *, int)
{
	free(p);
}

#endif // DISABLE_GAMEMEMORY_NEW_OPERATORS

#endif // DISABLE_GAMEMEMORY
