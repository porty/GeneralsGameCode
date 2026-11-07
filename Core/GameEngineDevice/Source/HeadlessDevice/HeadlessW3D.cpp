// The W3D model data game logic reads, without a renderer (HeadlessW3D.h).
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "HeadlessDevice/HeadlessW3D.h"

#include "W3DDevice/GameClient/W3DFileSystem.h"
#include "WW3D2/assetmgr.h"
#include "WW3D2/hanim.h"
#include "WW3D2/htree.h"
#include "WW3D2/w3d_file.h"
#include "WWLib/chunkio.h"
#include "WWLib/ffactory.h"
#include "WWLib/wwstring.h"
#include "WWMath/wwmath.h"

#include <algorithm>
#include <cctype>
#include <map>

namespace headless {
namespace w3d {

namespace {

// A render object prototype a loaded .w3d file declared (WW3DAssetManager's
// prototypes, reduced to the name and, for an HLod, its definition).
struct HLodDef
{
	std::string treeName;
	std::vector<std::vector<SubObject>> lods;
	std::vector<SubObject> aggregates;
};

struct Prototype
{
	std::string name;
	Int hlod = -1;	///< index into hlods, or -1 for any other render object
};

struct Registry
{
	std::map<std::string, Prototype> prototypes;	///< by lowercase name
	std::map<std::string, std::vector<Vector3>> meshVertices;	///< W3D_CHUNK_VERTICES, by lowercase mesh name
	std::vector<HLodDef> hlods;
	Stats stats;
	W3DFileSystem *fileSystem = nullptr;
	WW3DAssetManager *assets = nullptr;
};

Registry *s_registry = nullptr;

std::string lower(const char *s)
{
	std::string out(s ? s : "");
	for (char &c : out)
		c = (char)std::tolower((unsigned char)c);
	return out;
}

// A fixed-size name field of a W3D struct, which need not be terminated.
std::string fieldName(const char *field, size_t size)
{
	size_t n = 0;
	while (n < size && field[n] != '\0')
		++n;
	return std::string(field, n);
}

// WW3DAssetManager::Load_Prototype: the first prototype of a name wins.
void addPrototype(const std::string &name, Int hlod)
{
	const std::string key = lower(name.c_str());
	if (s_registry->prototypes.find(key) != s_registry->prototypes.end())
		return;
	Prototype p;
	p.name = name;
	p.hlod = hlod;
	s_registry->prototypes[key] = p;
}

// HLodDefClass::SubObjectArrayClass::Load_W3D.
// Every Open_Chunk is matched by a Close_Chunk before any return, so the
// caller's chunk stays the current one (ChunkLoadClass keeps a stack).
bool readSubObjectArray(ChunkLoadClass &cload, std::vector<SubObject> &out)
{
	if (!cload.Open_Chunk())
		return false;
	W3dHLodArrayHeaderStruct header;
	const bool headerOk = cload.Cur_Chunk_ID() == W3D_CHUNK_HLOD_SUB_OBJECT_ARRAY_HEADER
		&& cload.Read(&header, sizeof(header)) == sizeof(header);
	cload.Close_Chunk();
	if (!headerOk)
		return false;
	for (uint32 i = 0; i < header.ModelCount; ++i)
	{
		if (!cload.Open_Chunk())
			return false;
		W3dHLodSubObjectStruct sub;
		const bool subOk = cload.Cur_Chunk_ID() == W3D_CHUNK_HLOD_SUB_OBJECT
			&& cload.Read(&sub, sizeof(sub)) == sizeof(sub);
		cload.Close_Chunk();
		if (!subOk)
			return false;
		SubObject s;
		s.name = fieldName(sub.Name, sizeof(sub.Name));
		s.fileBoneIndex = s.boneIndex = (Int)sub.BoneIndex;
		out.push_back(s);
	}
	return true;
}

// HLodDefClass::Load_W3D (the proxy array is not needed).
void loadHLod(ChunkLoadClass &cload)
{
	if (!cload.Open_Chunk())
		return;
	W3dHLodHeaderStruct header;
	const bool headerOk = cload.Cur_Chunk_ID() == W3D_CHUNK_HLOD_HEADER && cload.Read(&header, sizeof(header)) == sizeof(header);
	cload.Close_Chunk();
	if (!headerOk)
		return;
	HLodDef def;
	def.treeName = fieldName(header.HierarchyName, sizeof(header.HierarchyName));
	def.lods.resize(header.LodCount);
	for (uint32 lod = 0; lod < header.LodCount; ++lod)
	{
		if (!cload.Open_Chunk())
			return;
		const bool isLod = cload.Cur_Chunk_ID() == W3D_CHUNK_HLOD_LOD_ARRAY;
		if (isLod)
			readSubObjectArray(cload, def.lods[lod]);
		cload.Close_Chunk();
		if (!isLod)
			return;
	}
	while (cload.Open_Chunk())
	{
		if (cload.Cur_Chunk_ID() == W3D_CHUNK_HLOD_AGGREGATE_ARRAY)
			readSubObjectArray(cload, def.aggregates);
		cload.Close_Chunk();
	}
	s_registry->hlods.push_back(def);
	addPrototype(fieldName(header.Name, sizeof(header.Name)), (Int)s_registry->hlods.size() - 1);
}

// The name of a prototype chunk WW3DAssetManager has a loader for (other than
// HLod), read as that loader names its prototype; empty if none.
std::string prototypeName(ChunkLoadClass &cload)
{
	switch (cload.Cur_Chunk_ID())
	{
		case W3D_CHUNK_MESH:
		{
			// MeshModelClass::read_chunks: "CONTAINER.MESH", or the mesh name alone;
			// the vertex positions are kept (logic reads bridge sections' extents).
			std::string name;
			std::vector<Vector3> vertices;
			while (cload.Open_Chunk())
			{
				if (cload.Cur_Chunk_ID() == W3D_CHUNK_MESH_HEADER3)
				{
					W3dMeshHeader3Struct header;
					if (cload.Read(&header, sizeof(header)) == sizeof(header))
					{
						const std::string container = fieldName(header.ContainerName, sizeof(header.ContainerName));
						const std::string mesh = fieldName(header.MeshName, sizeof(header.MeshName));
						name = container.empty() ? mesh : container + "." + mesh;
					}
				}
				else if (cload.Cur_Chunk_ID() == W3D_CHUNK_VERTICES)
				{
					const uint32 count = cload.Cur_Chunk_Length() / sizeof(W3dVectorStruct);
					vertices.resize(count);
					for (uint32 i = 0; i < count; ++i)
					{
						W3dVectorStruct v;
						if (cload.Read(&v, sizeof(v)) != sizeof(v))
						{
							vertices.resize(i);
							break;
						}
						vertices[i].Set(v.X, v.Y, v.Z);
					}
				}
				cload.Close_Chunk();
			}
			const std::string key = lower(name.c_str());
			if (!name.empty() && s_registry->meshVertices.find(key) == s_registry->meshVertices.end())
				s_registry->meshVertices[key] = vertices;
			return name;
		}
		case W3D_CHUNK_BOX:
		{
			W3dBoxStruct box;
			if (cload.Read(&box, sizeof(box)) != sizeof(box))
				return std::string();
			return fieldName(box.Name, sizeof(box.Name));
		}
		case W3D_CHUNK_EMITTER:
		{
			std::string name;
			if (cload.Open_Chunk())
			{
				W3dEmitterHeaderStruct header;
				if (cload.Cur_Chunk_ID() == W3D_CHUNK_EMITTER_HEADER && cload.Read(&header, sizeof(header)) == sizeof(header))
					name = fieldName(header.Name, sizeof(header.Name));
				cload.Close_Chunk();
			}
			return name;
		}
		case W3D_CHUNK_NULL_OBJECT:
		{
			W3dNullObjectStruct null;
			if (cload.Read(&null, sizeof(null)) != sizeof(null))
				return std::string();
			return fieldName(null.Name, sizeof(null.Name));
		}
		default:
			return std::string();
	}
}

// WW3DAssetManager::Find_Prototype: "NULL" always exists (a null render object).
const Prototype *findPrototype(const char *name)
{
	static Prototype s_null = { "NULL", -1 };
	if (stricmp(name, "NULL") == 0)
		return &s_null;
	auto it = s_registry->prototypes.find(lower(name));
	return it == s_registry->prototypes.end() ? nullptr : &it->second;
}

// WW3DAssetManager::Create_Render_Obj's lookup with load on demand: the file is
// the name up to its first '.', then the same in the parent directory.
const Prototype *findPrototypeOnDemand(const char *name)
{
	const Prototype *proto = findPrototype(name);
	if (proto == nullptr)
	{
		const char *dot = strchr(name, '.');
		std::string file = dot ? std::string(name, dot - name) : std::string(name);
		file += ".w3d";
		if (!WW3DAssetManager::Get_Instance()->Load_3D_Assets(file.c_str()))
			WW3DAssetManager::Get_Instance()->Load_3D_Assets((std::string("..\\") + file).c_str());
		proto = findPrototype(name);
	}
	return proto;
}

} // namespace

void init()
{
	if (s_registry != nullptr)
		return;
	s_registry = new Registry;
	// W3DDisplay::init: the W3D file factory, then the asset manager with load on demand.
	s_registry->fileSystem = NEW W3DFileSystem;
	s_registry->assets = new WW3DAssetManager;
	s_registry->assets->Set_WW3D_Load_On_Demand(true);
}

void shutdown()
{
	if (s_registry == nullptr)
		return;
	delete s_registry->assets;
	delete s_registry->fileSystem;
	delete s_registry;
	s_registry = nullptr;
}

Bool isInitialized()
{
	return s_registry != nullptr;
}

const std::vector<Vector3> *meshVertices(const char *name)
{
	if (s_registry == nullptr || findPrototypeOnDemand(name) == nullptr)
		return nullptr;
	auto it = s_registry->meshVertices.find(lower(name));
	return it == s_registry->meshVertices.end() ? nullptr : &it->second;
}

HAnimClass *getAnimation(const char *name)
{
	return s_registry ? s_registry->assets->Get_HAnim(name) : nullptr;
}

namespace { Real s_logicTime = 0.0f; }
Real logicTime() { return s_logicTime; }
void setLogicTime(Real milliseconds) { s_logicTime = milliseconds; }

void recordAssetError(const std::string &message)
{
	if (s_registry == nullptr)
		return;
	std::vector<std::string> &errors = s_registry->stats.assetErrors;
	if (std::find(errors.begin(), errors.end(), message) == errors.end())
		errors.push_back(message);
}

const Stats &stats()
{
	static Stats s_none;
	return s_registry ? s_registry->stats : s_none;
}

//-------------------------------------------------------------------------------------------------
std::unique_ptr<Model> Model::create(const char *name, Real scale)
{
	if (s_registry == nullptr || name == nullptr || *name == '\0')
		return nullptr;
	const Prototype *proto = findPrototypeOnDemand(name);
	if (proto == nullptr)
	{
		++s_registry->stats.modelsMissing;
		std::vector<std::string> &names = s_registry->stats.missingNames;
		if (std::find(names.begin(), names.end(), std::string(name)) == names.end())
			names.push_back(name);
		return nullptr;
	}
	++s_registry->stats.modelsCreated;
	std::unique_ptr<Model> model(new Model);
	model->m_name = proto->name;
	if (proto->hlod < 0)
		return model;

	// HLodClass(const HLodDefClass&): Animatable3DObjClass's tree, then the LOD
	// models and aggregates that can be created.
	const HLodDef def = s_registry->hlods[proto->hlod]; // a copy: loading below may grow the table
	if (def.treeName.empty())
	{
		model->m_tree = W3DNEW HTreeClass;
		model->m_tree->Init_Default();
	}
	else
	{
		HTreeClass *source = WW3DAssetManager::Get_Instance()->Get_HTree(def.treeName.c_str());
		if (source != nullptr)
			model->m_tree = W3DNEW HTreeClass(*source);
		else
		{
			model->m_tree = W3DNEW HTreeClass;
			model->m_tree->Init_Default();
		}
	}
	const Int pivots = model->m_tree->Num_Pivots();
	model->m_lods.resize(def.lods.size());
	for (size_t lod = 0; lod < def.lods.size(); ++lod)
	{
		for (const SubObject &sub : def.lods[lod])
		{
			const Prototype *subProto = findPrototypeOnDemand(sub.name.c_str());
			if (subProto == nullptr)
				continue;
			SubObject s = sub;
			s.name = subProto->name;
			// HLodClass::Add_Lod_Model: a bone the tree lacks becomes the root.
			if (s.boneIndex >= pivots)
				s.boneIndex = 0;
			model->m_lods[lod].push_back(s);
		}
	}
	for (const SubObject &sub : def.aggregates)
	{
		const Prototype *subProto = findPrototypeOnDemand(sub.name.c_str());
		// HLodClass::Add_Sub_Object_To_Bone refuses a bone outside the tree.
		if (subProto == nullptr || sub.boneIndex < 0 || sub.boneIndex >= pivots)
			continue;
		SubObject s = sub;
		s.name = subProto->name;
		model->m_aggregates.push_back(s);
	}

	// W3DAssetManager::Create_Render_Obj(name, scale, color): HLodClass::Scale.
	const Bool reallyScale = WWMath::Fabsf_Legacy(scale - 1.0f) > 0.01f;
	if (reallyScale)
		model->m_tree->Scale(scale);
	return model;
}

Model::~Model()
{
	if (m_anim)
		m_anim->Release_Ref();
	delete m_tree;
}

Int Model::getBoneIndex(const char *name) const
{
	// Animatable3DObjClass::Get_Bone_Index; RenderObjClass's is 0.
	return m_tree ? m_tree->Get_Bone_Index(name) : 0;
}

const Matrix3D &Model::getBoneTransform(Int index)
{
	if (m_tree == nullptr)
		return m_transform;
	// Animatable3DObjClass::Update_Sub_Object_Transforms when the hierarchy is not
	// valid: the base pose, or the animation at its frame (no time passes headless,
	// so the frame does not advance).
	if (!m_valid)
	{
		if (m_anim)
			m_tree->Anim_Update(m_transform, m_anim, m_frame);
		else
			m_tree->Base_Update(m_transform);
		m_valid = true;
	}
	return m_tree->Get_Transform(index);
}

void Model::setAnimation(HAnimClass *anim, Real frame, Int mode)
{
	if (anim)
		anim->Add_Ref();
	if (m_anim)
		m_anim->Release_Ref();
	m_anim = anim;
	m_frame = anim ? frame : 0.0f;
	m_mode = anim ? mode : 0;
	// Animatable3DObjClass::Set_Animation.
	m_lastSyncTime = s_logicTime;
	m_frameRateMultiplier = 1.0f;
	m_direction = mode < 4 ? 1.0f : -1.0f;	// ANIM_MODE_LOOP_BACKWARDS and after play backwards
	m_valid = false;
}

void Model::progressAnimation()
{
	if (m_tree == nullptr || m_anim == nullptr || m_mode == 0)
		return;
	// Animatable3DObjClass::Compute_Current_Frame.
	Real frame = m_frame;
	Real direction = m_direction;
	const float syncMilliseconds = s_logicTime - m_lastSyncTime;
	const float animMilliseconds = m_anim->Get_Frame_Rate() * m_frameRateMultiplier * m_direction * syncMilliseconds;
	const float animSeconds = animMilliseconds * 0.001f;
	frame += animSeconds;
	const int numFrames = m_anim->Get_Num_Frames() - 1;
	switch (m_mode)
	{
	case 2:	// ANIM_MODE_ONCE
		if (frame >= numFrames)
			frame = numFrames;
		break;
	case 1:	// ANIM_MODE_LOOP
		if (frame >= numFrames)
		{
			frame -= numFrames;
			if (frame >= numFrames)
				frame = 0;
		}
		break;
	case 5:	// ANIM_MODE_ONCE_BACKWARDS
		if (frame < 0)
			frame = 0;
		break;
	case 4:	// ANIM_MODE_LOOP_BACKWARDS
		if (frame < 0)
		{
			frame += numFrames;
			if (frame < 0)
				frame = numFrames;
		}
		break;
	case 3:	// ANIM_MODE_LOOP_PINGPONG
		if (m_direction >= 1.0f)
		{
			if (frame >= numFrames)
			{
				frame = numFrames * 2 - frame;
				if (frame >= numFrames - 1)
					frame = numFrames;
				direction = m_direction * -1.0f;
			}
		}
		else if (frame < 0)
		{
			frame = -frame;
			if (frame >= numFrames)
				frame = 0;
			direction = m_direction * -1.0f;
		}
		break;
	}
	// Single_Anim_Progress.
	if (frame != m_frame)
		m_valid = false;
	m_frame = frame;
	m_direction = direction;
	m_lastSyncTime = s_logicTime;
}

HAnimClass *Model::peekAnimation(Real &frame, Int &numFrames, Int &mode) const
{
	if (m_tree == nullptr || m_anim == nullptr)
		return nullptr;
	frame = m_frame;
	numFrames = m_anim->Get_Num_Frames();
	mode = m_mode;
	return m_anim;
}

Bool Model::isAnimationComplete() const
{
	// Animatable3DObjClass::Is_Animation_Complete (ANIM_MODE_ONCE 2, ONCE_BACKWARDS 5).
	if (m_tree == nullptr || m_anim == nullptr)
		return false;
	if (m_mode == 2)
		return m_frame == m_anim->Get_Num_Frames() - 1;
	if (m_mode == 5)
		return m_frame == 0;
	return false;
}

Bool matchSubObjectPrefix(Model &model, std::string &name, Matrix3D &mtx)
{
	Bool matched = false;
	for (Int i = 0; i < model.numSubObjects(); i++)
	{
		const std::string sub = model.subObject(i).name;
		const Matrix3D &subMtx = model.subObjectTransform(i);
		if (0 == strnicmp(name.c_str(), sub.c_str(), name.size()))
		{
			mtx = subMtx;
			name = sub.substr(0, _MAX_PATH - 1);	// strlcpy into a _MAX_PATH buffer
			matched = true;
		}
	}
	return matched;
}

Int Model::numSubObjects() const
{
	Int count = 0;
	for (const std::vector<SubObject> &lod : m_lods)
		count += (Int)lod.size();
	return count + (Int)m_aggregates.size();
}

const SubObject &Model::subObject(Int index) const
{
	for (const std::vector<SubObject> &lod : m_lods)
	{
		if (index < (Int)lod.size())
			return lod[index];
		index -= (Int)lod.size();
	}
	return m_aggregates[index];
}

Int Model::subObjectByName(const char *name) const
{
	const Int count = numSubObjects();
	for (Int i = 0; i < count; ++i)
		if (stricmp(subObject(i).name.c_str(), name) == 0)
			return i;
	for (Int i = 0; i < count; ++i)
	{
		const char *full = subObject(i).name.c_str();
		const char *suffix = strchr(full, '.');
		suffix = suffix ? suffix + 1 : full;
		if (stricmp(suffix, name) == 0)
			return i;
	}
	return -1;
}

Int Model::subObjectBoneIndex(Int lod, Int model) const
{
	if (lod >= 0 && lod < (Int)m_lods.size() && model >= 0 && model < (Int)m_lods[lod].size())
		return m_lods[lod][model].boneIndex;
	if (s_registry)
		++s_registry->stats.subObjectLodIndexBeyondLod0;
	return 0;
}

const Matrix3D &Model::subObjectTransform(Int index)
{
	return getBoneTransform(subObject(index).boneIndex);
}

} // namespace w3d
} // namespace headless

//=================================================================================================
// WW3DAssetManager, natively: assetmgr.cpp is renderer code (meshes, textures,
// fonts), but the hierarchy and animation code it serves is not. These
// definitions keep its hierarchy and animation behaviour (load on demand, the
// tree and animation managers, unchanged) and register the other prototypes'
// names with the headless model table; everything that needs a renderer is
// empty. Only the headless device layer creates one.
//=================================================================================================
WW3DAssetManager *WW3DAssetManager::TheInstance = nullptr;

WW3DAssetManager::WW3DAssetManager() :
	PrototypeLoaders(PROTOLOADERS_VECTOR_SIZE),
	Prototypes(PROTOTYPES_VECTOR_SIZE),
	PrototypeHashTable(nullptr),
	WW3D_Load_On_Demand(false),
	Activate_Fog_On_Load(false),
	MetalManager(nullptr)
{
	TheInstance = this;
}

WW3DAssetManager::~WW3DAssetManager()
{
	HTreeManager.Free_All_Trees();
	HAnimManager.Free_All_Anims();
	if (TheInstance == this)
		TheInstance = nullptr;
}

bool WW3DAssetManager::Load_3D_Assets(const char *filename)
{
	bool result = false;
	FileClass *file = _TheFileFactory->Get_File(filename);
	if (file)
	{
		if (file->Is_Available())
			result = WW3DAssetManager::Load_3D_Assets(*file);
		_TheFileFactory->Return_File(file);
	}
	return result;
}

bool WW3DAssetManager::Load_3D_Assets(FileClass &w3dfile)
{
	if (!w3dfile.Open())
		return false;
	if (headless::w3d::s_registry)
		++headless::w3d::s_registry->stats.filesLoaded;
	ChunkLoadClass cload(&w3dfile);
	while (cload.Open_Chunk())
	{
		switch (cload.Cur_Chunk_ID())
		{
			case W3D_CHUNK_HIERARCHY:
				HTreeManager.Load_Tree(cload);
				break;
			case W3D_CHUNK_ANIMATION:
			case W3D_CHUNK_COMPRESSED_ANIMATION:
			case W3D_CHUNK_MORPH_ANIMATION:
				HAnimManager.Load_Anim(cload);
				break;
			case W3D_CHUNK_HLOD:
				if (headless::w3d::s_registry)
					headless::w3d::loadHLod(cload);
				break;
			default:
			{
				if (headless::w3d::s_registry)
				{
					const std::string name = headless::w3d::prototypeName(cload);
					if (!name.empty())
						headless::w3d::addPrototype(name, -1);
				}
				break;
			}
		}
		cload.Close_Chunk();
	}
	w3dfile.Close();
	return true;
}

HTreeClass *WW3DAssetManager::Get_HTree(const char *name)
{
	HTreeClass *htree = HTreeManager.Get_Tree(name);
	if (WW3D_Load_On_Demand && htree == nullptr)
	{
		char filename[_MAX_PATH];
		snprintf(filename, ARRAY_SIZE(filename), "%s.w3d", name);
		if (Load_3D_Assets(filename) == false)
		{
			StringClass new_filename("..\\", true);
			new_filename += filename;
			Load_3D_Assets(new_filename);
		}
		htree = HTreeManager.Get_Tree(name);
	}
	return htree;
}

HAnimClass *WW3DAssetManager::Get_HAnim(const char *name)
{
	HAnimClass *anim = HAnimManager.Get_Anim(name);
	if (WW3D_Load_On_Demand && anim == nullptr && !HAnimManager.Is_Missing(name))
	{
		const char *animname = strchr(name, '.');
		if (animname == nullptr)
			return nullptr;
		char filename[_MAX_PATH];
		snprintf(filename, ARRAY_SIZE(filename), "%s.w3d", animname + 1);
		if (Load_3D_Assets(filename) == false)
		{
			StringClass new_filename = StringClass("..\\") + filename;
			Load_3D_Assets(new_filename);
		}
		anim = HAnimManager.Get_Anim(name);
		if (anim == nullptr)
			HAnimManager.Register_Missing(name);
	}
	return anim;
}

// Render objects, textures and fonts need the renderer: none exist headless.
void WW3DAssetManager::Free_Assets() {}
void WW3DAssetManager::Release_Unused_Assets() {}
void WW3DAssetManager::Free_Assets_With_Exclusion_List(const DynamicVectorClass<StringClass> &) {}
void WW3DAssetManager::Create_Asset_List(DynamicVectorClass<StringClass> &) {}
RenderObjClass *WW3DAssetManager::Create_Render_Obj(const char *) { return nullptr; }
bool WW3DAssetManager::Render_Obj_Exists(const char *name) { return headless::w3d::s_registry && headless::w3d::findPrototype(name) != nullptr; }
RenderObjIterator *WW3DAssetManager::Create_Render_Obj_Iterator() { return nullptr; }
void WW3DAssetManager::Release_Render_Obj_Iterator(RenderObjIterator *) {}
AssetIterator *WW3DAssetManager::Create_HAnim_Iterator() { return nullptr; }
TextureClass *WW3DAssetManager::Get_Texture(const char *, MipCountType, WW3DFormat, bool, TextureBaseClass::TexAssetType, bool) { return nullptr; }
void WW3DAssetManager::Release_All_Textures() {}
void WW3DAssetManager::Release_Unused_Textures() {}
void WW3DAssetManager::Release_Texture(TextureClass *) {}
void WW3DAssetManager::Load_Procedural_Textures() {}
Font3DInstanceClass *WW3DAssetManager::Get_Font3DInstance(const char *) { return nullptr; }
FontCharsClass *WW3DAssetManager::Get_FontChars(const char *, int, bool) { return nullptr; }
void WW3DAssetManager::Free_All_FontChars_Glyph_Caches() {}
AssetIterator *WW3DAssetManager::Create_HTree_Iterator() { return nullptr; }
void WW3DAssetManager::Register_Prototype_Loader(PrototypeLoaderClass *) {}
AssetIterator *WW3DAssetManager::Create_Font3DData_Iterator() { return nullptr; }
void WW3DAssetManager::Add_Font3DData(Font3DDataClass *) {}
void WW3DAssetManager::Remove_Font3DData(Font3DDataClass *) {}
Font3DDataClass *WW3DAssetManager::Get_Font3DData(const char *) { return nullptr; }
void WW3DAssetManager::Release_All_Font3DDatas() {}
void WW3DAssetManager::Release_Unused_Font3DDatas() {}
void WW3DAssetManager::Release_All_FontChars() {}
