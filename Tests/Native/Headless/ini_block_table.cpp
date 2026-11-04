// The INI block types the native headless slice can parse. The engine's table is
// INIBlockTable.cpp, which names a parser in nearly every subsystem; this one has
// the same lookup over the subset whose owners are ported. A block type missing
// here is reported as "Unknown block" by INI::load, as an unknown type is in the
// engine. Add an entry, in the engine table's order, when its owner is ported.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Common/INI.h"

namespace {

struct BlockParse
{
	const char *token;
	INIBlockParse parse;
};

const BlockParse theNativeTypeTable[] =
{
	{ "GameData",                       INI::parseGameDataDefinition },
};

} // namespace

INIBlockParse findINIBlockParse(const char* token)
{
	for (size_t i = 0; i < ARRAY_SIZE(theNativeTypeTable); ++i)
	{
		if (strcmp(theNativeTypeTable[i].token, token) == 0)
		{
			return theNativeTypeTable[i].parse;
		}
	}

	return nullptr;
}
