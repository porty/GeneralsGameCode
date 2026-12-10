// The headless device layer's module factory (W3DModuleFactory's role): the
// engine's modules plus a module under every W3D draw module name, so object
// definitions written for the W3D device (retail INI) load. The W3DModelDraw
// family gets the headless W3DModelDraw (HeadlessModelDraw.cpp), which
// parses its INI as W3DModelDraw does (and so creates the same name keys in
// the same order) and answers logic's bone queries from the .w3d models; the
// other W3D draw modules draw nothing and read their fields without keeping
// them, except W3DLaserDraw's OuterBeamWidth, which LaserUpdate reads
// (getLaserTemplateWidth). Name key IDs are handed out in creation order, and
// TheScienceStore and TheUpgradeCenter (initialized after the objects) use them
// as ScienceType values and upgrade keys, which replays and network messages
// carry. The keys are checked by their count against the retail clients (the
// next name key ID at the retail INI CRC checkpoint), not by their order.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "HeadlessDevice/HeadlessGameEngine.h"
#include "HeadlessDevice/HeadlessModelDraw.h"

#include "Common/DrawModule.h"
#include "Common/INI.h"
#include "Common/ModuleFactory.h"
#include "Common/NameKeyGenerator.h"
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


class NullDrawModuleData : public ModuleData
{
public:
	Int m_nameIndex = 0;
	Real m_outerBeamWidth = 1.0f;	///< W3DLaserDraw's OuterBeamWidth (W3DLaserDrawModuleData's default)
	static void buildFieldParse(MultiIniFieldParse &p)
	{
		ModuleData::buildFieldParse(p);
		p.add(kAnyField);
	}
	// W3DLaserDrawModuleData's OuterBeamWidth (its other fields are read and dropped).
	static void buildLaserFieldParse(MultiIniFieldParse &p);
};

const FieldParse kLaserField[] = {
	{ "OuterBeamWidth", INI::parseReal, nullptr, offsetof(NullDrawModuleData, m_outerBeamWidth) },
	{ nullptr, nullptr, nullptr, 0 },
};

void NullDrawModuleData::buildLaserFieldParse(MultiIniFieldParse &p)
{
	ModuleData::buildFieldParse(p);
	p.add(kLaserField);
	p.add(kAnyField);
}

Bool isLaserDraw(const char *name)
{
	return strcmp(name, "W3DLaserDraw") == 0;
}

// The field parse of a module's data.
BuildMultiIniFieldProc fieldParseFor(const char *name)
{
	return isLaserDraw(name) ? NullDrawModuleData::buildLaserFieldParse : NullDrawModuleData::buildFieldParse;
}

Bool isDebrisDraw(const char *name)
{
	return strcmp(name, "W3DDebrisDraw") == 0;
}

// A draw module that draws nothing; its name key is the W3D module's name. As
// W3DLaserDraw it answers LaserUpdate's getLaserTemplateWidth. As
// W3DDebrisDraw it is a DebrisDrawInterface, as W3DDebrisDraw is: an object
// creation list's CreateDebris with an AnimationSet picks the animation with
// the logic's random generator only when the debris' draw module is one
// (GenericObjectCreationNugget::doStuffToObj), so without it the headless
// engine drew one random number fewer than the W3D engine per such debris
// (a terrorist thrown off a combat bike: batch 40). The model and the
// animations are only kept by a renderer; here they are dropped.
class NullDraw : public DrawModule, public LaserDrawInterface, public DebrisDrawInterface
{
	// The W3D draw modules' pool sizes (GameMemoryInitPools) apply; W3DDefaultDraw's
	// pool name is free natively, as the W3D class is not linked (W3DModelDraw's
	// is the headless W3DModelDraw's).
	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( NullDraw, "W3DDefaultDraw" )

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

	virtual DebrisDrawInterface* getDebrisDrawInterface() override { return isDebris() ? this : nullptr; }
	virtual const DebrisDrawInterface* getDebrisDrawInterface() const override { return isDebris() ? this : nullptr; }
	// Kept only for the save (W3DDebrisDraw's layout).
	virtual void setModelName(AsciiString name, Color color, ShadowType t) override { m_modelName = name; m_modelColor = color; }
	virtual void setAnimNames(AsciiString initial, AsciiString flying, AsciiString finalAnim, const FXList* finalFX) override
	{
		m_animInitial = initial;
		m_animFlying = flying;
		m_animFinal = finalAnim;
	}

	virtual LaserDrawInterface* getLaserDrawInterface() override { return isLaser() ? this : nullptr; }
	virtual const LaserDrawInterface* getLaserDrawInterface() const override { return isLaser() ? this : nullptr; }
	// W3DLaserDraw::getLaserTemplateWidth.
	virtual Real getLaserTemplateWidth() const override
	{
		return static_cast<const NullDrawModuleData *>(getModuleData())->m_outerBeamWidth * 0.5f;
	}

protected:
	Bool isLaser() const
	{
		return isLaserDraw(kW3DDrawModuleNames[static_cast<const NullDrawModuleData *>(getModuleData())->m_nameIndex]);
	}
	Bool isDebris() const
	{
		return isDebrisDraw(kW3DDrawModuleNames[static_cast<const NullDrawModuleData *>(getModuleData())->m_nameIndex]);
	}
	virtual void crc( Xfer *xfer ) override { DrawModule::crc( xfer ); }
	Bool isRope() const
	{
		return strcmp(kW3DDrawModuleNames[static_cast<const NullDrawModuleData *>(getModuleData())->m_nameIndex], "W3DRopeDraw") == 0;
	}
	// The W3D module's layout (batch 46: a Windows build and the native client
	// load a headless save, and the reverse): a version, the base module, then
	// W3DDebrisDraw's model, color and animations (as the logic set them) with
	// its animation state (the first, as a new debris has), or W3DRopeDraw's
	// rope (none headless: written zero, read and dropped); the other W3D draw
	// modules have no fields of their own.
	virtual void xfer( Xfer *xfer ) override
	{
		XferVersion currentVersion = 1;
		XferVersion version = currentVersion;
		xfer->xferVersion( &version, currentVersion );
		DrawModule::xfer( xfer );
		if( isDebris() )
		{
			xfer->xferAsciiString( &m_modelName );
			xfer->xferColor( &m_modelColor );
			xfer->xferAsciiString( &m_animInitial );
			xfer->xferAsciiString( &m_animFlying );
			xfer->xferAsciiString( &m_animFinal );
			Int state = 0, frames = 0;	// W3DDebrisDraw's INITIAL state, no frames counted
			Bool finalStop = FALSE;
			xfer->xferInt( &state );
			xfer->xferInt( &frames );
			xfer->xferBool( &finalStop );
		}
		else if( isRope() )
		{
			// Length, maximum length, width; the color; speed, maximum speed,
			// acceleration; wobble length, amplitude, rate and phase; z offset.
			Real rope[ 3 ] = { 0.0f, 0.0f, 0.0f }, more[ 8 ] = { 0.0f };
			RGBColor color = { 0.0f, 0.0f, 0.0f };
			for( Real &r : rope )
				xfer->xferReal( &r );
			xfer->xferRGBColor( &color );
			for( Real &r : more )
				xfer->xferReal( &r );
		}
	}
	virtual void loadPostProcess() override { DrawModule::loadPostProcess(); }

private:
	AsciiString m_modelName, m_animInitial, m_animFlying, m_animFinal;
	Color m_modelColor = 0;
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
ModuleData *newModelDrawData(INI *ini)
{
	return createModelDrawData(ini, N, strcmp(kW3DDrawModuleNames[N], "W3DScienceModelDraw") == 0);
}

template <int N>
void addNullDraws(ModuleFactory *factory, void (ModuleFactory::*add)(NewModuleProc, NewModuleDataProc, ModuleType, const AsciiString&, Int))
{
	if (isRegisteredByW3D(kW3DDrawModuleNames[N]))
	{
		if (isModelDrawFamily(kW3DDrawModuleNames[N]))
			(factory->*add)(&createModelDraw, &newModelDrawData<N>, DrawModule::getModuleType(),
				AsciiString(kW3DDrawModuleNames[N]), DrawModule::getInterfaceMask());
		else
			(factory->*add)(&NullDraw::createInstance<N>, &NullDraw::newData<N>, DrawModule::getModuleType(),
				AsciiString(kW3DDrawModuleNames[N]), DrawModule::getInterfaceMask());
	}
	if constexpr (N + 1 < kW3DDrawModuleCount)
		addNullDraws<N + 1>(factory, add);
}

} // namespace

const char *modelDrawModuleName(Int nameIndex)
{
	return kW3DDrawModuleNames[nameIndex];
}

void ModuleFactory::init()
{
	::ModuleFactory::init();
	addNullDraws<0>(this, &ModuleFactory::addModuleInternal);
}

} // namespace headless
