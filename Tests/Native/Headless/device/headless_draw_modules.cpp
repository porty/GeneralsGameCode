// The headless device layer's module factory (W3DModuleFactory's role): the
// engine's modules plus a null draw module under every W3D draw module name, so
// object definitions written for the W3D device (retail INI) load and their
// drawables get a draw module that draws nothing. The module data accepts any
// field: the W3D draw modules' fields (and the ConditionState,
// DefaultConditionState and TransitionState blocks, up to their End) are read
// and ignored.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Headless/device/headless_game_engine.h"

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
	static void buildFieldParse(MultiIniFieldParse &p)
	{
		ModuleData::buildFieldParse(p);
		p.add(kAnyField);
	}
};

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
			ini->initFromINIMultiProc(data, NullDrawModuleData::buildFieldParse);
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

template <int N>
void addNullDraws(ModuleFactory *factory, void (ModuleFactory::*add)(NewModuleProc, NewModuleDataProc, ModuleType, const AsciiString&, Int))
{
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
