// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "GameClient/Image.h"

#include <cstdlib>

// Core GameClient/System/Image.cpp (the client's mapped images; GameClient::init
// creates the collection). UpgradeCenter caches button images only when the
// collection exists, and player templates look images up on request.
ImageCollection *TheMappedImageCollection = nullptr;

const Image *ImageCollection::findImageByName(const AsciiString &) const
{
	DEBUG_CRASH(("ImageCollection is not ported natively"));
	std::abort();
}
