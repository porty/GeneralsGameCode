// rtsNativeXferGuardMode (NativeSaveState.cpp): a guard mode in a save's native
// block. A guard command's mode is whatever argument it came with
// (GameLogic::onDoGuardPosition), and the game plays a value that is no guard
// mode as a normal guard: saving writes it as one (batch 47b: it threw, so every
// later save failed) and leaves the game's value alone. A loaded value that is
// no guard mode is refused, and the game's value is not touched. Both games;
// the whole save and load with such a guard: sc-*-badmode-* in
// Data/saveload_scenarios.txt.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"
#include "Common/GameCommon.h"
#include "Common/XferLoad.h"
#include "Common/XferSave.h"

#include <cstdio>
#include <cstring>

extern void rtsNativeXferGuardMode(Xfer *xfer, GuardMode *mode);

namespace
{
int s_failures = 0;

// The real savers with one Int in place of a file.
struct SaveInt : public XferSave
{
	Int m_value = -1;
	Int m_count = 0;
protected:
	virtual void xferImplementation(void *data, Int size) override
	{
		if (size == (Int)sizeof(m_value))
			std::memcpy(&m_value, data, sizeof(m_value));
		++m_count;
	}
};
struct LoadInt : public XferLoad
{
	Int m_value;
	explicit LoadInt(Int value) : m_value(value) {}
protected:
	virtual void xferImplementation(void *data, Int size) override
	{
		if (size == (Int)sizeof(m_value))
			std::memcpy(data, &m_value, sizeof(m_value));
	}
};

void check(bool ok, const char *what, Int value)
{
	std::printf("%s: %s (%d)\n", ok ? "ok" : "FAIL", what, (int)value);
	if (!ok)
		++s_failures;
}

bool isMode(Int value) { return value == GUARDMODE_NORMAL || value == GUARDMODE_GUARD_WITHOUT_PURSUIT || value == GUARDMODE_GUARD_FLYING_UNITS_ONLY; }
}

int main()
{
	const Int values[] = {0, 1, 2, 3, 7, -1, 0x7fffffff, (Int)0x80000000u};
	for (Int value : values)
	{
		GuardMode mode = (GuardMode)value;
		SaveInt save;
		bool thrown = false;
		try { rtsNativeXferGuardMode(&save, &mode); } catch (...) { thrown = true; }
		check(!thrown && save.m_count == 1, "saving a mode writes one integer", value);
		check(save.m_value == (isMode(value) ? value : (Int)GUARDMODE_NORMAL), "the saved mode: itself, or normal when it is no guard mode", value);
		check((Int)mode == value, "saving leaves the game's mode alone", value);

		mode = GUARDMODE_GUARD_WITHOUT_PURSUIT;
		LoadInt load(value);
		thrown = false;
		try { rtsNativeXferGuardMode(&load, &mode); } catch (...) { thrown = true; }
		check(thrown == !isMode(value), "loading refuses a value that is no guard mode", value);
		check((Int)mode == (isMode(value) ? value : (Int)GUARDMODE_GUARD_WITHOUT_PURSUIT), "the loaded mode, or the old one when refused", value);
	}
	std::printf("%s\n", s_failures ? "FAILED" : "PASSED");
	return s_failures ? 1 : 0;
}
