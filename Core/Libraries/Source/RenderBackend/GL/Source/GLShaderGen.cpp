/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 TheSuperHackers
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/


// GLSL for D3D8's fixed-function pipeline, from a ProgramKey (GLShaderGen.h).
// Each block names the SoftwareDevice.cpp step it reproduces.

#include "GLShaderGen.h"

#include <cstdarg>
#include <cstdio>

namespace rb
{
namespace glsl
{
namespace
{

struct Out
{
	std::string s;
	void line(const char *fmt, ...) __attribute__((format(printf, 2, 3)))
	{
		char buf[512];
		va_list ap;
		va_start(ap, fmt);
		std::vsnprintf(buf, sizeof(buf), fmt, ap);
		va_end(ap);
		s += buf;
		s += '\n';
	}
};

const char *samplerType(uint8_t t)
{
	return t == TEX_CUBE ? "samplerCube" : t == TEX_3D ? "sampler3D" : "sampler2D";
}

/// A texture argument (D3DTA_*) as a vec4 expression: the register, then
/// ALPHAREPLICATE, then COMPLEMENT (SoftwareDevice.cpp, shadePixel's arg).
std::string arg(uint8_t a)
{
	std::string base;
	switch (a & TA_SELECTMASK)
	{
	case TA_DIFFUSE: base = "diffuse"; break;
	case TA_CURRENT: base = "current"; break;
	case TA_TEXTURE: base = "texel"; break;
	case TA_TFACTOR: base = "u_tfactor"; break;
	case TA_SPECULAR: base = "specular"; break;
	case TA_TEMP: base = "temp"; break;
	default: base = "current"; break;
	}
	if (a & TA_ALPHAREPLICATE)
		base = "vec4(" + base + ".a)";
	if (a & TA_COMPLEMENT)
		base = "(vec4(1.0) - " + base + ")";
	return base;
}

/// The operation OP on the arguments (vec4 expressions), for the colour
/// (.rgb, a vec3) or the alpha (.a) channel (shadePixel's apply).
std::string op(uint8_t o, const std::string &a0, const std::string &a1, const std::string &a2, bool alpha)
{
	const std::string c = alpha ? ".a" : ".rgb";
	const std::string one = alpha ? "1.0" : "vec3(1.0)";
	const std::string A0 = "(" + a0 + ")" + c, A1 = "(" + a1 + ")" + c, A2 = "(" + a2 + ")" + c;
	auto blend = [&](const char *f) { return A1 + " * " + f + " + " + A2 + " * (1.0 - " + f + ")"; };
	switch (o)
	{
	case TOP_SELECTARG1: return A1;
	case TOP_SELECTARG2: return A2;
	case TOP_MODULATE: case TOP_PREMODULATE: return A1 + " * " + A2;
	case TOP_MODULATE2X: return A1 + " * " + A2 + " * 2.0";
	case TOP_MODULATE4X: return A1 + " * " + A2 + " * 4.0";
	case TOP_ADD: return A1 + " + " + A2;
	case TOP_ADDSIGNED: return A1 + " + " + A2 + " - 0.5";
	case TOP_ADDSIGNED2X: return "(" + A1 + " + " + A2 + " - 0.5) * 2.0";
	case TOP_SUBTRACT: return A1 + " - " + A2;
	case TOP_ADDSMOOTH: return A1 + " + " + A2 + " - " + A1 + " * " + A2;
	case TOP_BLENDDIFFUSEALPHA: return blend("diffuse.a");
	case TOP_BLENDTEXTUREALPHA: return blend("texel.a");
	case TOP_BLENDFACTORALPHA: return blend("u_tfactor.a");
	case TOP_BLENDTEXTUREALPHAPM: return A1 + " + " + A2 + " * (1.0 - texel.a)";
	case TOP_BLENDCURRENTALPHA: return blend("current.a");
	case TOP_MODULATEALPHA_ADDCOLOR:
		return alpha ? "(" + a1 + ").a" : "(" + a1 + ").rgb + (" + a1 + ").a * (" + a2 + ").rgb";
	case TOP_MODULATECOLOR_ADDALPHA:
		return alpha ? "(" + a1 + ").a" : "(" + a1 + ").rgb * (" + a2 + ").rgb + (" + a1 + ").a";
	case TOP_MODULATEINVALPHA_ADDCOLOR:
		return alpha ? "(" + a1 + ").a" : "(1.0 - (" + a1 + ").a) * (" + a2 + ").rgb + (" + a1 + ").rgb";
	case TOP_MODULATEINVCOLOR_ADDALPHA:
		return alpha ? "(" + a1 + ").a" : "(vec3(1.0) - (" + a1 + ").rgb) * (" + a2 + ").rgb + (" + a1 + ").a";
	case TOP_DOTPRODUCT3:
	{
		const std::string d = "(4.0 * dot((" + a1 + ").rgb - 0.5, (" + a2 + ").rgb - 0.5))";
		return alpha ? d : "vec3" + d;
	}
	case TOP_MULTIPLYADD: return A0 + " + " + A1 + " * " + A2;
	case TOP_LERP: return A0 + " * " + A1 + " + (" + one + " - " + A0 + ") * " + A2;
	default: return A1;
	}
}

const char *compareOp(uint8_t f)
{
	switch (f)
	{
	case CMP_LESS: return "<";
	case CMP_EQUAL: return "==";
	case CMP_LESSEQUAL: return "<=";
	case CMP_GREATER: return ">";
	case CMP_NOTEQUAL: return "!=";
	case CMP_GREATEREQUAL: return ">=";
	default: return nullptr;
	}
}

const char *interp(const ProgramKey &k) { return k.flat ? "flat " : ""; }

/// Points (and point fill) move 1/32 pixel up and left after the 1/16-pixel
/// snap: an even-sized point at a snapped position has its edges exactly on
/// pixel centres, which drivers break either way (radeonsi shifted a 4 x 4
/// point at (4, 4) by a pixel; llvmpipe and NVIDIA did not); 1/32 below the
/// snap grid decides them as the top-left rule does for a quad [2, 6).
const char *pointNudge(const ProgramKey &k) { return k.points ? " - 0.03125" : ""; }

std::string vertexProgram(const ProgramKey &k)
{
	Out o;
	const uint32_t fvf = k.fvf;
	const bool hasNormal = (fvf & FVF_NORMAL) != 0, hasPsize = (fvf & FVF_PSIZE) != 0;
	const bool hasDiffuse = (fvf & FVF_DIFFUSE) != 0, hasSpecular = (fvf & FVF_SPECULAR) != 0;
	const unsigned sets = (fvf & FVF_TEXCOUNT_MASK) >> FVF_TEXCOUNT_SHIFT;
	o.line("#version 330 core");
	o.line("layout(location = 0) in vec4 a_position;");
	if (hasNormal)
		o.line("layout(location = 1) in vec3 a_normal;");
	if (hasPsize)
		o.line("layout(location = 2) in float a_psize;");
	if (hasDiffuse)
		o.line("layout(location = 3) in vec4 a_diffuse;");
	if (hasSpecular)
		o.line("layout(location = 4) in vec4 a_specular;");
	for (unsigned s = 0; s < sets && s < 8; ++s)
		o.line("layout(location = %u) in vec4 a_tex%u;", 5 + s, s);
	o.line("uniform mat4 u_wv, u_wvp, u_world;");
	o.line("uniform mat3 u_normalMat;");
	o.line("uniform mat4 u_texMat[8];");
	o.line("uniform vec4 u_vp;");		// viewport x, y, width / 2, height / 2
	o.line("uniform vec2 u_target;");	// 2 / target width, 2 / target height
	o.line("uniform vec4 u_clipPlane[6];");
	o.line("uniform vec4 u_matDiffuse, u_matAmbient, u_matSpecular, u_matEmissive, u_ambient;");
	o.line("uniform float u_power;");
	o.line("uniform vec3 u_lightPos[8], u_lightDir[8], u_lightSpot[8];");
	o.line("uniform vec4 u_lightDiffuse[8], u_lightSpecular[8], u_lightAmbient[8], u_lightAtt[8];");
	o.line("uniform vec3 u_fogParams;");
	o.line("uniform vec4 u_point;");
	o.line("uniform vec3 u_pointScale;");
	o.line("%sout vec4 v_diffuse;", interp(k));
	o.line("%sout vec4 v_specular;", interp(k));
	o.line("out float v_fog;");
	for (unsigned s = 0; s < k.stages; ++s)
		o.line("out vec4 v_tex%u;", s);
	if (k.clipPlanes)
		o.line("out float gl_ClipDistance[6];");
	// A texture coordinate set padded as D3D pads it: (u, 1, 0, 0), (u, v, 1,
	// 0), (u, v, w, 1); a set the FVF does not have is zero.
	o.line("vec4 texSet(int s) {");
	o.line(" switch (s) {");
	for (unsigned s = 0; s < sets && s < 8; ++s)
	{
		const unsigned n = texCoordFloats(fvf, s);
		const char *pad = n == 1 ? "vec4(a_tex%u.x, 1.0, 0.0, 0.0)" : n == 2 ? "vec4(a_tex%u.xy, 1.0, 0.0)"
			: n == 3 ? "vec4(a_tex%u.xyz, 1.0)" : "a_tex%u";
		char expr[64];
		std::snprintf(expr, sizeof(expr), pad, s);
		o.line(" case %u: return %s;", s, expr);
	}
	o.line(" default: return vec4(0.0);");
	o.line(" }");
	o.line("}");
	o.line("void main() {");
	o.line(" vec4 vdiff = %s;", hasDiffuse ? "a_diffuse" : "vec4(1.0)");
	o.line(" vec4 vspec = %s;", hasSpecular ? "a_specular" : "vec4(0.0)");
	o.line(" vec3 eye = vec3(0.0);");
	o.line(" vec3 n = vec3(0.0);");
	if (k.pretransformed)
	{
		// Screen coordinates and rhw as given; the viewport does not apply
		// (snapped to 1/16 pixel, then half a pixel on to GL's centres).
		o.line(" float w = 1.0 / a_position.w;");
		o.line(" if (!(a_position.w > 0.0) || isinf(w)) w = 1.0;");
		o.line(" vec2 p = (floor(a_position.xy * 16.0 + 0.5) * 0.0625%s + 0.5) * u_target - 1.0;", pointNudge(k));
		o.line(" gl_Position = vec4(p * w, %s * w, w);", k.clipControl ? "a_position.z" : "(2.0 * a_position.z - 1.0)");
	}
	else
	{
		o.line(" vec4 pos = vec4(a_position.xyz, 1.0);");
		o.line(" eye = (u_wv * pos).xyz;");
		o.line(" vec4 c = u_wvp * pos;");
		// D3D's screen position (SoftwareDevice.cpp's project), snapped to
		// 1/16 pixel as the software device (and D3D8-era hardware) snaps it,
		// then GL's: half a pixel on, y flipped (row 0 is D3D's top). Vertices
		// behind the eye are left to GL's clipping unsnapped.
		o.line(" vec2 p = c.xy;");
		o.line(" if (c.w > 0.0) {");
		o.line("  vec2 sxy = vec2(u_vp.x + (1.0 + c.x / c.w) * u_vp.z, u_vp.y + (1.0 - c.y / c.w) * u_vp.w);");
		o.line("  p = ((floor(sxy * 16.0 + 0.5) * 0.0625%s + 0.5) * u_target - 1.0) * c.w;", pointNudge(k));
		o.line(" } else");
		o.line("  p = vec2((c.x + c.w) * u_vp.z + (u_vp.x + 0.5) * c.w, (c.w - c.y) * u_vp.w + (u_vp.y + 0.5) * c.w) * u_target - c.w;");
		o.line(" gl_Position = vec4(p, %s, c.w);", k.clipControl ? "c.z" : "2.0 * c.z - c.w");
		if (hasNormal)
		{
			o.line(" n = u_normalMat * a_normal;");
			if (k.normalize)
				o.line(" { float len = length(n); if (len > 0.0) n /= len; }");
		}
		if (k.clipPlanes)
		{
			o.line(" vec3 world = (u_world * pos).xyz;");
			for (int p = 0; p < MAX_CLIP_PLANES; ++p)
				o.line(" gl_ClipDistance[%d] = %s;", p,
					(k.clipPlanes & (1u << p)) ? ("dot(u_clipPlane[" + std::to_string(p) + "].xyz, world) + u_clipPlane["
						+ std::to_string(p) + "].w").c_str() : "1.0");
		}
	}
	// Lighting (transformVertex): emissive + ambient * RS_AMBIENT + per light
	// atten * spot * (ambient * La + diffuse * Ld * N.L), specular with the
	// half vector; without lighting the vertex colours pass.
	if (k.lighting && !k.pretransformed)
	{
		const char *src[3] = { nullptr, "vdiff", "vspec" };
		const char *mat[4] = { "u_matDiffuse", "u_matAmbient", "u_matSpecular", "u_matEmissive" };
		const char *name[4] = { "md", "ma", "ms", "me" };
		for (int i = 0; i < 4; ++i)
			o.line(" vec4 %s = %s;", name[i], k.materialSource[i] == SRC_MATERIAL ? mat[i] : src[k.materialSource[i]]);
		o.line(" vec3 d = me.rgb + ma.rgb * u_ambient.rgb;");
		o.line(" vec3 s = vec3(0.0);");
		if (k.localViewer)
			o.line(" vec3 view = vec3(0.0, 0.0, -1.0); { float len = length(eye); if (len > 0.0) view = -eye / len; }");
		else
			o.line(" vec3 view = vec3(0.0, 0.0, -1.0);");
		for (unsigned i = 0; i < k.lightCount; ++i)
		{
			o.line(" {");
			o.line("  vec3 L; float atten = 1.0; bool lit = true;");
			if (k.lightTypes[i] == LIGHT_DIRECTIONAL)
				o.line("  L = -u_lightDir[%u];", i);
			else
			{
				o.line("  L = u_lightPos[%u] - eye;", i);
				o.line("  float dist = length(L);");
				o.line("  if (dist > u_lightAtt[%u].x) lit = false;", i);
				o.line("  if (dist > 0.0) L /= dist;");
				o.line("  float denom = u_lightAtt[%u].y + u_lightAtt[%u].z * dist + u_lightAtt[%u].w * dist * dist;", i, i, i);
				o.line("  atten = denom > 0.0 ? 1.0 / denom : 1.0;");
				if (k.lightTypes[i] == LIGHT_SPOT)
				{
					o.line("  float rho = -dot(L, u_lightDir[%u]);", i);
					o.line("  float spot;");
					o.line("  if (rho > u_lightSpot[%u].x) spot = 1.0;", i);
					o.line("  else if (rho <= u_lightSpot[%u].y) spot = 0.0;", i);
					o.line("  else { spot = (rho - u_lightSpot[%u].y) / (u_lightSpot[%u].x - u_lightSpot[%u].y);"
						" if (u_lightSpot[%u].z != 1.0) spot = pow(spot, u_lightSpot[%u].z); }", i, i, i, i, i);
					o.line("  atten *= spot;");
				}
			}
			o.line("  if (lit) {");
			o.line("   float ndotl = dot(n, L);");
			o.line("   d += atten * (ma.rgb * u_lightAmbient[%u].rgb + (ndotl > 0.0 ? md.rgb * u_lightDiffuse[%u].rgb * ndotl : vec3(0.0)));", i, i);
			if (k.specular)
			{
				// No exception for a material power of 0 (pow(x, 0) = 1): Wine's
				// D3D8 lighting has none; only ddraw's legacy lighting skips it.
				o.line("   if (ndotl > 0.0) {");
				o.line("    vec3 h = L + view; float hl = length(h);");
				o.line("    if (hl > 0.0) { float ndoth = dot(n, h) / hl;"
					" if (ndoth > 0.0) s += atten * ms.rgb * u_lightSpecular[%u].rgb * pow(ndoth, u_power); }", i);
				o.line("   }");
			}
			o.line("  }");
			o.line(" }");
		}
		o.line(" v_diffuse = vec4(clamp(d, 0.0, 1.0), clamp(md.a, 0.0, 1.0));");
		o.line(" v_specular = vec4(clamp(s, 0.0, 1.0), clamp(ms.a, 0.0, 1.0));");
	}
	else
	{
		o.line(" v_diffuse = vdiff;");
		o.line(" v_specular = vspec;");
	}
	// Vertex fog on |eye z| (or the range), else the specular alpha when
	// there is no table fog either.
	o.line(" v_fog = 1.0;");
	if (k.fog && !k.fogTable)
	{
		if (k.fogVertex && !k.pretransformed)
		{
			o.line(" float dist = %s;", k.rangeFog ? "length(eye)" : "abs(eye.z)");
			if (k.fogVertex == FOG_LINEAR)
				o.line(" v_fog = u_fogParams.y != u_fogParams.x ? (u_fogParams.y - dist) / (u_fogParams.y - u_fogParams.x) : 1.0;");
			else if (k.fogVertex == FOG_EXP)
				o.line(" v_fog = exp(-u_fogParams.z * dist);");
			else
				o.line(" v_fog = exp(-(u_fogParams.z * dist) * (u_fogParams.z * dist));");
			o.line(" v_fog = clamp(v_fog, 0.0, 1.0);");
		}
		else
			o.line(" v_fog = v_specular.a;");
	}
	// Texture coordinates per stage: generation and the texture matrix are
	// vertex processing (pretransformed vertices take their set as given).
	for (unsigned s = 0; s < k.stages; ++s)
	{
		const StageKey &st = k.stage[s];
		std::string in;
		if (k.pretransformed)
			in = "texSet(" + std::to_string(st.tciSet) + ")";
		else
			switch (st.tciMode)
			{
			case TCI_CAMERASPACEPOSITION >> 16: in = "vec4(eye, 1.0)"; break;
			case TCI_CAMERASPACENORMAL >> 16: in = "vec4(n, 1.0)"; break;
			case TCI_CAMERASPACEREFLECTIONVECTOR >> 16:
				o.line(" vec3 e%u = -eye; { float len = length(e%u); if (len > 0.0) e%u /= len; }", s, s, s);
				o.line(" vec4 r%u = vec4(2.0 * dot(n, e%u) * n - e%u, 1.0);", s, s, s);
				in = "r" + std::to_string(s);
				break;
			default: in = "texSet(" + std::to_string(st.tciSet) + ")"; break;
			}
		if (st.ttffCount && !k.pretransformed)
			o.line(" v_tex%u = u_texMat[%u] * %s;", s, s, in.c_str());
		else
			o.line(" v_tex%u = %s;", s, in.c_str());
	}
	if (k.points)
	{
		o.line(" float size = %s;", hasPsize ? "a_psize" : "u_point.x");
		if (k.pointScale && !k.pretransformed)
			o.line(" { float dd = length(eye); size = u_point.w * size * sqrt(1.0 / (u_pointScale.x + u_pointScale.y * dd + u_pointScale.z * dd * dd)); }");
		o.line(" gl_PointSize = clamp(size, u_point.y, u_point.z);");
	}
	o.line("}");
	return o.s;
}

std::string fragmentProgram(const ProgramKey &k)
{
	Out o;
	o.line("#version 330 core");
	o.line("%sin vec4 v_diffuse;", interp(k));
	o.line("%sin vec4 v_specular;", interp(k));
	o.line("in float v_fog;");
	for (unsigned s = 0; s < k.stages; ++s)
	{
		o.line("in vec4 v_tex%u;", s);
		if (k.stage[s].texture != TEX_NONE)
		{
			o.line("uniform %s u_tex%u;", samplerType(k.stage[s].texture), s);
			if (k.stage[s].filter & FILTER_MAG_SPLIT)
				o.line("uniform %s u_texM%u;", samplerType(k.stage[s].texture), s);
		}
	}
	o.line("uniform vec4 u_tfactor, u_fogColor;");
	o.line("uniform vec3 u_fogParams;");
	o.line("uniform float u_alphaRef, u_zbias;");
	o.line("uniform vec4 u_bump[8];");
	o.line("uniform vec2 u_bumpL[8];");
	o.line("uniform vec3 u_texSize[8];");
	o.line("uniform float u_lodBias[8];");
	o.line("uniform float u_base[8];");
	o.line("layout(location = 0) out vec4 o_color;");
	o.line("void main() {");
	o.line(" vec4 diffuse = v_diffuse;");
	o.line(" vec4 specular = v_specular;");
	o.line(" vec4 current = diffuse;");
	o.line(" vec4 temp = vec4(0.0);");
	o.line(" vec2 bump = vec2(0.0);");
	o.line(" float bumpLum = 1.0;");
	// The stages (shadePixel): coordinates, the PROJECTED divide, the previous
	// stage's bump offset, the sample (white without a texture), then the
	// combiner on the colour and the alpha, each saturated.
	bool bumpPending = false;
	for (unsigned s = 0; s < k.stages; ++s)
	{
		const StageKey &st = k.stage[s];
		o.line(" {");
		if (k.points && k.pointSprite)
			o.line("  vec4 coord = vec4(gl_PointCoord, 1.0, 0.0);");
		else
			o.line("  vec4 coord = v_tex%u;", s);
		// The software device's analytic derivatives (shadePixel), for every
		// texture type: the coordinate is N / D with N and D linear in screen
		// space (D the interpolated 1 / w), so dFdx of each is exact: d(N / D)
		// = (dN - coord dD) / D. (Point sprites: gl_PointCoord's own.)
		const bool textured = st.texture != TEX_NONE;
		if (textured)
		{
			if (k.points && k.pointSprite)
				o.line("  vec4 dcx = dFdx(coord), dcy = dFdy(coord);");
			else
			{
				o.line("  float D = gl_FragCoord.w;");
				o.line("  vec4 N = coord * D;");
				o.line("  vec4 dcx = (dFdx(N) - coord * dFdx(D)) / D, dcy = (dFdy(N) - coord * dFdy(D)) / D;");
			}
		}
		if (st.projected && st.coordCount >= 2)
		{
			const unsigned q = st.coordCount - 1;
			const char comp[4] = { 'x', 'y', 'z', 'w' };
			o.line("  float qv = coord.%c; float r = qv != 0.0 ? 1.0 / qv : 0.0;", comp[q]);
			for (unsigned c = 0; c < q; ++c)
			{
				if (textured)
					o.line("  dcx.%c = (dcx.%c - coord.%c * r * dcx.%c) * r; dcy.%c = (dcy.%c - coord.%c * r * dcy.%c) * r;",
						comp[c], comp[c], comp[c], comp[q], comp[c], comp[c], comp[c], comp[q]);
				o.line("  coord.%c *= r;", comp[c]);
			}
		}
		if (bumpPending)
			o.line("  coord.xy += bump;");
		if (textured)
		{
			// The level of detail in level-0 texels (sampleStage): a cube map's
			// direction derivatives scaled by 0.5 / the major axis, a volume's
			// with the depth; plus MIPMAPLODBIAS.
			if (st.texture == TEX_CUBE)
			{
				o.line("  vec3 ac = abs(coord.xyz); float ma = ac.x >= ac.y && ac.x >= ac.z ? ac.x : ac.y >= ac.z ? ac.y : ac.z;");
				o.line("  float fs = ma > 0.0 ? 0.5 / ma : 0.0;");
				o.line("  vec2 rxy = vec2(length(dcx.xy * fs * u_texSize[%u].xy), length(dcy.xy * fs * u_texSize[%u].xy));", s, s);
			}
			else if (st.texture == TEX_3D)
				o.line("  vec2 rxy = vec2(length(dcx.xyz * u_texSize[%u]), length(dcy.xyz * u_texSize[%u]));", s, s);
			else
				o.line("  vec2 rxy = vec2(length(dcx.xy * u_texSize[%u].xy), length(dcy.xy * u_texSize[%u].xy));", s, s);
			o.line("  float rho = max(rxy.x, rxy.y);");
			o.line("  float lod = (rho > 0.0 ? log2(rho) : -1000.0) + u_lodBias[%u];", s);
		}
		// MAXMIPLEVEL and SetLOD (u_base: the stage's largest level, Wine's
		// GL_TEXTURE_BASE_LEVEL, a clamp of the level): magnified at or below
		// it, else level max(lod, base). Per stage, in the program: a texture
		// object's base level would be shared by every stage it is bound to.
		const std::string ss = std::to_string(s);
		const std::string c = st.texture == TEX_2D ? "coord.xy" : "coord.xyz";
		const std::string g = st.texture == TEX_2D ? "xy" : "xyz";
		if (!textured)
			o.line("  vec4 texel = vec4(1.0);");
		else
		{
			const std::string minified = (st.filter & FILTER_ANISOTROPIC)
				? "textureGrad(u_tex" + ss + ", " + c + ", dcx." + g + ", dcy." + g + ")"
				: "textureLod(u_tex" + ss + ", " + c + ", max(lod, u_base[" + ss + "]))";
			if (st.filter & (FILTER_MAG_SPLIT | FILTER_ANISOTROPIC))
			{
				const std::string mag = (st.filter & FILTER_MAG_SPLIT) ? "u_texM" + ss : "u_tex" + ss;
				o.line("  vec4 texel = lod <= u_base[%u] ? textureLod(%s, %s, u_base[%u]) : %s;", s, mag.c_str(), c.c_str(), s,
					minified.c_str());
			}
			else
				o.line("  vec4 texel = %s;", minified.c_str());
		}
		if (bumpPending)
		{
			o.line("  texel.rgb = clamp(texel.rgb * bumpLum, 0.0, 1.0);");
			o.line("  bumpLum = 1.0;");
			bumpPending = false;
		}
		if (st.colorOp == TOP_BUMPENVMAP || st.colorOp == TOP_BUMPENVMAPLUMINANCE)
		{
			// This stage's texel (du, dv[, L]) perturbs the next stage's
			// coordinates; CURRENT is left alone.
			o.line("  bump = vec2(texel.r * u_bump[%u].x + texel.g * u_bump[%u].z, texel.r * u_bump[%u].y + texel.g * u_bump[%u].w);", s, s, s, s);
			if (st.colorOp == TOP_BUMPENVMAPLUMINANCE)
				o.line("  bumpLum = texel.b * u_bumpL[%u].x + u_bumpL[%u].y;", s, s);
			bumpPending = true;
			o.line(" }");
			continue;
		}
		const std::string c0 = arg(st.colorArg[0]), c1 = arg(st.colorArg[1]), c2 = arg(st.colorArg[2]);
		const std::string a0 = arg(st.alphaArg[0]), a1 = arg(st.alphaArg[1]), a2 = arg(st.alphaArg[2]);
		o.line("  vec4 result;");
		o.line("  result.rgb = clamp(%s, 0.0, 1.0);", op(st.colorOp, c0, c1, c2, false).c_str());
		if (st.colorOp == TOP_DOTPRODUCT3)
			o.line("  result.a = result.r;");
		else if (st.alphaOp == TOP_DISABLE)
			o.line("  result.a = current.a;");
		else
			o.line("  result.a = clamp(%s, 0.0, 1.0);", op(st.alphaOp, a0, a1, a2, true).c_str());
		o.line("  %s = result;", st.resultTemp ? "temp" : "current");
		o.line(" }");
	}
	o.line(" vec4 color = current;");
	if (k.specular)
		o.line(" color.rgb = clamp(color.rgb + specular.rgb, 0.0, 1.0);");
	if (k.fog)
	{
		if (k.fogTable)
		{
			// w (1 / gl_FragCoord.w) for a perspective projection, the depth
			// value for an affine one.
			o.line(" float dist = %s;", k.affine ? "gl_FragCoord.z" : "1.0 / gl_FragCoord.w");
			if (k.fogTable == FOG_LINEAR)
				o.line(" float f = u_fogParams.y != u_fogParams.x ? (u_fogParams.y - dist) / (u_fogParams.y - u_fogParams.x) : 1.0;");
			else if (k.fogTable == FOG_EXP)
				o.line(" float f = exp(-u_fogParams.z * dist);");
			else
				o.line(" float f = exp(-(u_fogParams.z * dist) * (u_fogParams.z * dist));");
			o.line(" f = clamp(f, 0.0, 1.0);");
		}
		else
			o.line(" float f = clamp(v_fog, 0.0, 1.0);");
		o.line(" color.rgb = color.rgb * f + u_fogColor.rgb * (1.0 - f);");
	}
	// The alpha test on the 8-bit alpha (rounded to nearest).
	// An unknown function passes, as CMP_ALWAYS (SoftwareDevice.cpp's compare).
	if (k.alphaFunc == CMP_NEVER)
		o.line(" discard;");
	else if (compareOp(k.alphaFunc))
	{
		{
			o.line(" float a8 = floor(clamp(color.a, 0.0, 1.0) * 255.0 + 0.5);");
			o.line(" if (!(a8 %s u_alphaRef)) discard;", compareOp(k.alphaFunc));
		}
	}
	if (k.zbias)
		o.line(" gl_FragDepth = max(0.0, gl_FragCoord.z - u_zbias);");
	o.line(" o_color = color;");
	o.line("}");
	return o.s;
}

} // namespace

unsigned texCoordFloats(uint32_t fvf, unsigned set)
{
	const unsigned sets = (fvf & FVF_TEXCOUNT_MASK) >> FVF_TEXCOUNT_SHIFT;
	return set < sets ? fvfTexCoordFloats(fvf, set) : 0;
}

Programs generate(const ProgramKey &key)
{
	Programs p;
	p.vertex = vertexProgram(key);
	p.fragment = fragmentProgram(key);
	return p;
}

} // namespace glsl
} // namespace rb
