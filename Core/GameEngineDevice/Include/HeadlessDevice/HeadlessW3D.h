// The W3D model data game logic reads, without a renderer (headless device
// layer). Game logic asks a drawable's W3D draw module for bone positions:
// projectile launch bones, turret pivots, dock and exit points, ...; the W3D
// device answers from the model's render object (an HLodClass with an
// HTreeClass), so on Windows -headless those answers come from the .w3d files.
//
// Natively the renderer's classes do not build, but the hierarchy code does:
// WW3D2's HTreeClass, its animations (HRawAnimClass, HCompressedAnimClass and
// their motion channels) and the tree and animation managers are compiled
// unchanged and do the same arithmetic. What stands in for the renderer is
// small: WW3DAssetManager's loading of hierarchies and animations (defined
// natively in HeadlessW3D.cpp, as assetmgr.cpp is renderer code), a table of
// the render object prototypes a .w3d file declares (names, and for an HLod its
// tree and sub-objects), and Model, which answers the RenderObjClass / HLodClass
// questions W3DModelDraw asks (Get_Bone_Index, Get_Bone_Transform,
// Get_Sub_Object_By_Name, ...) the way HLodClass and Animatable3DObjClass do.
// Files are found by W3DFileSystem (compiled unchanged), as on Windows.
#pragma once

#include "Lib/BaseType.h"
#include "WWMath/matrix3d.h"
#include "WWMath/vector3.h"

#include <memory>
#include <string>
#include <vector>

class HAnimClass;
class HTreeClass;

namespace headless {

namespace w3d {

// Creates TheW3DFileSystem and the asset manager (as W3DDisplay::init does);
// the file systems must exist. shutdown() frees them.
void init();
void shutdown();
Bool isInitialized();

// A mesh prototype's vertex positions (MeshModelClass::Get_Vertex_Array), loaded
// on demand; null if no mesh of that name exists.
const std::vector<Vector3> *meshVertices(const char *name);

// WW3DAssetManager::Get_HAnim (an added reference, or null).
HAnimClass *getAnimation(const char *name);

// Statistics for the driver's report.
struct Stats
{
	Int filesLoaded = 0;
	Int modelsCreated = 0;
	Int modelsMissing = 0;
	std::vector<std::string> missingNames;	///< the distinct names behind modelsMissing, in first-seen order
	std::vector<std::string> assetErrors;	///< the distinct "*** ASSET ERROR" messages (recordAssetError)
	Int subObjectLodIndexBeyondLod0 = 0; ///< findSingleSubObj's Get_Sub_Object_Bone_Index(0, i) past LOD 0
};
const Stats &stats();
// HeadlessModelDraw's asset checks: each distinct message, in every build.
void recordAssetError(const std::string &message);

// WW3D::Get_Logic_Time_Milliseconds, which animations progress by. Nothing
// advances it in the headless engine (Windows advances it in W3DDisplay::draw,
// which -headless does not reach for drawables), so it stays 0 unless a caller
// (a test) sets it.
Real logicTime();
void setLogicTime(Real milliseconds);

struct SubObject
{
	std::string name;	///< the prototype's name ("CONTAINER.MESH")
	Int boneIndex = 0;	///< after HLodClass::Add_Lod_Model's range check
	Int fileBoneIndex = 0;	///< as the HLod definition gives it
};

// An instance of a render object: what W3DAssetManager::Create_Render_Obj
// returns, reduced to what bone queries need.
class Model
{
public:
	// W3DAssetManager::Create_Render_Obj(name, scale, 0): the prototype (loaded
	// on demand), scaled by HLodClass::Scale when the scale differs from 1 by
	// more than 0.01. Null when no prototype of that name exists.
	static std::unique_ptr<Model> create(const char *name, Real scale);
	~Model();

	Bool isHLod() const { return m_tree != nullptr; }
	const std::string &name() const { return m_name; }

	// RenderObjClass / Animatable3DObjClass.
	const Matrix3D &getTransform() const { return m_transform; }
	void setTransform(const Matrix3D &m) { m_transform = m; m_valid = false; }
	Int getBoneIndex(const char *name) const;
	const Matrix3D &getBoneTransform(Int index);
	// Set_Animation(anim, frame, mode); null: the base pose.
	void setAnimation(HAnimClass *anim, Real frame, Int mode);
	HAnimClass *peekAnimation(Real &frame, Int &numFrames, Int &mode) const;
	Bool isAnimationComplete() const;
	// Set_Animation_Frame_Rate_Multiplier.
	void setAnimationFrameRateMultiplier(Real multiplier) { m_frameRateMultiplier = multiplier; }
	Real getAnimationFrameRateMultiplier() const { return m_frameRateMultiplier; }
	// Single_Anim_Progress, which Update_Sub_Object_Transforms runs for an animation
	// not in ANIM_MODE_MANUAL: the frame moves on by the logic time (logicTime())
	// since the last progress, by Compute_Current_Frame's rules for each mode.
	void progressAnimation();

	// HLodClass sub-objects: every LOD's models in LOD order, then the aggregates.
	Int numSubObjects() const;
	const SubObject &subObject(Int index) const;
	// RenderObjClass::Get_Sub_Object_By_Name: the full names first, then the part after '.'.
	Int subObjectByName(const char *name) const;
	// HLodClass::Get_Sub_Object_Bone_Index(lod, model). HLodClass does not check
	// the range; past the LOD's models it reads its array's storage beyond the
	// count, whose content is not defined. Here that gives 0, counted in
	// Stats::subObjectLodIndexBeyondLod0 (W3DModelDraw's findSingleSubObj asks
	// for LOD 0 with an index over all LODs).
	Int subObjectBoneIndex(Int lod, Int model) const;
	// The sub-object's transform once the hierarchy is updated (HLodClass::
	// Update_Sub_Object_Transforms: its bone's transform).
	const Matrix3D &subObjectTransform(Int index);

private:
	Model() = default;

	std::string m_name;
	HTreeClass *m_tree = nullptr;		///< the instance's copy (HLod only)
	std::vector<std::vector<SubObject>> m_lods;
	std::vector<SubObject> m_aggregates;
	Matrix3D m_transform = Matrix3D(true);
	HAnimClass *m_anim = nullptr;
	Real m_frame = 0.0f;
	Int m_mode = 0;
	Real m_lastSyncTime = 0.0f;	///< ModeAnim.LastSyncTime
	Real m_frameRateMultiplier = 1.0f;
	Real m_direction = 1.0f;	///< ModeAnim.animDirection
	Bool m_valid = false;
};

// W3DBridge::load's section search: every sub-object, in order, whose name
// starts with NAME (without case; the length of NAME as it is at that point,
// as W3DBridgeBuffer.cpp evaluates strlen per sub-object) makes NAME its name
// and MTX its transform. Returns whether one matched.
Bool matchSubObjectPrefix(Model &model, std::string &name, Matrix3D &mtx);

} // namespace w3d

} // namespace headless
