// The synthetic retail model render of retail_render.cpp (native_retail_render_test),
// for a test that compares another render of the same model with it
// (ww3d2_render.cpp: the real WW3D2 path over the D3D8 shim). Compiled from
// retail_render.cpp with RTS_RETAIL_RENDER_LIBRARY (no main). The file system
// (TheFileSystem, the archives) must be up.
#pragma once

#include "RenderBackend/Recorder.h"
#include "RenderBackend/Software.h"

#include <cstdint>
#include <string>
#include <vector>

namespace retail_render
{

/// The frame's size (square).
constexpr uint32_t kSize = 128;

/// The camera of the render: the box's bounding sphere framed from the front
/// right, above (W3D is z-up), at a vertical field of view of 0.8 radians
/// (TANHALFFOV its tangent of 0.4, a constant: no C library math).
struct View
{
	float eye[3], center[3], up[3];
	float zn, zf;
	float tanHalfFov;
};
View viewFor(const float lo[3], const float hi[3]);

struct Synthetic
{
	struct MeshInfo
	{
		std::string name, texture, textureFile;
		uint32_t vertices = 0, triangles = 0;
		float min[3] = {}, max[3] = {};
	};
	std::vector<MeshInfo> meshes;
	std::vector<uint8_t> rgba;			///< kSize x kSize, top row first
	uint64_t imageHash = 0, streamHash = 0;
	std::vector<rb::DrawRecord> draws;
	std::vector<std::string> lines;		///< the command stream
	rb::SoftwareStats stats = {};
};

/// Reads Art/W3D/MODEL.W3D and its textures through TheFileSystem and renders
/// it as native_retail_render_test does (back faces culled clockwise); the
/// image and stream hashes are the ones that test pins. False when the model
/// or a texture does not load or the frame does not read back.
bool renderSynthetic(const std::string &model, Synthetic &out);

} // namespace retail_render
