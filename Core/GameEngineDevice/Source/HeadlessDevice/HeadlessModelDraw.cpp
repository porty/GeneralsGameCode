// The headless W3DModelDraw (and the modules derived from it): the part of
// W3DModelDraw that game logic reads, over the W3D model data HeadlessW3D.h
// loads without a renderer.
//
// Logic asks a drawable's draw modules (ObjectDrawInterface) where its bones
// are: Weapon's projectile launch position (getProjectileLaunchOffset), turret
// pivots, dock, exit, garrison and parking points, rope and drop bones
// (getPristineBonePositionsForConditionState), the barrel count (getBarrelCount),
// and a few current bone positions. W3DModelDraw answers from ModelConditionInfo
// states it parses from INI and from the model's bones, cached per state the
// first time logic asks (isValidTimeToCalcLogicStuff). This file is that code,
// taken from W3DModelDraw.cpp with the render object replaced by w3d::Model:
// the same parse (fields, name keys in the same order), the same state choice
// (SparseMatchFinder), the same bone caching (doSingleBoneName,
// validateCachedBones, validateWeaponBarrelInfo, validateTurretInfo) and the
// same queries, and the client state W3DModelDraw keeps for getBarrelCount
// (setModelState with transition states, and doDrawModule's progression to a
// queued state once the animation completes, by the logic time; headless
// nothing draws, so as on Windows -headless nothing calls doDrawModule and a
// transition never completes by itself). Drawing, shadows, decals, tracks, particle systems, recoil and
// sub-object visibility are not kept.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#define DEFINE_WEAPONSLOTTYPE_NAMES

#include "HeadlessDevice/HeadlessModelDraw.h"
#include "HeadlessDevice/HeadlessW3D.h"

#include "Common/BitFlagsIO.h"
#include "Common/DrawModule.h"
#include "Common/GameLOD.h"
#include "Common/GameState.h"
#include "Common/GlobalData.h"
#include "Common/INI.h"
#include "Common/ModelState.h"
#include "Common/NameKeyGenerator.h"
#include "Common/RandomValue.h"
#include "Common/Science.h"
#include "Common/SparseMatchFinder.h"
#include "Common/Xfer.h"
#include "GameClient/Drawable.h"
#include "GameClient/ParticleSys.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/Module/PhysicsUpdate.h"
#include "GameLogic/WeaponSet.h"
#include "WW3D2/hanim.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <map>
#include <vector>

#if defined(RTS_DEBUG) || defined(DEBUG_CRASHING)
extern AsciiString TheThingTemplateBeingParsedName;
#endif

// Every "*** ASSET ERROR" check of the port also records its message
// (w3d::recordAssetError) in every build, assertions compiled or not, for the
// retail tests' asset baseline; the assertion itself is W3DModelDraw's.
static std::string formatAssetError(const char *format, ...)
{
	char buffer[512];
	va_list args;
	va_start(args, format);
	vsnprintf(buffer, sizeof(buffer), format, args);
	va_end(args);
	return buffer;
}
#define HEADLESS_ASSET_CHECK(cond, args) \
	do { if (!(cond)) headless::w3d::recordAssetError(formatAssetError args); DEBUG_ASSERTCRASH(cond, args); } while (0)
#define HEADLESS_ASSET_ERROR(args) \
	do { headless::w3d::recordAssetError(formatAssetError args); DEBUG_CRASH(args); } while (0)

namespace headless {

namespace {

// RenderObjClass::AnimMode and its INI names (rendobj.h, DEFINE_W3DANIMMODE_NAMES).
enum AnimMode
{
	ANIM_MODE_MANUAL = 0,
	ANIM_MODE_LOOP,
	ANIM_MODE_ONCE,
	ANIM_MODE_LOOP_PINGPONG,
	ANIM_MODE_LOOP_BACKWARDS,
	ANIM_MODE_ONCE_BACKWARDS,
	ANIM_MODE_COUNT
};
const char *const kAnimModeNames[] = { "MANUAL", "LOOP", "ONCE", "LOOP_PINGPONG", "LOOP_BACKWARDS", "ONCE_BACKWARDS", nullptr };

inline Bool isValidTimeToCalcLogicStuff()
{
	return (TheGameLogic && TheGameLogic->isInGameLogicUpdate()) ||
		(TheGameState && TheGameState->isInLoadGame());
}

enum INIReadFlagsType
{
	ANIMS_COPIED_FROM_DEFAULT_STATE = 0,
	GOT_NONIDLE_ANIMS,
	GOT_IDLE_ANIMS,
};

enum ACBits
{
	RANDOMIZE_START_FRAME = 0,
	START_FRAME_FIRST,
	START_FRAME_LAST,
	ADJUST_HEIGHT_BY_CONSTRUCTION_PERCENT,
	PRISTINE_BONE_POS_IN_FINAL_FRAME,
	MAINTAIN_FRAME_ACROSS_STATES,
	RESTART_ANIM_WHEN_COMPLETE,
	MAINTAIN_FRAME_ACROSS_STATES2,
	MAINTAIN_FRAME_ACROSS_STATES3,
	MAINTAIN_FRAME_ACROSS_STATES4,
	AC_BITS_COUNT
};

const char *const kACBitsNames[] =
{
	"RANDOMSTART", "START_FRAME_FIRST", "START_FRAME_LAST", "ADJUST_HEIGHT_BY_CONSTRUCTION_PERCENT",
	"PRISTINE_BONE_POS_IN_FINAL_FRAME", "MAINTAIN_FRAME_ACROSS_STATES", "RESTART_ANIM_WHEN_COMPLETE",
	"MAINTAIN_FRAME_ACROSS_STATES2", "MAINTAIN_FRAME_ACROSS_STATES3", "MAINTAIN_FRAME_ACROSS_STATES4",
	nullptr
};
static_assert(ARRAY_SIZE(kACBitsNames) == AC_BITS_COUNT + 1, "Incorrect array size");

const Int ALL_MAINTAIN_FRAME_FLAGS =
	(1<<MAINTAIN_FRAME_ACROSS_STATES) | (1<<MAINTAIN_FRAME_ACROSS_STATES2) |
	(1<<MAINTAIN_FRAME_ACROSS_STATES3) | (1<<MAINTAIN_FRAME_ACROSS_STATES4);

inline Bool isAnyMaintainFrameFlagSet(Int flags) { return (flags & ALL_MAINTAIN_FRAME_FLAGS) != 0; }
inline Bool isCommonMaintainFrameFlagSet(Int a, Int b) { return ((a & ALL_MAINTAIN_FRAME_FLAGS) & (b & ALL_MAINTAIN_FRAME_FLAGS)) != 0; }
inline Bool testFlagBit(Int flags, Int bit) { return (flags & (1<<bit)) != 0; }

typedef UnsignedInt64 TransitionSig;
const TransitionSig NO_TRANSITION = 0;
inline TransitionSig buildTransitionSig(NameKeyType src, NameKeyType dst) { return (((UnsignedInt64)src) << 32) | ((UnsignedInt64)dst); }
inline NameKeyType recoverSrcState(TransitionSig sig) { return (NameKeyType)((sig >> 32) & 0xffffffff); }
inline NameKeyType recoverDstState(TransitionSig sig) { return (NameKeyType)((sig) & 0xffffffff); }

// W3DModelDraw.h, CACHE_ATTACH_BONE (defined there).
#define CACHE_ATTACH_BONE

// W3DAnimationInfo (NO_RETAIN_ANIM_HANDLES).
class AnimationInfo
{
public:
	AnimationInfo(const AsciiString &name, Bool isIdle, Real distanceCovered) :
		m_name(name), m_distanceCovered(distanceCovered), m_naturalDurationInMsec(-1), m_isIdleAnim(isIdle) {}

	// An added reference, or null.
	HAnimClass *getAnimHandle() const
	{
		HAnimClass *handle = w3d::getAnimation(m_name.str());
		HEADLESS_ASSET_CHECK(handle, ("*** ASSET ERROR: animation %s not found", m_name.str()));
		if (handle != nullptr && m_naturalDurationInMsec < 0)
			m_naturalDurationInMsec = handle->Get_Num_Frames() * 1000.0f / handle->Get_Frame_Rate();
		return handle;
	}
	Bool isIdleAnim() const { return m_isIdleAnim; }
	Real getDistanceCovered() const { return m_distanceCovered; }
	Real getNaturalDurationInMsec() const { return m_naturalDurationInMsec; }

private:
	AsciiString m_name;
	Real m_distanceCovered;
	mutable Real m_naturalDurationInMsec;
	Bool m_isIdleAnim;
};

struct PristineBoneInfo
{
	Matrix3D mtx;
	Int boneIndex;
};
typedef std::map<NameKeyType, PristineBoneInfo, std::less<NameKeyType>> PristineBoneInfoMap;

// ModelConditionInfo, without what only drawing uses.
struct ModelConditionInfo
{
	struct TurretInfo
	{
		NameKeyType m_turretAngleNameKey;
		NameKeyType m_turretPitchNameKey;
		Real m_turretArtAngle;
		Real m_turretArtPitch;
		Int m_turretAngleBone;
		Int m_turretPitchBone;
		void clear()
		{
			m_turretAngleNameKey = NAMEKEY_INVALID;
			m_turretPitchNameKey = NAMEKEY_INVALID;
			m_turretArtAngle = 0;
			m_turretArtPitch = 0;
			m_turretAngleBone = 0;
			m_turretPitchBone = 0;
		}
	};

	struct WeaponBarrelInfo
	{
		Int m_recoilBone;
		Int m_fxBone;
		Int m_muzzleFlashBone;
		Matrix3D m_projectileOffsetMtx;
		WeaponBarrelInfo() { clear(); }
		void clear()
		{
			m_recoilBone = 0;
			m_fxBone = 0;
			m_muzzleFlashBone = 0;
			m_projectileOffsetMtx.Make_Identity();
		}
	};
	typedef std::vector<WeaponBarrelInfo> WeaponBarrelInfoVec;

	// Sub-object show/hide lists are parsed (their fields must be accepted) but not kept.
	struct HideShowSubObjInfo
	{
		AsciiString subObjName;
		Bool hide;
	};

#if defined(RTS_DEBUG) || defined(DEBUG_CRASHING)
	AsciiString m_description;
#endif
	std::vector<ModelConditionFlags> m_conditionsYesVec;
	AsciiString m_modelName;
	std::vector<HideShowSubObjInfo> m_hideShowVec;
	mutable std::vector<AsciiString> m_publicBones;
	AsciiString m_weaponFireFXBoneName[WEAPONSLOT_COUNT];
	AsciiString m_weaponRecoilBoneName[WEAPONSLOT_COUNT];
	AsciiString m_weaponMuzzleFlashName[WEAPONSLOT_COUNT];
	AsciiString m_weaponProjectileLaunchBoneName[WEAPONSLOT_COUNT];
	AsciiString m_weaponProjectileHideShowName[WEAPONSLOT_COUNT];
	std::vector<AnimationInfo> m_animations;
	NameKeyType m_transitionKey;
	NameKeyType m_allowToFinishKey;
	Int m_flags;
	Int m_iniReadFlags;
	Int m_mode;
	std::vector<AsciiString> m_particleSysBones;
	TransitionSig m_transitionSig;
	Real m_animMinSpeedFactor;
	Real m_animMaxSpeedFactor;
	mutable PristineBoneInfoMap m_pristineBones;
	mutable TurretInfo m_turrets[MAX_TURRETS];
	mutable WeaponBarrelInfoVec m_weaponBarrelInfoVec[WEAPONSLOT_COUNT];
	mutable Bool m_hasRecoilBonesOrMuzzleFlashes[WEAPONSLOT_COUNT];
	mutable Byte m_validStuff;

	enum
	{
		PRISTINE_BONES_VALID = 0x0001,
		TURRETS_VALID = 0x0002,
		HAS_PROJECTILE_BONES = 0x0004,
		BARRELS_VALID = 0x0008,
		PUBLIC_BONES_VALID = 0x0010
	};

	ModelConditionInfo() { clear(); }
	void clear();
	Int getConditionsYesCount() const { return (Int)m_conditionsYesVec.size(); }
	const ModelConditionFlags &getNthConditionsYes(Int i) const { return m_conditionsYesVec[i]; }
#if defined(RTS_DEBUG) || defined(DEBUG_CRASHING)
	AsciiString getDescription() const { return m_description; }
#endif
	const Matrix3D *findPristineBone(NameKeyType boneName, Int *boneIndex) const;
	Bool findPristineBonePos(NameKeyType boneName, Coord3D &pos) const;
	void addPublicBone(const AsciiString &boneName) const;
	Bool matchesMode(Bool night, Bool snowy) const;
	void validateStuff(w3d::Model *robj, Real scale, const std::vector<AsciiString> &extraPublicBones) const;

private:
	void validateWeaponBarrelInfo() const;
	void validateTurretInfo() const;
	void validateCachedBones(w3d::Model *robj, Real scale) const;
};

typedef std::vector<ModelConditionInfo> ModelConditionVector;
typedef std::map<TransitionSig, ModelConditionInfo, std::less<TransitionSig>> TransitionMap;

void ModelConditionInfo::clear()
{
#if defined(RTS_DEBUG) || defined(DEBUG_CRASHING)
	m_description.clear();
#endif
	m_conditionsYesVec.clear();
	m_modelName.clear();
	for (Int i = 0; i < MAX_TURRETS; ++i)
		m_turrets[i].clear();
	m_hideShowVec.clear();
	for (Int i = 0; i < WEAPONSLOT_COUNT; ++i)
	{
		m_weaponFireFXBoneName[i].clear();
		m_weaponRecoilBoneName[i].clear();
		m_weaponMuzzleFlashName[i].clear();
		m_weaponProjectileLaunchBoneName[i].clear();
		m_weaponBarrelInfoVec[i].clear();
		m_hasRecoilBonesOrMuzzleFlashes[i] = false;
	}
	m_particleSysBones.clear();
	m_animations.clear();
	m_flags = 0;
	m_transitionKey = NAMEKEY_INVALID;
	m_allowToFinishKey = NAMEKEY_INVALID;
	m_iniReadFlags = 0;
	m_mode = ANIM_MODE_ONCE;
	m_transitionSig = NO_TRANSITION;
	m_animMinSpeedFactor = 1.0f;
	m_animMaxSpeedFactor = 1.0f;
	m_pristineBones.clear();
	m_validStuff = 0;
}

void ModelConditionInfo::addPublicBone(const AsciiString &boneName) const
{
	if (boneName.isEmpty() || boneName.isNone())
		return;
	AsciiString tmp = boneName;
	tmp.toLower();
	if (std::find(m_publicBones.begin(), m_publicBones.end(), tmp) == m_publicBones.end())
		m_publicBones.push_back(tmp);
}

Bool ModelConditionInfo::matchesMode(Bool night, Bool snowy) const
{
	for (const ModelConditionFlags &f : m_conditionsYesVec)
		if (f.test(MODELCONDITION_NIGHT) == (night) && f.test(MODELCONDITION_SNOW) == (snowy))
			return true;
	return false;
}

//-------------------------------------------------------------------------------------------------
// W3DModelDraw.cpp's findSingleBone, findSingleSubObj and doSingleBoneName.
Bool findSingleBone(w3d::Model *robj, const AsciiString &boneName, Matrix3D &mtx, Int &boneIndex)
{
	if (boneName.isNone() || boneName.isEmpty())
		return false;
	boneIndex = robj->getBoneIndex(boneName.str());
	if (boneIndex != 0)
	{
		mtx = robj->getBoneTransform(boneIndex);
		return true;
	}
	return false;
}

Bool findSingleSubObj(w3d::Model *robj, const AsciiString &boneName, Matrix3D &mtx, Int &boneIndex)
{
	if (boneName.isNone() || boneName.isEmpty())
		return false;
	const Int child = robj->subObjectByName(boneName.str());
	if (child < 0)
		return false;
	mtx = robj->subObjectTransform(child);
	// W3DModelDraw finds the child's index among all sub-objects and asks for the
	// bone of that index in LOD 0.
	for (Int subObj = 0; subObj < robj->numSubObjects(); subObj++)
		if (subObj == child)
			boneIndex = robj->subObjectBoneIndex(0, subObj);
	return true;
}

Bool doSingleBoneName(w3d::Model *robj, const AsciiString &boneName, PristineBoneInfoMap &map)
{
	Bool foundAsBone = false;
	Bool foundAsSubObj = false;

	PristineBoneInfo info;
	AsciiString tmp;

	AsciiString boneNameTmp = boneName;
	boneNameTmp.toLower();

	if (findSingleBone(robj, boneNameTmp, info.mtx, info.boneIndex))
	{
		map[NAMEKEY(boneNameTmp)] = info;
		foundAsBone = true;
	}

	for (Int i = 1; i <= 99; ++i)
	{
		tmp.format("%s%02d", boneNameTmp.str(), i);
		if (findSingleBone(robj, tmp, info.mtx, info.boneIndex))
		{
			map[NAMEKEY(tmp)] = info;
			foundAsBone = true;
		}
		else
			break;
	}

	if (!foundAsBone)
	{
		if (findSingleSubObj(robj, boneNameTmp, info.mtx, info.boneIndex))
		{
			map[NAMEKEY(boneNameTmp)] = info;
			foundAsSubObj = true;
		}

		for (Int i = 1; i <= 99; ++i)
		{
			tmp.format("%s%02d", boneNameTmp.str(), i);
			if (findSingleSubObj(robj, tmp, info.mtx, info.boneIndex))
			{
				map[NAMEKEY(tmp)] = info;
				foundAsSubObj = true;
			}
			else
				break;
		}
	}

	return foundAsBone || foundAsSubObj;
}

void ModelConditionInfo::validateStuff(w3d::Model *robj, Real scale, const std::vector<AsciiString> &extraPublicBones) const
{
	if (!(m_validStuff & PUBLIC_BONES_VALID) && isValidTimeToCalcLogicStuff())
	{
		for (const AsciiString &bone : extraPublicBones)
			addPublicBone(bone);
		m_validStuff |= PUBLIC_BONES_VALID;
	}
	validateCachedBones(robj, scale);
	validateTurretInfo();
	validateWeaponBarrelInfo();
}

void ModelConditionInfo::validateCachedBones(w3d::Model *robj, Real scale) const
{
	if (m_validStuff & PRISTINE_BONES_VALID)
		return;

	if (!isValidTimeToCalcLogicStuff())
	{
		m_pristineBones.clear();
		m_validStuff &= ~PRISTINE_BONES_VALID;
		return;
	}

	m_pristineBones.clear();
	m_validStuff |= PRISTINE_BONES_VALID;

	std::unique_ptr<w3d::Model> tossRobj;
	if (robj == nullptr)
	{
		if (m_modelName.isEmpty())
			return;
		tossRobj = w3d::Model::create(m_modelName.str(), scale);
		HEADLESS_ASSET_CHECK(tossRobj, ("*** ASSET ERROR: Model %s not found!", m_modelName.str()));
		if (!tossRobj)
			return;
		robj = tossRobj.get();
	}

	const Matrix3D originalTransform = robj->getTransform();
	Real frame = 0.0f;
	Int numFrames = 0;
	Int mode = 0;
	HAnimClass *curAnim = robj->isHLod() ? robj->peekAnimation(frame, numFrames, mode) : nullptr;
	if (curAnim)
		curAnim->Add_Ref(); // kept for the restore below

	// The state's first animation (they vary per client), else the current one.
	HAnimClass *animToUse;
	if (!m_animations.empty())
		animToUse = m_animations.front().getAnimHandle();
	else
	{
		animToUse = curAnim;
		if (animToUse)
			animToUse->Add_Ref();
	}
	if (animToUse != nullptr)
	{
		const Int whichFrame = testFlagBit(m_flags, PRISTINE_BONE_POS_IN_FINAL_FRAME) ? animToUse->Get_Num_Frames()-1 : 0;
		robj->setAnimation(animToUse, (Real)whichFrame, ANIM_MODE_MANUAL);
		animToUse->Release_Ref();
		animToUse = nullptr;
	}

	Matrix3D tmp(true);
	tmp.Scale(scale);
	robj->setTransform(tmp);

	if (TheGlobalData)
	{
		for (const AsciiString &bone : TheGlobalData->m_standardPublicBones)
			doSingleBoneName(robj, bone, m_pristineBones);
	}
	for (const AsciiString &bone : m_publicBones)
	{
		if (!doSingleBoneName(robj, bone, m_pristineBones))
		{
			HEADLESS_ASSET_ERROR(("*** ASSET ERROR: public bone '%s' (and variations thereof) not found in model %s!", bone.str(), m_modelName.str()));
		}
	}

	robj->setTransform(originalTransform);
	if (curAnim != nullptr)
	{
		robj->setAnimation(curAnim, frame, mode);
		curAnim->Release_Ref();
	}
}

void ModelConditionInfo::validateWeaponBarrelInfo() const
{
	if (m_validStuff & BARRELS_VALID)
		return;
	if (!isValidTimeToCalcLogicStuff())
		return;

	for (int wslot = 0; wslot < WEAPONSLOT_COUNT; ++wslot)
	{
		m_weaponBarrelInfoVec[wslot].clear();
		m_hasRecoilBonesOrMuzzleFlashes[wslot] = false;

		const AsciiString &fxBoneName = m_weaponFireFXBoneName[wslot];
		const AsciiString &recoilBoneName = m_weaponRecoilBoneName[wslot];
		const AsciiString &mfName = m_weaponMuzzleFlashName[wslot];
		const AsciiString &plbName = m_weaponProjectileLaunchBoneName[wslot];

		if (fxBoneName.isNotEmpty() || recoilBoneName.isNotEmpty() || mfName.isNotEmpty() || plbName.isNotEmpty())
		{
			Int prevFxBone = 0;
			char buffer[256];
			for (Int i = 1; i <= 99; ++i)
			{
				WeaponBarrelInfo info;
				info.m_projectileOffsetMtx.Make_Identity();

				if (!recoilBoneName.isEmpty())
				{
					snprintf(buffer, ARRAY_SIZE(buffer), "%s%02d", recoilBoneName.str(), i);
					findPristineBone(NAMEKEY(buffer), &info.m_recoilBone);
				}
				if (!mfName.isEmpty())
				{
					snprintf(buffer, ARRAY_SIZE(buffer), "%s%02d", mfName.str(), i);
					findPristineBone(NAMEKEY(buffer), &info.m_muzzleFlashBone);
				}
				if (!fxBoneName.isEmpty())
				{
					snprintf(buffer, ARRAY_SIZE(buffer), "%s%02d", fxBoneName.str(), i);
					findPristineBone(NAMEKEY(buffer), &info.m_fxBone);
					if (info.m_fxBone == 0 && info.m_muzzleFlashBone != 0)
						info.m_fxBone = prevFxBone;
				}

				Int plbBoneIndex = 0;
				if (!plbName.isEmpty())
				{
					snprintf(buffer, ARRAY_SIZE(buffer), "%s%02d", plbName.str(), i);
					const Matrix3D *mtx = findPristineBone(NAMEKEY(buffer), &plbBoneIndex);
					if (mtx != nullptr)
						info.m_projectileOffsetMtx = *mtx;
				}

				if (info.m_fxBone == 0 && info.m_recoilBone == 0 && info.m_muzzleFlashBone == 0 && plbBoneIndex == 0)
					break;

				m_weaponBarrelInfoVec[wslot].push_back(info);
				if (info.m_recoilBone != 0 || info.m_muzzleFlashBone != 0)
					m_hasRecoilBonesOrMuzzleFlashes[wslot] = true;
				prevFxBone = info.m_fxBone;
			}

			if (m_weaponBarrelInfoVec[wslot].empty())
			{
				// the unadorned names
				WeaponBarrelInfo info;
				if (!recoilBoneName.isEmpty())
					findPristineBone(NAMEKEY(recoilBoneName), &info.m_recoilBone);
				if (!mfName.isEmpty())
					findPristineBone(NAMEKEY(mfName), &info.m_muzzleFlashBone);

				const Matrix3D *plbMtx = plbName.isEmpty() ? nullptr : findPristineBone(NAMEKEY(plbName), nullptr);
				if (plbMtx != nullptr)
					info.m_projectileOffsetMtx = *plbMtx;
				else
					info.m_projectileOffsetMtx.Make_Identity();

				if (!fxBoneName.isEmpty())
					findPristineBone(NAMEKEY(fxBoneName), &info.m_fxBone);

				if (info.m_fxBone != 0 || info.m_recoilBone != 0 || info.m_muzzleFlashBone != 0 || plbMtx != nullptr)
				{
					m_weaponBarrelInfoVec[wslot].push_back(info);
					if (info.m_recoilBone != 0 || info.m_muzzleFlashBone != 0)
						m_hasRecoilBonesOrMuzzleFlashes[wslot] = true;
				}
			}

			HEADLESS_ASSET_CHECK(!(m_modelName.isNotEmpty() && m_weaponBarrelInfoVec[wslot].empty()), ("*** ASSET ERROR: No fx bone named '%s' found in model %s!",fxBoneName.str(),m_modelName.str()));
		}
	}
	m_validStuff |= BARRELS_VALID;
}

void ModelConditionInfo::validateTurretInfo() const
{
	if (m_validStuff & TURRETS_VALID)
		return;

	for (int tslot = 0; tslot < MAX_TURRETS; ++tslot)
	{
		TurretInfo &tur = m_turrets[tslot];
		if (!isValidTimeToCalcLogicStuff() || m_modelName.isEmpty())
		{
			tur.m_turretAngleBone = 0;
			tur.m_turretPitchBone = 0;
			continue;
		}

		if (tur.m_turretAngleNameKey != NAMEKEY_INVALID)
		{
			if (findPristineBone(tur.m_turretAngleNameKey, &tur.m_turretAngleBone) == nullptr)
			{
				HEADLESS_ASSET_ERROR(("*** ASSET ERROR: TurretBone %s not found! (%s)",KEYNAME(tur.m_turretAngleNameKey).str(),m_modelName.str()));
				tur.m_turretAngleBone = 0;
			}
		}
		else
			tur.m_turretAngleBone = 0;

		if (tur.m_turretPitchNameKey != NAMEKEY_INVALID)
		{
			if (findPristineBone(tur.m_turretPitchNameKey, &tur.m_turretPitchBone) == nullptr)
			{
				HEADLESS_ASSET_ERROR(("*** ASSET ERROR: TurretBone %s not found! (%s)",KEYNAME(tur.m_turretPitchNameKey).str(),m_modelName.str()));
				tur.m_turretPitchBone = 0;
			}
		}
		else
			tur.m_turretPitchBone = 0;
	}

	if (isValidTimeToCalcLogicStuff())
		m_validStuff |= TURRETS_VALID;
}

const Matrix3D *ModelConditionInfo::findPristineBone(NameKeyType boneName, Int *boneIndex) const
{
	HEADLESS_ASSET_CHECK((m_validStuff & PRISTINE_BONES_VALID), ("*** ASSET ERROR: bones are not valid"));
	if (!(m_validStuff & PRISTINE_BONES_VALID) || boneName == NAMEKEY_INVALID)
	{
		if (boneIndex)
			*boneIndex = 0;
		return nullptr;
	}
	PristineBoneInfoMap::const_iterator it = m_pristineBones.find(boneName);
	if (it != m_pristineBones.end())
	{
		if (boneIndex)
			*boneIndex = it->second.boneIndex;
		return &it->second.mtx;
	}
	if (boneIndex)
		*boneIndex = 0;
	return nullptr;
}

Bool ModelConditionInfo::findPristineBonePos(NameKeyType boneName, Coord3D &pos) const
{
	const Matrix3D *mtx = findPristineBone(boneName, nullptr);
	if (mtx)
	{
		Vector3 v = mtx->Get_Translation();
		pos.x = v.X;
		pos.y = v.Y;
		pos.z = v.Z;
		return true;
	}
	pos.zero();
	return false;
}

} // namespace

//=================================================================================================
// The module data: W3DModelDrawModuleData's parse.
//=================================================================================================
class ModelDrawModuleData : public ModuleData
{
public:
	mutable ModelConditionVector m_conditionStates;
	mutable SparseMatchFinder<ModelConditionInfo, ModelConditionFlags> m_conditionStateMap;
	mutable TransitionMap m_transitionMap;
	std::vector<AsciiString> m_extraPublicBones;
	AsciiString m_trackFile;
	AsciiString m_attachToDrawableBone;
	mutable Vector3 m_attachToDrawableBoneOffset;
	Int m_defaultState;
	Int m_projectileBoneFeedbackEnabledSlots;
	Real m_initialRecoil;
	Real m_maxRecoil;
	Real m_recoilDamping;
	Real m_recoilSettle;
	StaticGameLODLevel m_minLODRequired;
	ModelConditionFlags m_ignoreConditionStates;
	Bool m_okToChangeModelColor;
	Bool m_animationsRequirePower;
	mutable Bool m_attachToDrawableBoneOffsetValid;
	mutable Byte m_validated;
	Bool m_particlesAttachedToAnimatedBones;
	Bool m_receivesDynamicLights;
	ScienceType m_requiredScience;	///< W3DScienceModelDraw only
	Int m_nameIndex;

	ModelDrawModuleData() :
		m_defaultState(-1),
		m_projectileBoneFeedbackEnabledSlots(0),
		m_initialRecoil(2.0f),
		m_maxRecoil(3.0f),
		m_recoilDamping(0.4f),
		m_recoilSettle(0.065f),
		m_minLODRequired(STATIC_GAME_LOD_LOW),
		m_okToChangeModelColor(false),
		m_animationsRequirePower(true),
		m_attachToDrawableBoneOffsetValid(false),
		m_validated(0),
		m_particlesAttachedToAnimatedBones(false),
		m_receivesDynamicLights(TRUE),
		m_requiredScience(SCIENCE_INVALID),
		m_nameIndex(0)
	{
	}

	static void buildFieldParse(MultiIniFieldParse &p);
	static void buildScienceFieldParse(MultiIniFieldParse &p);
	static void parseConditionState(INI *ini, void *instance, void *store, const void *userData);

	const ModelConditionInfo *findBestInfo(const ModelConditionFlags &c) const
	{
		ModelConditionFlags bits = c;
		bits.clear(m_ignoreConditionStates);
		return m_conditionStateMap.findBestInfo(m_conditionStates, bits);
	}
	void validateStuffForTimeAndWeather(const Drawable *draw, Bool night, Bool snowy) const;
	const Vector3 *getAttachToDrawableBoneOffset(const Drawable *draw) const;
	virtual StaticGameLODLevel getMinimumRequiredGameLOD() const override { return m_minLODRequired; }
};

namespace {

enum ParseCondStateType { PARSE_NORMAL, PARSE_DEFAULT, PARSE_TRANSITION, PARSE_ALIAS };
enum AnimParseType { ANIM_NORMAL, ANIM_IDLE };

void parseAsciiStringLC(INI *ini, void *, void *store, const void *)
{
	AsciiString *asciiString = (AsciiString *)store;
	*asciiString = ini->getNextAsciiString();
	asciiString->toLower();
}

void parseAnimation(INI *ini, void *instance, void *, const void *userData)
{
	AnimParseType animType = (AnimParseType)(uintptr_t)userData;
	AsciiString animName = ini->getNextAsciiString();
	animName.toLower();
	const char *distanceCoveredToken = ini->getNextTokenOrNull();
	Real distanceCovered = distanceCoveredToken ? INI::scanReal(distanceCoveredToken) : 0;
	const char *timesToRepeatToken = ini->getNextTokenOrNull();
	Int timesToRepeat = timesToRepeatToken ? INI::scanInt(timesToRepeatToken) : 1;
	if (timesToRepeat < 1)
		timesToRepeat = 1;

	AnimationInfo animInfo(animName, (animType == ANIM_IDLE), distanceCovered);
	ModelConditionInfo *self = (ModelConditionInfo *)instance;
	if (self->m_iniReadFlags & (1<<ANIMS_COPIED_FROM_DEFAULT_STATE))
	{
		self->m_iniReadFlags &= ~((1<<ANIMS_COPIED_FROM_DEFAULT_STATE)|(1<<GOT_IDLE_ANIMS)|(1<<GOT_NONIDLE_ANIMS));
		self->m_animations.clear();
	}
	if (animInfo.isIdleAnim())
		self->m_iniReadFlags |= (1<<GOT_IDLE_ANIMS);
	else
		self->m_iniReadFlags |= (1<<GOT_NONIDLE_ANIMS);
	if (!animName.isEmpty() && !animName.isNone())
	{
		while (timesToRepeat--)
			self->m_animations.push_back(animInfo);
	}
}

void parseShowHideSubObject(INI *ini, void *, void *store, const void *userData)
{
	std::vector<ModelConditionInfo::HideShowSubObjInfo> *vec = (std::vector<ModelConditionInfo::HideShowSubObjInfo> *)store;
	AsciiString subObjName = ini->getNextAsciiString();
	subObjName.toLower();
	if (subObjName.isNone())
	{
		vec->clear();
		return;
	}
	while (subObjName.isNotEmpty())
	{
		Bool found = false;
		for (ModelConditionInfo::HideShowSubObjInfo &it : *vec)
		{
			if (stricmp(it.subObjName.str(), subObjName.str()) == 0)
			{
				it.hide = (userData != nullptr);
				found = true;
			}
		}
		if (!found)
		{
			ModelConditionInfo::HideShowSubObjInfo info;
			info.subObjName = subObjName;
			info.hide = (userData != nullptr);
			vec->push_back(info);
		}
		subObjName = ini->getNextAsciiString();
		subObjName.toLower();
	}
}

void parseWeaponBoneName(INI *ini, void *instance, void *store, const void *)
{
	ModelConditionInfo *self = (ModelConditionInfo *)instance;
	AsciiString *arr = (AsciiString *)store;
	WeaponSlotType wslot = (WeaponSlotType)INI::scanIndexList(ini->getNextToken(), TheWeaponSlotTypeNames);
	arr[wslot] = ini->getNextAsciiString();
	arr[wslot].toLower();
	if (arr[wslot].isNone())
		arr[wslot].clear();
	if (self)
		self->addPublicBone(arr[wslot]);
}

void parseParticleSysBone(INI *ini, void *instance, void *, const void *)
{
	AsciiString boneName = ini->getNextAsciiString();
	boneName.toLower();
	const ParticleSystemTemplate *particleSystemTemplate = nullptr;
	ini->parseParticleSystemTemplate(ini, instance, &particleSystemTemplate, nullptr);
	ModelConditionInfo *self = (ModelConditionInfo *)instance;
	self->m_particleSysBones.push_back(boneName);
}

void parseRealRange(INI *ini, void *instance, void *, const void *)
{
	ModelConditionInfo *self = (ModelConditionInfo *)instance;
	const char *token = ini->getNextToken();
	self->m_animMinSpeedFactor = ini->scanReal(token);
	token = ini->getNextToken();
	self->m_animMaxSpeedFactor = ini->scanReal(token);
}

void parseLowercaseNameKey(INI *ini, void *, void *store, const void *)
{
	NameKeyType *key = (NameKeyType *)store;
	AsciiString tmp = ini->getNextToken();
	tmp.toLower();
	*key = NAMEKEY(tmp.str());
}

void parseBoneNameKey(INI *ini, void *instance, void *store, const void *)
{
	ModelConditionInfo *self = (ModelConditionInfo *)instance;
	NameKeyType *key = (NameKeyType *)store;
	AsciiString tmp = ini->getNextToken();
	tmp.toLower();
	if (self)
		self->addPublicBone(tmp);
	if (tmp.isEmpty() || tmp.isNone())
		*key = NAMEKEY_INVALID;
	else
		*key = NAMEKEY(tmp.str());
}

Bool doesStateExist(const ModelConditionVector &v, const ModelConditionFlags &f)
{
	for (const ModelConditionInfo &info : v)
		for (Int i = info.getConditionsYesCount()-1; i >= 0; --i)
			if (f == info.getNthConditionsYes(i))
				return true;
	return false;
}

// The fields of the modules derived from W3DModelDraw (W3DTankDraw's treads,
// W3DTruckDraw's wheels, ...): read and ignored, as W3DModelDraw ignores them
// for logic; each field's tokens are left on its line, which the reader drops.
void parseIgnoredField(INI *, void *, void *, const void *) {}

const FieldParse kDerivedFields[] = {
	{ nullptr, parseIgnoredField, nullptr, 0 },
};

} // namespace

// W3DModelDrawModuleData::buildFieldParse's fields.
const FieldParse kModelDrawFields[] =
{
	{ "InitialRecoilSpeed", INI::parseVelocityReal, nullptr, offsetof(ModelDrawModuleData, m_initialRecoil) },
	{ "MaxRecoilDistance", INI::parseReal, nullptr, offsetof(ModelDrawModuleData, m_maxRecoil) },
	{ "RecoilDamping", INI::parseReal, nullptr, offsetof(ModelDrawModuleData, m_recoilDamping) },
	{ "RecoilSettleSpeed", INI::parseVelocityReal, nullptr, offsetof(ModelDrawModuleData, m_recoilSettle) },
	{ "OkToChangeModelColor", INI::parseBool, nullptr, offsetof(ModelDrawModuleData, m_okToChangeModelColor) },
	{ "AnimationsRequirePower", INI::parseBool, nullptr, offsetof(ModelDrawModuleData, m_animationsRequirePower) },
	{ "ParticlesAttachedToAnimatedBones", INI::parseBool, nullptr, offsetof(ModelDrawModuleData, m_particlesAttachedToAnimatedBones) },
	{ "MinLODRequired", INI::parseStaticGameLODLevel, nullptr, offsetof(ModelDrawModuleData, m_minLODRequired) },
	{ "ProjectileBoneFeedbackEnabledSlots", INI::parseBitString32, TheWeaponSlotTypeNames, offsetof(ModelDrawModuleData, m_projectileBoneFeedbackEnabledSlots) },
	{ "DefaultConditionState", ModelDrawModuleData::parseConditionState, (void *)PARSE_DEFAULT, 0 },
	{ "ConditionState", ModelDrawModuleData::parseConditionState, (void *)PARSE_NORMAL, 0 },
	{ "AliasConditionState", ModelDrawModuleData::parseConditionState, (void *)PARSE_ALIAS, 0 },
	{ "TransitionState", ModelDrawModuleData::parseConditionState, (void *)PARSE_TRANSITION, 0 },
	{ "TrackMarks", parseAsciiStringLC, nullptr, offsetof(ModelDrawModuleData, m_trackFile) },
	{ "ExtraPublicBone", INI::parseAsciiStringVectorAppend, nullptr, offsetof(ModelDrawModuleData, m_extraPublicBones) },
	{ "AttachToBoneInAnotherModule", parseAsciiStringLC, nullptr, offsetof(ModelDrawModuleData, m_attachToDrawableBone) },
	{ "IgnoreConditionStates", ModelConditionFlags::parseFromINI, nullptr, offsetof(ModelDrawModuleData, m_ignoreConditionStates) },
	{ "ReceivesDynamicLights", INI::parseBool, nullptr, offsetof(ModelDrawModuleData, m_receivesDynamicLights) },
	{ nullptr, nullptr, nullptr, 0 }
};

void ModelDrawModuleData::buildFieldParse(MultiIniFieldParse &p)
{
	ModuleData::buildFieldParse(p);
	p.add(kModelDrawFields);
	p.add(kDerivedFields);
}

const FieldParse kScienceModelDrawFields[] =
{
	{ "RequiredScience", INI::parseScience, nullptr, offsetof(ModelDrawModuleData, m_requiredScience) },
	{ nullptr, nullptr, nullptr, 0 }
};

void ModelDrawModuleData::buildScienceFieldParse(MultiIniFieldParse &p)
{
	// W3DScienceModelDrawModuleData::buildFieldParse: W3DModelDraw's fields, then
	// RequiredScience (INI::parseScience looks the science's name key up).
	ModuleData::buildFieldParse(p);
	p.add(kModelDrawFields);
	p.add(kScienceModelDrawFields);
	p.add(kDerivedFields);
}

void ModelDrawModuleData::parseConditionState(INI *ini, void *instance, void *, const void *userData)
{
	static const FieldParse myFieldParse[] =
	{
		{ "Model", parseAsciiStringLC, nullptr, offsetof(ModelConditionInfo, m_modelName) },
		{ "Turret", parseBoneNameKey, nullptr, offsetof(ModelConditionInfo, m_turrets[0].m_turretAngleNameKey) },
		{ "TurretArtAngle", INI::parseAngleReal, nullptr, offsetof(ModelConditionInfo, m_turrets[0].m_turretArtAngle) },
		{ "TurretPitch", parseBoneNameKey, nullptr, offsetof(ModelConditionInfo, m_turrets[0].m_turretPitchNameKey) },
		{ "TurretArtPitch", INI::parseAngleReal, nullptr, offsetof(ModelConditionInfo, m_turrets[0].m_turretArtPitch) },
		{ "AltTurret", parseBoneNameKey, nullptr, offsetof(ModelConditionInfo, m_turrets[1].m_turretAngleNameKey) },
		{ "AltTurretArtAngle", INI::parseAngleReal, nullptr, offsetof(ModelConditionInfo, m_turrets[1].m_turretArtAngle) },
		{ "AltTurretPitch", parseBoneNameKey, nullptr, offsetof(ModelConditionInfo, m_turrets[1].m_turretPitchNameKey) },
		{ "AltTurretArtPitch", INI::parseAngleReal, nullptr, offsetof(ModelConditionInfo, m_turrets[1].m_turretArtPitch) },
		{ "ShowSubObject", parseShowHideSubObject, (void *)nullptr, offsetof(ModelConditionInfo, m_hideShowVec) },
		{ "HideSubObject", parseShowHideSubObject, (void *)1, offsetof(ModelConditionInfo, m_hideShowVec) },
		{ "WeaponFireFXBone", parseWeaponBoneName, nullptr, offsetof(ModelConditionInfo, m_weaponFireFXBoneName[0]) },
		{ "WeaponRecoilBone", parseWeaponBoneName, nullptr, offsetof(ModelConditionInfo, m_weaponRecoilBoneName[0]) },
		{ "WeaponMuzzleFlash", parseWeaponBoneName, nullptr, offsetof(ModelConditionInfo, m_weaponMuzzleFlashName[0]) },
		{ "WeaponLaunchBone", parseWeaponBoneName, nullptr, offsetof(ModelConditionInfo, m_weaponProjectileLaunchBoneName[0]) },
		{ "WeaponHideShowBone", parseWeaponBoneName, nullptr, offsetof(ModelConditionInfo, m_weaponProjectileHideShowName[0]) },
		{ "Animation", parseAnimation, (void *)ANIM_NORMAL, offsetof(ModelConditionInfo, m_animations) },
		{ "IdleAnimation", parseAnimation, (void *)ANIM_IDLE, offsetof(ModelConditionInfo, m_animations) },
		{ "AnimationMode", INI::parseIndexList, kAnimModeNames, offsetof(ModelConditionInfo, m_mode) },
		{ "TransitionKey", parseLowercaseNameKey, nullptr, offsetof(ModelConditionInfo, m_transitionKey) },
		{ "WaitForStateToFinishIfPossible", parseLowercaseNameKey, nullptr, offsetof(ModelConditionInfo, m_allowToFinishKey) },
		{ "Flags", INI::parseBitString32, kACBitsNames, offsetof(ModelConditionInfo, m_flags) },
		{ "ParticleSysBone", parseParticleSysBone, nullptr, 0 },
		{ "AnimationSpeedFactorRange", parseRealRange, nullptr, 0 },
		{ nullptr, nullptr, nullptr, 0 }
	};

	ModelConditionInfo info;
	ModelDrawModuleData *self = (ModelDrawModuleData *)instance;
	ParseCondStateType cst = (ParseCondStateType)(uintptr_t)userData;
	switch (cst)
	{
		case PARSE_DEFAULT:
		{
			if (self->m_defaultState >= 0)
			{
				HEADLESS_ASSET_ERROR(("*** ASSET ERROR: you may have only one default state!"));
				throw INI_INVALID_DATA;
			}
			else if (ini->getNextTokenOrNull())
			{
				HEADLESS_ASSET_ERROR(("*** ASSET ERROR: unknown keyword"));
				throw INI_INVALID_DATA;
			}
			else
			{
				if (!self->m_conditionStates.empty())
				{
					HEADLESS_ASSET_ERROR(("*** ASSET ERROR: when using DefaultConditionState, it must be the first state listed"));
					throw INI_INVALID_DATA;
				}
				self->m_defaultState = (Int)self->m_conditionStates.size();
				ModelConditionFlags blankConditions;
				info.m_conditionsYesVec.clear();
				info.m_conditionsYesVec.push_back(blankConditions);
#if defined(RTS_DEBUG) || defined(DEBUG_CRASHING)
				info.m_description.clear();
				info.m_description.concat(TheThingTemplateBeingParsedName);
				info.m_description.concat(" DEFAULT");
#endif
			}
		}
		break;

		case PARSE_TRANSITION:
		{
			AsciiString firstNm = ini->getNextToken();
			AsciiString secondNm = ini->getNextToken();
			firstNm.toLower();
			secondNm.toLower();
			NameKeyType firstKey = NAMEKEY(firstNm);
			NameKeyType secondKey = NAMEKEY(secondNm);
			if (firstKey == secondKey)
			{
				HEADLESS_ASSET_ERROR(("*** ASSET ERROR: You may not declare a transition between two identical states"));
				throw INI_INVALID_DATA;
			}
			if (self->m_defaultState >= 0)
			{
				info = self->m_conditionStates.at(self->m_defaultState);
				info.m_iniReadFlags |= (1<<ANIMS_COPIED_FROM_DEFAULT_STATE);
				info.m_transitionKey = NAMEKEY_INVALID;
				info.m_allowToFinishKey = NAMEKEY_INVALID;
			}
			info.m_transitionSig = buildTransitionSig(firstKey, secondKey);
#if defined(RTS_DEBUG) || defined(DEBUG_CRASHING)
			info.m_description.clear();
			info.m_description.concat(TheThingTemplateBeingParsedName);
			info.m_description.concat(" TRANSITION: ");
			info.m_description.concat(firstNm);
			info.m_description.concat(" ");
			info.m_description.concat(secondNm);
#endif
		}
		break;

		case PARSE_ALIAS:
		{
			if (self->m_conditionStates.empty())
			{
				HEADLESS_ASSET_ERROR(("*** ASSET ERROR: AliasConditionState must refer to the previous state!"));
				throw INI_INVALID_DATA;
			}
			ModelConditionInfo &prevState = self->m_conditionStates.at(self->m_conditionStates.size()-1);
			ModelConditionFlags conditionsYes;
#if defined(RTS_DEBUG) || defined(DEBUG_CRASHING)
			AsciiString description;
			conditionsYes.parse(ini, &description);
			prevState.m_description.concat("\nAKA: ");
			prevState.m_description.concat(description);
#else
			conditionsYes.parse(ini, nullptr);
#endif
			if (conditionsYes.anyIntersectionWith(self->m_ignoreConditionStates))
			{
				DEBUG_CRASH(("You should not specify bits in a state once they are used in IgnoreConditionStates"));
				throw INI_INVALID_DATA;
			}
			if (doesStateExist(self->m_conditionStates, conditionsYes))
			{
				HEADLESS_ASSET_ERROR(("*** ASSET ERROR: duplicate condition states are not currently allowed"));
				throw INI_INVALID_DATA;
			}
			if (!conditionsYes.any() && self->m_defaultState >= 0)
			{
				HEADLESS_ASSET_ERROR(("*** ASSET ERROR: you may not specify both a Default state and a Conditions=None state"));
				throw INI_INVALID_DATA;
			}
			prevState.m_conditionsYesVec.push_back(conditionsYes);
			return;
		}

		case PARSE_NORMAL:
		{
			if (self->m_defaultState >= 0)
			{
				info = self->m_conditionStates.at(self->m_defaultState);
				info.m_iniReadFlags |= (1<<ANIMS_COPIED_FROM_DEFAULT_STATE);
				info.m_conditionsYesVec.clear();
			}
			ModelConditionFlags conditionsYes;
#if defined(RTS_DEBUG) || defined(DEBUG_CRASHING)
			AsciiString description;
			conditionsYes.parse(ini, &description);
			info.m_description.clear();
			info.m_description.concat(TheThingTemplateBeingParsedName);
			info.m_description.concat("\n         ");
			info.m_description.concat(description);
#else
			conditionsYes.parse(ini, nullptr);
#endif
			if (conditionsYes.anyIntersectionWith(self->m_ignoreConditionStates))
			{
				DEBUG_CRASH(("You should not specify bits in a state once they are used in IgnoreConditionStates"));
				throw INI_INVALID_DATA;
			}
			if (self->m_defaultState < 0 && self->m_conditionStates.empty() && conditionsYes.any())
			{
				HEADLESS_ASSET_ERROR(("*** ASSET ERROR: when not using DefaultConditionState, the first ConditionState must be for NONE"));
				throw INI_INVALID_DATA;
			}
			if (!conditionsYes.any() && self->m_defaultState >= 0)
			{
				HEADLESS_ASSET_ERROR(("*** ASSET ERROR: you may not specify both a Default state and a Conditions=None state"));
				throw INI_INVALID_DATA;
			}
			if (doesStateExist(self->m_conditionStates, conditionsYes))
			{
				HEADLESS_ASSET_ERROR(("*** ASSET ERROR: duplicate condition states are not currently allowed"));
				throw INI_INVALID_DATA;
			}
			info.m_conditionsYesVec.clear();
			info.m_conditionsYesVec.push_back(conditionsYes);
		}
		break;
	}

	ini->initFromINI(&info, myFieldParse);

	if (info.m_modelName.isEmpty())
	{
		HEADLESS_ASSET_ERROR(("*** ASSET ERROR: you must specify a model name"));
		throw INI_INVALID_DATA;
	}
	else if (info.m_modelName.isNone())
		info.m_modelName.clear();

	if ((info.m_iniReadFlags & (1<<GOT_IDLE_ANIMS)) && (info.m_iniReadFlags & (1<<GOT_NONIDLE_ANIMS)))
	{
		HEADLESS_ASSET_ERROR(("*** ASSET ERROR: you should not specify both Animations and IdleAnimations for the same state"));
		throw INI_INVALID_DATA;
	}
	if ((info.m_iniReadFlags & (1<<GOT_IDLE_ANIMS)) && (info.m_mode != ANIM_MODE_ONCE && info.m_mode != ANIM_MODE_ONCE_BACKWARDS))
	{
		HEADLESS_ASSET_ERROR(("*** ASSET ERROR: Idle Anims should always use ONCE or ONCE_BACKWARDS"));
		throw INI_INVALID_DATA;
	}

	info.m_validStuff &= ~ModelConditionInfo::HAS_PROJECTILE_BONES;
	for (int wslot = 0; wslot < WEAPONSLOT_COUNT; ++wslot)
	{
		if (info.m_weaponProjectileLaunchBoneName[wslot].isNotEmpty())
		{
			info.m_validStuff |= ModelConditionInfo::HAS_PROJECTILE_BONES;
			break;
		}
	}

	if (cst == PARSE_TRANSITION)
	{
		if (info.m_iniReadFlags & (1<<GOT_IDLE_ANIMS))
		{
			HEADLESS_ASSET_ERROR(("*** ASSET ERROR: Transition States should not specify Idle anims"));
			throw INI_INVALID_DATA;
		}
		if (info.m_mode != ANIM_MODE_ONCE && info.m_mode != ANIM_MODE_ONCE_BACKWARDS)
		{
			HEADLESS_ASSET_ERROR(("*** ASSET ERROR: Transition States should always use ONCE or ONCE_BACKWARDS"));
			throw INI_INVALID_DATA;
		}
		if (info.m_transitionKey != NAMEKEY_INVALID || info.m_allowToFinishKey != NAMEKEY_INVALID)
		{
			HEADLESS_ASSET_ERROR(("*** ASSET ERROR: Transition States must not have transition keys or m_allowToFinishKey"));
			throw INI_INVALID_DATA;
		}
		self->m_transitionMap[info.m_transitionSig] = info;
	}
	else
		self->m_conditionStates.push_back(info);
}

void ModelDrawModuleData::validateStuffForTimeAndWeather(const Drawable *draw, Bool night, Bool snowy) const
{
	if (!isValidTimeToCalcLogicStuff())
		return;

	enum { NORMAL = 0x0001, NIGHT = 0x0002, SNOWY = 0x0004, NIGHT_SNOWY = 0x0008 };
	Int mode = night ? (snowy ? NIGHT_SNOWY : NIGHT) : (snowy ? SNOWY : NORMAL);
	if (m_validated & mode)
		return;
	m_validated |= mode;

	for (ModelConditionInfo &c : m_conditionStates)
	{
		if (!c.matchesMode(false, false) && !c.matchesMode(night, snowy))
			continue;
		c.validateStuff(nullptr, draw->getScale(), m_extraPublicBones);
	}

	for (TransitionMap::iterator t_it = m_transitionMap.begin(); t_it != m_transitionMap.end(); ++t_it)
	{
		NameKeyType src = recoverSrcState(t_it->first);
		NameKeyType dst = recoverDstState(t_it->first);
		Bool a = false;
		Bool b = false;
		for (const ModelConditionInfo &c : m_conditionStates)
		{
			if (!a && c.m_transitionKey == src && c.matchesMode(night, snowy))
				a = true;
			if (!b && c.m_transitionKey == dst && c.matchesMode(night, snowy))
				b = true;
		}
		if (a && b)
			t_it->second.validateStuff(nullptr, draw->getScale(), m_extraPublicBones);
	}
}

const Vector3 *ModelDrawModuleData::getAttachToDrawableBoneOffset(const Drawable *draw) const
{
	if (m_attachToDrawableBone.isEmpty())
		return nullptr;
	if (!m_attachToDrawableBoneOffsetValid)
	{
		Matrix3D boneMtx;
		if (draw->getPristineBonePositions(m_attachToDrawableBone.str(), 0, nullptr, &boneMtx, 1) == 1)
			m_attachToDrawableBoneOffset = boneMtx.Get_Translation();
		else
		{
			m_attachToDrawableBoneOffset.X = 0;
			m_attachToDrawableBoneOffset.Y = 0;
			m_attachToDrawableBoneOffset.Z = 0;
		}
		m_attachToDrawableBoneOffsetValid = true;
	}
	return &m_attachToDrawableBoneOffset;
}

//=================================================================================================
// The module: W3DModelDraw's logic-visible state and queries.
//=================================================================================================
namespace {

const UnsignedInt NO_NEXT_DURATION = 0xffffffff;

Bool turretNamesDiffer(const ModelConditionInfo *a, const ModelConditionInfo *b)
{
	if (!(a->m_validStuff & ModelConditionInfo::TURRETS_VALID) || !(b->m_validStuff & ModelConditionInfo::TURRETS_VALID))
		return true;
	for (int i = 0; i < MAX_TURRETS; ++i)
		if (a->m_turrets[i].m_turretAngleNameKey != b->m_turrets[i].m_turretAngleNameKey ||
				a->m_turrets[i].m_turretPitchNameKey != b->m_turrets[i].m_turretPitchNameKey)
			return true;
	return false;
}

// W3DModelDraw's isAnimationComplete: true unless the render object is an HLod
// whose ONCE animation is not on its last frame.
Bool isAnimationComplete(const w3d::Model *r)
{
	if (r && r->isHLod())
		return r->isAnimationComplete();
	return true;
}

} // namespace

class ModelDraw : public DrawModule, public ObjectDrawInterface
{
	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( ModelDraw, "W3DModelDraw" )

public:
	ModelDraw(Thing *thing, const ModuleData *moduleData);

	virtual NameKeyType getModuleNameKey() const override;

	virtual void doDrawModule(const Matrix3D *transformMtx) override;
	virtual void setShadowsEnabled(Bool) override {}
	virtual void releaseShadows() override {}
	virtual void allocateShadows() override {}
	virtual void setFullyObscuredByShroud(Bool) override {}
	virtual void reactToTransformChange(const Matrix3D *oldMtx, const Coord3D *oldPos, Real oldAngle) override;
	virtual void reactToGeometryChange() override {}
	virtual void onDrawableBoundToObject() override;

	virtual ObjectDrawInterface *getObjectDrawInterface() override { return this; }
	virtual const ObjectDrawInterface *getObjectDrawInterface() const override { return this; }

	// ObjectDrawInterface.
	virtual Bool clientOnly_getRenderObjInfo(Coord3D *, Real *, Matrix3D *) const override { return false; }
	virtual Bool clientOnly_getRenderObjBoundBox(OBBoxClass *) const override { return false; }
	virtual Bool clientOnly_getRenderObjBoneTransform(const AsciiString &boneName, Matrix3D *set_tm) const override;
	virtual Int getPristineBonePositionsForConditionState(const ModelConditionFlags &condition, const char *boneNamePrefix, Int startIndex, Coord3D *positions, Matrix3D *transforms, Int maxBones) const override;
	virtual Int getCurrentBonePositions(const char *boneNamePrefix, Int startIndex, Coord3D *positions, Matrix3D *transforms, Int maxBones) const override;
	virtual Bool getCurrentWorldspaceClientBonePositions(const char *boneName, Matrix3D &transform) const override;
	virtual Bool getProjectileLaunchOffset(const ModelConditionFlags &condition, WeaponSlotType wslot, Int specificBarrelToUse, Matrix3D *launchPos, WhichTurretType tur, Coord3D *turretRotPos, Coord3D *turretPitchPos) const override;
	virtual void updateProjectileClipStatus(UnsignedInt, UnsignedInt, WeaponSlotType) override {}
	virtual void updateDrawModuleSupplyStatus(Int, Int) override {}
	virtual void notifyDrawModuleDependencyCleared() override {}
	virtual void setHidden(Bool) override {}
	virtual void replaceModelConditionState(const ModelConditionFlags &c) override;
	virtual void replaceIndicatorColor(Color) override {}
	// W3DModelDraw does the fire FX only from a valid state with barrels (client
	// effects); headless none are shown, so the drawable's position is used as
	// when it returns false.
	virtual Bool handleWeaponFireFX(WeaponSlotType, Int, const FXList *, Real, const Coord3D *, Real) override { return false; }
	virtual Int getBarrelCount(WeaponSlotType wslot) const override;
	virtual void setSelectable(Bool) override {}
	virtual void setAnimationLoopDuration(UnsignedInt numFrames) override;
	virtual void setAnimationCompletionTime(UnsignedInt numFrames) override;
	virtual Bool updateBonesForClientParticleSystems() override { return false; }
	virtual void setAnimationFrame(int frame) override;
	virtual void setPauseAnimation(Bool pauseAnim) override;
	virtual void updateSubObjects() override {}
	virtual void showSubObject(const AsciiString &, Bool) override {}

protected:
	virtual void crc(Xfer *xfer) override { DrawModule::crc(xfer); }
	// The W3D module's layout (batch 46), so that a Windows build and the native
	// client load a headless save, and the headless engine loads theirs: the
	// version of each W3D class between the module and W3DModelDraw (W3DTankDraw,
	// W3DOverlordTankDraw, ...: 1 each), W3DModelDraw's (2), the base module,
	// then W3DModelDraw's fields: the weapon recoil per slot, the sub-objects
	// shown or hidden, the animation's frame, and W3DDependencyModelDraw's flag
	// last. Headless there is no render object, so none of them is kept: they
	// are written empty (no recoil, no sub-object, no animation; the dependency
	// not cleared), and read and dropped (W3DModelDraw restores them only into
	// its render object).
	virtual void xfer(Xfer *xfer) override;
	virtual void loadPostProcess() override { DrawModule::loadPostProcess(); }

private:
	const ModelDrawModuleData *data() const { return static_cast<const ModelDrawModuleData *>(getModuleData()); }
	const ModelConditionInfo *findBestInfo(const ModelConditionFlags &c) const { return data()->findBestInfo(c); }
	const ModelConditionInfo *findTransitionForSig(TransitionSig sig) const;
	void setModelState(const ModelConditionInfo *newState);
	void adjustAnimation(const ModelConditionInfo *prevState, Real prevAnimFraction);
	Real getCurrentAnimFraction() const;
	void adjustTransformMtx(Matrix3D &mtx) const;
	Bool setCurAnimDurationInMsec(Real desiredDurationInMsec);
	Real getCurAnimDistanceCovered() const;
	void adjustAnimSpeedToMovementSpeed();

	const ModelConditionInfo *m_curState;
	const ModelConditionInfo *m_nextState;
	UnsignedInt m_nextStateAnimLoopDuration;
	Int m_whichAnimInCurState;
	Int m_animationMode;
	Bool m_pauseAnimation;
	std::unique_ptr<w3d::Model> m_renderObject;
};

ModelDraw::ModelDraw(Thing *thing, const ModuleData *moduleData) : DrawModule(thing, moduleData),
	m_curState(nullptr),
	m_nextState(nullptr),
	m_nextStateAnimLoopDuration(NO_NEXT_DURATION),
	m_whichAnimInCurState(-1),
	m_animationMode(ANIM_MODE_LOOP),
	m_pauseAnimation(false)
{
	data()->validateStuffForTimeAndWeather(getDrawable(),
		TheGlobalData->m_timeOfDay == TIME_OF_DAY_NIGHT,
		TheGlobalData->m_weather == WEATHER_SNOWY);

	ModelConditionFlags emptyFlags;
	const ModelConditionInfo *info = findBestInfo(emptyFlags);
	if (!info)
	{
		HEADLESS_ASSET_ERROR(("*** ASSET ERROR: all draw modules must have an IDLE state"));
		throw INI_INVALID_DATA;
	}
	setModelState(info);
}

ModelDraw::~ModelDraw()
{
}

namespace {

// The W3D classes between a W3D model draw module and W3DModelDraw, each with
// its own xfer version (1) before its base's (W3DDevice/.../Draw/*.cpp).
int w3dSubclassVersions(const char *name)
{
	if (strcmp(name, "W3DModelDraw") == 0)
		return 0;
	if (strcmp(name, "W3DOverlordTankDraw") == 0 || strcmp(name, "W3DOverlordTruckDraw") == 0 || strcmp(name, "W3DPoliceCarDraw") == 0)
		return 2;	// W3DTankDraw or W3DTruckDraw, then W3DModelDraw
	return 1;
}

} // namespace

void ModelDraw::xfer(Xfer *xfer)
{
	const char *name = modelDrawModuleName(data()->m_nameIndex);
	for (int i = w3dSubclassVersions(name); i > 0; --i)
	{
		XferVersion subclassVersion = 1;
		xfer->xferVersion(&subclassVersion, 1);
	}
	XferVersion version = 2;
	xfer->xferVersion(&version, 2);
	DrawModule::xfer(xfer);
	// W3DModelDraw: the weapon recoil per slot (a count, then a state, a shift and a rate each).
	for (Int slot = 0; slot < WEAPONSLOT_COUNT; ++slot)
	{
		UnsignedByte recoils = 0;
		xfer->xferUnsignedByte(&recoils);
		for (UnsignedByte i = 0; i < recoils; ++i)
		{
			Int state = 0;	// WeaponRecoilInfo::RecoilState, an enum (4 bytes)
			Real shift = 0.0f, rate = 0.0f;
			xfer->xferUser(&state, sizeof(state));
			xfer->xferReal(&shift);
			xfer->xferReal(&rate);
		}
	}
	// The sub-objects shown or hidden (a count, then a name and a flag each).
	UnsignedByte subObjects = 0;
	xfer->xferUnsignedByte(&subObjects);
	for (UnsignedByte i = 0; i < subObjects; ++i)
	{
		AsciiString subObject;
		Bool hide = FALSE;
		xfer->xferAsciiString(&subObject);
		xfer->xferBool(&hide);
	}
	// The animation (version 2): whether there is one, then its mode and frame fraction.
	if (version >= 2)
	{
		Bool present = FALSE;
		xfer->xferBool(&present);
		if (present)
		{
			Int mode = 0;
			Real fraction = 0.0f;
			xfer->xferInt(&mode);
			xfer->xferReal(&fraction);
		}
	}
	if (strcmp(name, "W3DDependencyModelDraw") == 0)
	{
		Bool dependencyCleared = FALSE;
		xfer->xferBool(&dependencyCleared);
	}
}

NameKeyType ModelDraw::getModuleNameKey() const
{
	return NAMEKEY(modelDrawModuleName(data()->m_nameIndex));
}

void ModelDraw::onDrawableBoundToObject()
{
	data()->validateStuffForTimeAndWeather(getDrawable(),
		TheGlobalData->m_timeOfDay == TIME_OF_DAY_NIGHT,
		TheGlobalData->m_weather == WEATHER_SNOWY);
}

const ModelConditionInfo *ModelDraw::findTransitionForSig(TransitionSig sig) const
{
	const TransitionMap &transitionMap = data()->m_transitionMap;
	TransitionMap::const_iterator it = transitionMap.find(sig);
	return it != transitionMap.end() ? &(*it).second : nullptr;
}

void ModelDraw::adjustTransformMtx(Matrix3D &mtx) const
{
	const Vector3 *offset = data()->getAttachToDrawableBoneOffset(getDrawable());
	if (offset)
	{
		Vector3 tmp = mtx.Rotate_Vector(*offset);
		mtx.Adjust_X_Translation(tmp.X);
		mtx.Adjust_Y_Translation(tmp.Y);
		mtx.Adjust_Z_Translation(tmp.Z);
	}
	if (m_curState->m_flags & (1<<ADJUST_HEIGHT_BY_CONSTRUCTION_PERCENT))
	{
		const Object *obj = getDrawable()->getObject();
		if (obj)
		{
			Real pct = obj->getConstructionPercent();
			if (pct >= 0.0f)
			{
				Real height = obj->getGeometryInfo().getMaxHeightAbovePosition();
				mtx.Translate_Z(-height + (height * pct / 100.0f));
			}
		}
	}
}

void ModelDraw::reactToTransformChange(const Matrix3D *, const Coord3D *, Real)
{
	if (m_renderObject)
	{
		Matrix3D mtx = *getDrawable()->getTransformMatrix();
		adjustTransformMtx(mtx);
		m_renderObject->setTransform(mtx);
	}
}

Real ModelDraw::getCurrentAnimFraction() const
{
	if (m_curState != nullptr && isAnyMaintainFrameFlagSet(m_curState->m_flags) &&
			m_renderObject != nullptr && m_renderObject->isHLod())
	{
		Real framenum = 0.0f;
		Int mode = 0, numFrames = 0;
		m_renderObject->peekAnimation(framenum, numFrames, mode);
		if (framenum < 0.0)
			return 0.0;
		else if (framenum >= numFrames)
			return 1.0;
		else
			return (Real)framenum / ((Real)numFrames - 1);
	}
	return -1.0;
}

void ModelDraw::adjustAnimation(const ModelConditionInfo *prevState, Real prevAnimFraction)
{
	if (!m_curState)
		return;
	Int numAnims = (Int)m_curState->m_animations.size();
	if (numAnims > 0)
	{
		if (numAnims == 1)
			m_whichAnimInCurState = 0;
		else if (prevState == m_curState)
		{
			Int animToAvoid = m_whichAnimInCurState;
			while (m_whichAnimInCurState == animToAvoid)
				m_whichAnimInCurState = GameClientRandomValue(0, numAnims-1);
		}
		else
			m_whichAnimInCurState = GameClientRandomValue(0, numAnims-1);

		const AnimationInfo &animInfo = m_curState->m_animations[m_whichAnimInCurState];
		if (m_renderObject)
		{
			HAnimClass *animHandle = animInfo.getAnimHandle();
			if (animHandle)
			{
				Int startFrame = 0;
				if (m_curState->m_mode == ANIM_MODE_ONCE_BACKWARDS || m_curState->m_mode == ANIM_MODE_LOOP_BACKWARDS)
					startFrame = animHandle->Get_Num_Frames()-1;
				if (testFlagBit(m_curState->m_flags, RANDOMIZE_START_FRAME))
					startFrame = GameClientRandomValue(0, animHandle->Get_Num_Frames()-1);
				else if (testFlagBit(m_curState->m_flags, START_FRAME_FIRST))
					startFrame = 0;
				else if (testFlagBit(m_curState->m_flags, START_FRAME_LAST))
					startFrame = animHandle->Get_Num_Frames()-1;
				else if (isAnyMaintainFrameFlagSet(m_curState->m_flags) && prevState && prevState != m_curState &&
						isAnyMaintainFrameFlagSet(prevState->m_flags) &&
						isCommonMaintainFrameFlagSet(m_curState->m_flags, prevState->m_flags) &&
						prevAnimFraction >= 0.0)
					startFrame = REAL_TO_INT(prevAnimFraction * animHandle->Get_Num_Frames()-1);

				// Only HLods animate (RenderObjClass::Set_Animation does nothing); for
				// them W3DModelDraw draws a speed factor from the client's random values.
				if (m_renderObject->isHLod())
				{
					m_renderObject->setAnimation(animHandle, (Real)startFrame, m_curState->m_mode);
					Real factor = GameClientRandomValueReal(m_curState->m_animMinSpeedFactor, m_curState->m_animMaxSpeedFactor);
					m_renderObject->setAnimationFrameRateMultiplier(factor);
				}
				animHandle->Release_Ref();
			}
		}
	}
	else
		m_whichAnimInCurState = -1;
}

void ModelDraw::setModelState(const ModelConditionInfo *newState)
{
	DEBUG_ASSERTCRASH(newState, ("invalid state in W3DModelDraw::setModelState"));
	const ModelConditionInfo *nextState = nullptr;
	if (m_curState != nullptr && newState != nullptr)
	{
		if ((m_curState == newState && m_nextState == nullptr) || (m_curState != nullptr && m_nextState == newState))
			return;
		else if (newState != m_curState && newState->m_allowToFinishKey != NAMEKEY_INVALID &&
				newState->m_allowToFinishKey == m_curState->m_transitionKey && m_renderObject &&
				!isAnimationComplete(m_renderObject.get()))
		{
			m_nextState = newState;
			m_nextStateAnimLoopDuration = NO_NEXT_DURATION;
			return;
		}
		else if (newState != m_curState && m_curState->m_transitionKey != NAMEKEY_INVALID &&
				newState->m_transitionKey != NAMEKEY_INVALID)
		{
			TransitionSig sig = buildTransitionSig(m_curState->m_transitionKey, newState->m_transitionKey);
			const ModelConditionInfo *transState = findTransitionForSig(sig);
			if (transState != nullptr)
			{
				nextState = newState;
				newState = transState;
			}
		}
	}

	Real prevAnimFraction = getCurrentAnimFraction();

	if (m_curState == nullptr || newState->m_modelName != m_curState->m_modelName || turretNamesDiffer(newState, m_curState))
	{
		// nukeCurrentRender: the new render object takes the old one's transform.
		Matrix3D transform = m_renderObject ? m_renderObject->getTransform() : *getDrawable()->getTransformMatrix();
		m_pauseAnimation = false;
		m_renderObject.reset();
		if (!newState->m_modelName.isEmpty())
		{
			m_renderObject = w3d::Model::create(newState->m_modelName.str(), getDrawable()->getScale());
			HEADLESS_ASSET_CHECK(m_renderObject, ("*** ASSET ERROR: Model %s not found!", newState->m_modelName.str()));
		}
		newState->validateStuff(m_renderObject.get(), getDrawable()->getScale(), data()->m_extraPublicBones);
		if (m_renderObject)
			m_renderObject->setTransform(transform);
	}
	else
	{
		newState->validateStuff(m_renderObject.get(), getDrawable()->getScale(), data()->m_extraPublicBones);
	}

	const ModelConditionInfo *prevState = m_curState;
	m_curState = newState;
	m_nextState = nextState;
	m_nextStateAnimLoopDuration = NO_NEXT_DURATION;
	adjustAnimation(prevState, prevAnimFraction);
}

void ModelDraw::replaceModelConditionState(const ModelConditionFlags &c)
{
	const ModelConditionInfo *info = findBestInfo(c);
	if (info)
		setModelState(info);
}

Int ModelDraw::getBarrelCount(WeaponSlotType wslot) const
{
	return (m_curState && (m_curState->m_validStuff & ModelConditionInfo::BARRELS_VALID)) ?
		(Int)m_curState->m_weaponBarrelInfoVec[wslot].size() : 0;
}

Bool ModelDraw::getProjectileLaunchOffset(const ModelConditionFlags &condition, WeaponSlotType wslot, Int specificBarrelToUse,
	Matrix3D *launchPos, WhichTurretType tur, Coord3D *turretRotPos, Coord3D *turretPitchPos) const
{
	const ModelConditionInfo *stateToUse = findBestInfo(condition);
	if (!stateToUse)
		return false;

	const ModelDrawModuleData *d = data();
	stateToUse->validateStuff(nullptr, getDrawable()->getScale(), d->m_extraPublicBones);

	DEBUG_ASSERTCRASH(stateToUse->m_transitionSig == NO_TRANSITION,
		("It is never legal to getProjectileLaunchOffset from a Transition state (they vary on a per-client basis)... however, we can fix this (see srj)\n"));
	DEBUG_ASSERTCRASH(specificBarrelToUse >= 0, ("specificBarrelToUse should now always be explicit"));

	const ModelConditionInfo::WeaponBarrelInfoVec &wbvec = stateToUse->m_weaponBarrelInfoVec[wslot];
	if (wbvec.empty())
		launchPos = nullptr;
	else
	{
		if (specificBarrelToUse < 0 || specificBarrelToUse >= (Int)wbvec.size())
			specificBarrelToUse = 0;
		if (launchPos)
		{
			*launchPos = wbvec[specificBarrelToUse].m_projectileOffsetMtx;
			if (tur != TURRET_INVALID)
			{
				launchPos->Pre_Rotate_Z(stateToUse->m_turrets[tur].m_turretArtAngle);
				launchPos->Pre_Rotate_Y(-stateToUse->m_turrets[tur].m_turretArtPitch);
			}
		}
	}

	if (turretRotPos)
		turretRotPos->zero();
	if (turretPitchPos)
		turretPitchPos->zero();

	if (tur != TURRET_INVALID)
	{
		const Vector3 *offset = d->getAttachToDrawableBoneOffset(getDrawable());
		const ModelConditionInfo::TurretInfo &turInfo = stateToUse->m_turrets[tur];
		if (turretRotPos)
		{
			if (turInfo.m_turretAngleNameKey != NAMEKEY_INVALID && !stateToUse->findPristineBonePos(turInfo.m_turretAngleNameKey, *turretRotPos))
			{
				HEADLESS_ASSET_ERROR(("*** ASSET ERROR: TurretBone %s not found!",KEYNAME(turInfo.m_turretAngleNameKey).str()));
			}
			if (offset)
			{
				turretRotPos->x += offset->X;
				turretRotPos->y += offset->Y;
				turretRotPos->z += offset->Z;
			}
		}
		if (turretPitchPos)
		{
			if (turInfo.m_turretPitchNameKey != NAMEKEY_INVALID && !stateToUse->findPristineBonePos(turInfo.m_turretPitchNameKey, *turretPitchPos))
			{
				HEADLESS_ASSET_ERROR(("*** ASSET ERROR: TurretBone %s not found!",KEYNAME(turInfo.m_turretPitchNameKey).str()));
			}
			if (offset)
			{
				turretPitchPos->x += offset->X;
				turretPitchPos->y += offset->Y;
				turretPitchPos->z += offset->Z;
			}
		}
	}
	return launchPos != nullptr;
}

Int ModelDraw::getPristineBonePositionsForConditionState(const ModelConditionFlags &condition, const char *boneNamePrefix,
	Int startIndex, Coord3D *positions, Matrix3D *transforms, Int maxBones) const
{
	const ModelConditionInfo *stateToUse = findBestInfo(condition);
	if (!stateToUse)
		return 0;

	stateToUse->validateStuff(stateToUse == m_curState ? m_renderObject.get() : nullptr,
		getDrawable()->getScale(), data()->m_extraPublicBones);

	const int MAX_BONE_GET = 64;
	Matrix3D tmpMtx[MAX_BONE_GET];
	if (maxBones > MAX_BONE_GET)
		maxBones = MAX_BONE_GET;
	if (transforms == nullptr)
		transforms = tmpMtx;

	Int posCount = 0;
	Int endIndex = (startIndex == 0) ? 0 : 99;
	char buffer[256];
	Int i = startIndex;
	for (; i <= endIndex; ++i)
	{
		if (i == 0)
			strlcpy(buffer, boneNamePrefix, ARRAY_SIZE(buffer));
		else
			snprintf(buffer, ARRAY_SIZE(buffer), "%s%02d", boneNamePrefix, i);
		for (char *c = buffer; c && *c; ++c)
			*c = tolower(*c);

		const Matrix3D *mtx = stateToUse->findPristineBone(NAMEKEY(buffer), nullptr);
		if (mtx)
			transforms[posCount] = *mtx;
		else
		{
			const Object *obj = getDrawable()->getObject();
			if (obj)
				transforms[posCount] = *obj->getTransformMatrix();
			else
				transforms[posCount].Make_Identity();
			break;
		}
		++posCount;
		if (posCount >= maxBones)
			break;
	}

	if (positions && transforms)
	{
		for (i = 0; i < posCount; ++i)
		{
			Vector3 pos = transforms[i].Get_Translation();
			positions[i].x = pos.X;
			positions[i].y = pos.Y;
			positions[i].z = pos.Z;
		}
	}
	return posCount;
}

Bool ModelDraw::clientOnly_getRenderObjBoneTransform(const AsciiString &boneName, Matrix3D *set_tm) const
{
	if (!m_renderObject)
		return false;
	int idx = m_renderObject->getBoneIndex(boneName.str());
	if (idx == 0)
	{
		set_tm->Make_Identity();
		return false;
	}
	*set_tm = m_renderObject->getBoneTransform(idx);
	return true;
}

Bool ModelDraw::getCurrentWorldspaceClientBonePositions(const char *boneName, Matrix3D &transform) const
{
	if (!m_renderObject)
		return false;
	Int boneIndex = m_renderObject->getBoneIndex(boneName);
	if (boneIndex == 0)
		return false;
	transform = m_renderObject->getBoneTransform(boneIndex);
	return true;
}

Int ModelDraw::getCurrentBonePositions(const char *boneNamePrefix, Int startIndex, Coord3D *positions, Matrix3D *transforms, Int maxBones) const
{
	const int MAX_BONE_GET = 64;
	Matrix3D tmpMtx[MAX_BONE_GET];
	if (maxBones > MAX_BONE_GET)
		maxBones = MAX_BONE_GET;
	if (transforms == nullptr)
		transforms = tmpMtx;
	if (!m_renderObject)
		return 0;

	// DO_INV: the bones in model space through the transform's inverse.
	Matrix3D originalTransform = m_renderObject->getTransform();
	Matrix3D inverse;
	originalTransform.Get_Orthogonal_Inverse(inverse);
	inverse.Scale(getDrawable()->getScale());

	Int posCount = 0;
	Int endIndex = (startIndex == 0) ? 0 : 99;
	char buffer[256];
	Int i = startIndex;
	for (; i <= endIndex; ++i)
	{
		if (i == 0)
			strlcpy(buffer, boneNamePrefix, ARRAY_SIZE(buffer));
		else
			snprintf(buffer, ARRAY_SIZE(buffer), "%s%02d", boneNamePrefix, i);
		Int boneIndex = m_renderObject->getBoneIndex(buffer);
		if (boneIndex == 0)
			break;
		transforms[posCount] = m_renderObject->getBoneTransform(boneIndex);
		transforms[posCount].preMul(inverse);
		++posCount;
		if (posCount >= maxBones)
			break;
	}

	if (positions && transforms)
	{
		for (i = 0; i < posCount; ++i)
		{
			Vector3 pos = transforms[i].Get_Translation();
			positions[i].x = pos.X;
			positions[i].y = pos.Y;
			positions[i].z = pos.Z;
		}
	}
	return posCount;
}

void ModelDraw::setAnimationLoopDuration(UnsignedInt numFrames)
{
	m_nextStateAnimLoopDuration = NO_NEXT_DURATION;
	Real desiredDurationInMsec = ceilf(numFrames * MSEC_PER_LOGICFRAME_REAL);
	setCurAnimDurationInMsec(desiredDurationInMsec);
}

Bool ModelDraw::setCurAnimDurationInMsec(Real desiredDurationInMsec)
{
	if (m_renderObject && m_renderObject->isHLod())
	{
		Real frame = 0.0f;
		Int numFrames = 0, mode = 0;
		HAnimClass *anim = m_renderObject->peekAnimation(frame, numFrames, mode);
		if (anim)
		{
			Real naturalDurationInMsec = anim->Get_Num_Frames() * 1000.0f / anim->Get_Frame_Rate();
			if (naturalDurationInMsec > 0.0f && desiredDurationInMsec > 0.0f)
			{
				Real multiplier = naturalDurationInMsec / desiredDurationInMsec;
				m_renderObject->setAnimationFrameRateMultiplier(multiplier);
				return true;
			}
		}
	}
	return false;
}

Real ModelDraw::getCurAnimDistanceCovered() const
{
	if (m_curState != nullptr && m_whichAnimInCurState >= 0)
		return m_curState->m_animations[m_whichAnimInCurState].getDistanceCovered();
	return 0.0f;
}

void ModelDraw::adjustAnimSpeedToMovementSpeed()
{
	Real dist = getCurAnimDistanceCovered();
	if (dist > 0.0f)
	{
		const Object *obj = getDrawable()->getObject();
		if (obj)
		{
			const PhysicsBehavior *physics = obj->getPhysics();
			if (physics)
			{
				Real speed = physics->getVelocityMagnitude();
				if (speed > 0.0f)
				{
					Real desiredDurationInMsec = dist / speed * MSEC_PER_LOGICFRAME_REAL;
					setCurAnimDurationInMsec(desiredDurationInMsec);
				}
			}
		}
	}
}

// W3DModelDraw::doDrawModule's animation state: pausing while the drawable
// should not animate (AnimationsRequirePower, Drawable::getShouldAnimate);
// once the render object's animation is complete, a queued state (the state
// after a transition, or one that waited for an allowed-to-finish animation)
// becomes the current one and an idle or RESTART_ANIM_WHEN_COMPLETE animation
// starts over; the animation rate follows the movement speed. Then the
// animation progresses by the logic time (w3d::logicTime), as rendering the
// frame (Update_Sub_Object_Transforms) does on Windows after doDrawModule. The
// rest of doDrawModule (instance scale, the transform, client turrets,
// particle bones, recoil) is client presentation. Nothing calls this in the
// headless engine, as nothing draws drawables under -headless on Windows.
void ModelDraw::doDrawModule(const Matrix3D *)
{
	setPauseAnimation(!getDrawable()->getShouldAnimate(data()->m_animationsRequirePower));

	if (isAnimationComplete(m_renderObject.get()))
	{
		if (m_curState != nullptr && m_nextState != nullptr)
		{
			const ModelConditionInfo *nextState = m_nextState;
			UnsignedInt nextDuration = m_nextStateAnimLoopDuration;
			m_nextState = nullptr;
			m_nextStateAnimLoopDuration = NO_NEXT_DURATION;
			setModelState(nextState);
			if (nextDuration != NO_NEXT_DURATION)
				setAnimationLoopDuration(nextDuration);
		}

		if (m_renderObject && m_curState != nullptr && m_whichAnimInCurState != -1)
		{
			if (m_curState->m_animations[m_whichAnimInCurState].isIdleAnim())
				adjustAnimation(m_curState, -1.0);
			else if (testFlagBit(m_curState->m_flags, RESTART_ANIM_WHEN_COMPLETE))
				adjustAnimation(m_curState, -1.0);
		}
	}

	adjustAnimSpeedToMovementSpeed();

	if (m_renderObject)
		m_renderObject->progressAnimation();
}

void ModelDraw::setAnimationCompletionTime(UnsignedInt numFrames)
{
	if (m_curState != nullptr && m_curState->m_transitionSig != NO_TRANSITION && m_curState->m_animations.size() > 0 &&
			m_nextState != nullptr && m_nextState->m_transitionSig == NO_TRANSITION && m_nextState->m_animations.size() > 0)
	{
		const Real t1 = m_curState->m_animations.front().getNaturalDurationInMsec();
		const Real t2 = m_nextState->m_animations.front().getNaturalDurationInMsec();
		UnsignedInt transTime = REAL_TO_INT_FLOOR((numFrames * t1) / (t1 + t2));
		setAnimationLoopDuration(transTime);
		m_nextStateAnimLoopDuration = numFrames - transTime;
	}
	else
		setAnimationLoopDuration(numFrames);
}

void ModelDraw::setAnimationFrame(int frame)
{
	if (m_renderObject && m_whichAnimInCurState >= 0)
	{
		const AnimationInfo &animInfo = m_curState->m_animations[m_whichAnimInCurState];
		HAnimClass *animHandle = animInfo.getAnimHandle();
		// RenderObjClass::Set_Animation(motion, frame): ANIM_MODE_MANUAL; only HLods animate.
		if (m_renderObject->isHLod())
			m_renderObject->setAnimation(animHandle, (Real)frame, ANIM_MODE_MANUAL);
		if (animHandle)
			animHandle->Release_Ref();
	}
}

void ModelDraw::setPauseAnimation(Bool pauseAnim)
{
	if (m_pauseAnimation == pauseAnim)
		return;
	m_pauseAnimation = pauseAnim;
	if (m_renderObject && m_renderObject->isHLod())
	{
		Real framenum = 0.0f;
		Int mode = 0, numFrames = 0;
		HAnimClass *anim = m_renderObject->peekAnimation(framenum, numFrames, mode);
		if (anim)
		{
			anim->Add_Ref();
			if (m_pauseAnimation)
			{
				m_animationMode = mode;
				m_renderObject->setAnimation(anim, framenum, ANIM_MODE_MANUAL);
			}
			else
				m_renderObject->setAnimation(anim, framenum, m_animationMode);
			anim->Release_Ref();
		}
	}
}

//-------------------------------------------------------------------------------------------------
Module *createModelDraw(Thing *thing, const ModuleData *moduleData)
{
	return newInstance(ModelDraw)(thing, moduleData);
}

ModuleData *createModelDrawData(INI *ini, Int nameIndex, Bool science)
{
	ModelDrawModuleData *data = MSGNEW("AllModuleData") ModelDrawModuleData;
	data->m_nameIndex = nameIndex;
	if (ini)
		ini->initFromINIMultiProc(data, science ? ModelDrawModuleData::buildScienceFieldParse : ModelDrawModuleData::buildFieldParse);
	return data;
}

} // namespace headless
