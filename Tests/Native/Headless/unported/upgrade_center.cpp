// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Common/Upgrade.h"

#include <cstdlib>

// GeneralsMD Common/System/Upgrade.cpp. Xfer::xferUpgradeMask translates masks
// to names through it when saving and loading; the CRC mode hashes the mask
// itself. Upgrade.cpp is not linked because UpgradeTemplate holds AudioEventRTS
// members and caches mapped images (audio and client closure).
UpgradeCenter *TheUpgradeCenter = nullptr;

UpgradeTemplate *UpgradeCenter::firstUpgradeTemplate()
{
	DEBUG_CRASH(("UpgradeCenter is not ported natively"));
	std::abort();
}

const UpgradeTemplate *UpgradeCenter::findUpgrade(const AsciiString&) const
{
	DEBUG_CRASH(("UpgradeCenter is not ported natively"));
	std::abort();
}
