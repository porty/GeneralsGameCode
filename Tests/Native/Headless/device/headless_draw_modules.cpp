// The headless device layer's module factory (W3DModuleFactory's role): the
// engine's modules plus a null draw module under every W3D draw module name, so
// object definitions written for the W3D device (retail INI) load and their
// drawables get a draw module that draws nothing. The module data accepts any
// field: the W3D draw modules' fields (and the ConditionState,
// DefaultConditionState and TransitionState blocks, up to their End) are read
// and ignored, except for the name keys W3DModelDrawModuleData's parsers create.
// Name key IDs are handed out in creation order, and TheScienceStore and
// TheUpgradeCenter (initialized after the objects) use them as ScienceType values
// and upgrade keys, which replays and network messages carry; so the null modules
// of the W3DModelDraw family create the same keys in the same order: the
// lowercase TransitionState names, and in a state block the Turret, TurretPitch,
// AltTurret and AltTurretPitch bone names (unless empty or None), TransitionKey
// and WaitForStateToFinishIfPossible (W3DModelDraw.cpp parseConditionState,
// parseBoneNameKey, parseLowercaseNameKey). W3DScienceModelDraw's
// RequiredScience is parsed as W3DScienceModelDrawModuleData parses it
// (INI::parseScience, which looks the science's name key up and would create
// it for an unknown name), at its place among the module's fields.
// The keys are checked by their count against the retail clients (the next
// name key ID at the retail INI CRC checkpoint), not by their order.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Headless/device/headless_game_engine.h"

#include "Common/DrawModule.h"
#include "Common/INI.h"
#include "Common/ModuleFactory.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Science.h"
#include "Common/Xfer.h"

namespace headless {

namespace {

// W3DModuleFactory::init's draw modules (Zero Hour).
const char *const kW3DDrawModuleNames[] = {
	"W3DDefaultDraw", "W3DDebrisDraw", "W3DModelDraw", "W3DLaserDraw", "W3DOverlordTankDraw",
	"W3DOverlordTruckDraw", "W3DOverlordAircraftDraw", "W3DProjectileStreamDraw", "W3DPoliceCarDraw",
	"W3DRopeDraw", "W3DScienceModelDraw", "W3DSupplyDraw", "W3DDependencyModelDraw", "W3DTankDraw",
	"W3DTruckDraw", "W3DTracerDraw", "W3DTankTruckDraw", "W3DTreeDraw", "W3DPropDraw",
};
const int kW3DDrawModuleCount = int(sizeof(kW3DDrawModuleNames) / sizeof(kW3DDrawModuleNames[0]));

// The modules whose data is a W3DModelDrawModuleData (or derives from it).
Bool isModelDrawFamily(const char *name)
{
	static const char *const kFamily[] = {
		"W3DModelDraw", "W3DOverlordTankDraw", "W3DOverlordTruckDraw", "W3DOverlordAircraftDraw",
		"W3DPoliceCarDraw", "W3DScienceModelDraw", "W3DSupplyDraw", "W3DDependencyModelDraw", "W3DTankDraw",
		"W3DTruckDraw", "W3DTankTruckDraw",
	};
	for (const char *family : kFamily)
		if (strcmp(name, family) == 0)
			return TRUE;
	return FALSE;
}

// W3DModelDraw's fields that open a block closed by End.
Bool opensBlock(const char *field)
{
	return stricmp(field, "ConditionState") == 0 || stricmp(field, "DefaultConditionState") == 0
		|| stricmp(field, "TransitionState") == 0;
}

void parseAnyField(INI *ini, void *instance, void *store, const void *userData);

// Every field (the null-token entry gets the field name as its user data).
const FieldParse kAnyField[] = {
	{ nullptr, parseAnyField, nullptr, 0 },
};

void parseAnyField(INI *ini, void *instance, void *store, const void *userData)
{
	const char *field = static_cast<const char *>(userData);
	if (field != nullptr && opensBlock(field))
		ini->initFromINI(instance, kAnyField); // up to the block's End
	// Any other field's tokens are left on its line, which the reader drops.
}

// A W3DModelDraw state block's fields: the name keys its parsers create.
void parseStateField(INI *ini, void *instance, void *store, const void *userData)
{
	const char *field = static_cast<const char *>(userData);
	if (field == nullptr)
		return;
	const Bool bone = stricmp(field, "Turret") == 0 || stricmp(field, "TurretPitch") == 0
		|| stricmp(field, "AltTurret") == 0 || stricmp(field, "AltTurretPitch") == 0;
	const Bool key = stricmp(field, "TransitionKey") == 0 || stricmp(field, "WaitForStateToFinishIfPossible") == 0;
	if (!bone && !key)
		return;
	AsciiString name = ini->getNextToken();
	name.toLower();
	if (key || !(name.isEmpty() || name.isNone()))
		NAMEKEY(name.str());
}

const FieldParse kStateField[] = {
	{ nullptr, parseStateField, nullptr, 0 },
};

// A W3DModelDraw family module's fields.
void parseModelDrawField(INI *ini, void *instance, void *store, const void *userData)
{
	const char *field = static_cast<const char *>(userData);
	if (field == nullptr || !opensBlock(field))
		return;
	if (stricmp(field, "TransitionState") == 0)
	{
		AsciiString first = ini->getNextToken();
		AsciiString second = ini->getNextToken();
		first.toLower();
		second.toLower();
		NAMEKEY(first);
		NAMEKEY(second);
	}
	ini->initFromINI(instance, kStateField); // up to the block's End
}

const FieldParse kModelDrawField[] = {
	{ nullptr, parseModelDrawField, nullptr, 0 },
};

class NullDrawModuleData;

class NullDrawModuleData : public ModuleData
{
public:
	Int m_nameIndex = 0;
	ScienceType m_requiredScience = SCIENCE_INVALID;	///< W3DScienceModelDraw's RequiredScience
	static void buildFieldParse(MultiIniFieldParse &p)
	{
		ModuleData::buildFieldParse(p);
		p.add(kAnyField);
	}
	static void buildModelDrawFieldParse(MultiIniFieldParse &p)
	{
		ModuleData::buildFieldParse(p);
		p.add(kModelDrawField);
	}
	// W3DScienceModelDrawModuleData::buildFieldParse: W3DModelDraw's fields and RequiredScience.
	static void buildScienceModelDrawFieldParse(MultiIniFieldParse &p);
};

const FieldParse kScienceModelDrawField[] = {
	{ "RequiredScience", INI::parseScience, nullptr, offsetof(NullDrawModuleData, m_requiredScience) },
	{ nullptr, nullptr, nullptr, 0 },
};

void NullDrawModuleData::buildScienceModelDrawFieldParse(MultiIniFieldParse &p)
{
	ModuleData::buildFieldParse(p);
	p.add(kScienceModelDrawField);
	p.add(kModelDrawField);
}

// The field parse of a module's data.
BuildMultiIniFieldProc fieldParseFor(const char *name)
{
	if (strcmp(name, "W3DScienceModelDraw") == 0)
		return NullDrawModuleData::buildScienceModelDrawFieldParse;
	return isModelDrawFamily(name) ? NullDrawModuleData::buildModelDrawFieldParse : NullDrawModuleData::buildFieldParse;
}

// A draw module that draws nothing; its name key is the W3D module's name.
class NullDraw : public DrawModule
{
	// The W3D draw modules' pool sizes (GameMemoryInitPools) apply; W3DModelDraw's
	// pool name is free natively, as the W3D class is not linked.
	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( NullDraw, "W3DModelDraw" )

public:
	NullDraw( Thing *thing, const ModuleData *moduleData ) : DrawModule( thing, moduleData ) {}

	template <int N>
	static Module *createInstance( Thing *thing, const ModuleData *moduleData )
	{
		return newInstance( NullDraw )( thing, moduleData );
	}
	template <int N>
	static ModuleData *newData( INI *ini )
	{
		NullDrawModuleData *data = MSGNEW( "AllModuleData" ) NullDrawModuleData;
		data->m_nameIndex = N;
		if (ini)
			ini->initFromINIMultiProc(data, fieldParseFor(kW3DDrawModuleNames[N]));
		return data;
	}

	virtual NameKeyType getModuleNameKey() const override
	{
		const NullDrawModuleData *data = static_cast<const NullDrawModuleData *>(getModuleData());
		return NAMEKEY(kW3DDrawModuleNames[data->m_nameIndex]);
	}

	virtual void doDrawModule(const Matrix3D* transformMtx) override {}
	virtual void setShadowsEnabled(Bool enable) override {}
	virtual void releaseShadows() override {}
	virtual void allocateShadows() override {}
	virtual void setFullyObscuredByShroud(Bool fullyObscured) override {}
	virtual void reactToTransformChange(const Matrix3D* oldMtx, const Coord3D* oldPos, Real oldAngle) override {}
	virtual void reactToGeometryChange() override {}

protected:
	virtual void crc( Xfer *xfer ) override { DrawModule::crc( xfer ); }
	// As the W3D draw modules: a version, then the base module.
	virtual void xfer( Xfer *xfer ) override
	{
		XferVersion currentVersion = 1;
		XferVersion version = currentVersion;
		xfer->xferVersion( &version, currentVersion );
		DrawModule::xfer( xfer );
	}
	virtual void loadPostProcess() override { DrawModule::loadPostProcess(); }
};

NullDraw::~NullDraw()
{
}

// W3DModuleFactory::init registers every name, except that a retail compatible
// Generals build leaves out the Zero Hour additions (the module names are name
// keys, so registering them would shift every later name key ID).
Bool isRegisteredByW3D(const char *name)
{
#if RTS_GENERALS && RETAIL_COMPATIBLE_CRC
	static const char *const kZeroHourOnly[] = {
		"W3DOverlordTruckDraw", "W3DOverlordAircraftDraw", "W3DTreeDraw", "W3DPropDraw",
	};
	for (const char *zeroHour : kZeroHourOnly)
		if (strcmp(name, zeroHour) == 0)
			return FALSE;
#endif
	return TRUE;
}

template <int N>
void addNullDraws(ModuleFactory *factory, void (ModuleFactory::*add)(NewModuleProc, NewModuleDataProc, ModuleType, const AsciiString&, Int))
{
	if (isRegisteredByW3D(kW3DDrawModuleNames[N]))
		(factory->*add)(&NullDraw::createInstance<N>, &NullDraw::newData<N>, DrawModule::getModuleType(),
			AsciiString(kW3DDrawModuleNames[N]), DrawModule::getInterfaceMask());
	if constexpr (N + 1 < kW3DDrawModuleCount)
		addNullDraws<N + 1>(factory, add);
}

} // namespace

void ModuleFactory::init()
{
	::ModuleFactory::init();
	addNullDraws<0>(this, &ModuleFactory::addModuleInternal);
}

} // namespace headless
