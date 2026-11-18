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

// D3DXAssembleShader: D3D8 shader assembly text to tokens, for native builds.
// The engine assembles four pixel shaders at run time (W3DWater's three
// ps.1.1 water shaders, W3DProfilerFrameCapture's ps.1.4 swizzle), only when
// the device reports pixel shaders (W3DShaderManager::getChipset); the
// software backend reports none, but the assembler is D3DX's and is tested on
// those four sources.
//
// Accepted: the version (ps.1.0-1.4, vs.1.0-1.1); every D3D8 instruction of
// D3DSHADER_INSTRUCTION_OPCODE_TYPE by its assembly name (tex, texld,
// texcrd, texbem, ..., mov, add, mul, mad, lrp, dp3, dp4, cnd, cmp, def, the
// vs.1.1 arithmetic and m4x4-m3x2, phase, nop); registers r, v, c, t (ps),
// a0, oPos, oFog, oPts, oD, oT (vs); destination write masks (.rgba / .xyzw
// subsets), _sat and the _x2 / _x4 / _d2 shifts; source negation, 1-
// (complement), _bias, _bx2, _x2, _dz / _db, _dw / _da, replicate (.r .g .b
// .a .x .y .z .w) and four-component swizzles (vertex shaders: one to four
// components, the last replicated: .xy is x y y y), ps.1.4's texld / texcrd
// selectors (.xyz / .rgb, .xyw / .rga, encoded likewise: x y z z, x y w w; a
// modifier before or after them: t0_dw.xyw); c[n] for cn;
// '+' co-issue; ';' and '//' comments; lines separated by newlines
// (backslash-newline continuations in the engine's C strings are already
// gone). Not accepted (D3DXERR_INVALIDDATA with a message): macros (#define,
// #ifdef: the engine's .nvp / .nvv sources are preprocessed before they are
// assembled), relative addressing of constants (c[a0.x]), instructions a
// version does not have, empty write masks (r0.), and before anything is
// encoded: sources of the wrong class for the instruction, the operand and
// the version (the D3D8 pixel shader reference): ps.1.0-1.3 texture address
// instructions (texbem, texbeml, texreg2ar / gb / rgb, texm3x2pad / tex /
// depth, texm3x3pad / tex / spec / vspec, texm3x3, texdp3, texdp3tex) read a
// t register numbered below their destination (texm3x3spec's second source:
// a constant), with no modifier but _bx2 and no swizzle; ps.1.4's texld reads
// a t register, or an r register in phase 2 (selector .xyz only), texcrd a t
// register, with the selectors above and _dz / _db (with .xyz) or _dw / _da
// (with .xyw, t registers only); ps.1.4 arithmetic reads r and c registers,
// v registers in phase 2 only (a shader without phase is all phase 2), never
// t registers, and no selector or _dz / _dw;
// register numbers outside the version's ranges (ps.1.0-1.3: r0-r1, t0-t3,
// v0-v1, c0-c7; ps.1.4: r0-r5, t0-t5; vs.1.x: r0-r11, v0-v15, c0-c95 (the
// shim's rb::MAX_VERTEX_SHADER_CONSTANTS, D3D8's minimum for vs.1.1), oD0-1,
// oT0-7, a0), numbers that do not fit (never narrowed), registers of the
// wrong class for the operand (inputs and constants are not destinations,
// outputs not sources; ps.1.0-1.3 texture instructions write t registers,
// ps.1.4 arithmetic writes r registers), def of anything but a constant or
// with a modifier, more than one shift or _sat, modifiers a version does
// not have (_x8 / _d4 / _d8 and _dz / _dw before ps.1.4; vertex shaders
// have no destination modifiers and no source modifier but negation). No
// constant table or debug comment is emitted.

#include "d3dx8core.h"
#include "Objects.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{

class Buffer final : public ID3DXBuffer
{
public:
	explicit Buffer(std::vector<BYTE> bytes) : m_bytes(std::move(bytes)) {}
	HRESULT QueryInterface(REFIID riid, void **object) override
	{
		if (!object)
			return E_POINTER;
		if (riid == IID_IUnknown)
		{
			*object = this;
			AddRef();
			return S_OK;
		}
		*object = nullptr;
		return E_NOINTERFACE;
	}
	ULONG AddRef() override { return ++m_refs; }
	ULONG Release() override
	{
		const ULONG n = --m_refs;
		if (n == 0)
			delete this;
		return n;
	}
	LPVOID GetBufferPointer() override { return m_bytes.empty() ? nullptr : m_bytes.data(); }
	DWORD GetBufferSize() override { return DWORD(m_bytes.size()); }

private:
	~Buffer() = default;
	std::vector<BYTE> m_bytes;
	ULONG m_refs = 1;
};

struct Op
{
	const char *name;
	DWORD opcode;
	int sources;		// source parameters after the destination
	bool pixel, vertex;
	int minMinor, maxMinor;	// ps.1.x versions (vertex shaders: any)
	bool noDest;		// texkill takes its register as a "destination"; phase / nop take none
};

const Op kOps[] = {
	{ "nop", D3DSIO_NOP, 0, true, true, 0, 4, true },
	{ "mov", D3DSIO_MOV, 1, true, true, 0, 4, false },
	{ "add", D3DSIO_ADD, 2, true, true, 0, 4, false },
	{ "sub", D3DSIO_SUB, 2, true, true, 0, 4, false },
	{ "mad", D3DSIO_MAD, 3, true, true, 0, 4, false },
	{ "mul", D3DSIO_MUL, 2, true, true, 0, 4, false },
	{ "rcp", D3DSIO_RCP, 1, false, true, 0, 4, false },
	{ "rsq", D3DSIO_RSQ, 1, false, true, 0, 4, false },
	{ "dp3", D3DSIO_DP3, 2, true, true, 0, 4, false },
	{ "dp4", D3DSIO_DP4, 2, true, true, 2, 4, false },
	{ "min", D3DSIO_MIN, 2, false, true, 0, 4, false },
	{ "max", D3DSIO_MAX, 2, false, true, 0, 4, false },
	{ "slt", D3DSIO_SLT, 2, false, true, 0, 4, false },
	{ "sge", D3DSIO_SGE, 2, false, true, 0, 4, false },
	{ "exp", D3DSIO_EXP, 1, false, true, 0, 4, false },
	{ "log", D3DSIO_LOG, 1, false, true, 0, 4, false },
	{ "lit", D3DSIO_LIT, 1, false, true, 0, 4, false },
	{ "dst", D3DSIO_DST, 2, false, true, 0, 4, false },
	{ "lrp", D3DSIO_LRP, 3, true, false, 0, 4, false },
	{ "frc", D3DSIO_FRC, 1, false, true, 0, 4, false },
	{ "m4x4", D3DSIO_M4x4, 2, false, true, 0, 4, false },
	{ "m4x3", D3DSIO_M4x3, 2, false, true, 0, 4, false },
	{ "m3x4", D3DSIO_M3x4, 2, false, true, 0, 4, false },
	{ "m3x3", D3DSIO_M3x3, 2, false, true, 0, 4, false },
	{ "m3x2", D3DSIO_M3x2, 2, false, true, 0, 4, false },
	{ "texcoord", D3DSIO_TEXCOORD, 0, true, false, 0, 3, false },
	{ "texcrd", D3DSIO_TEXCOORD, 1, true, false, 4, 4, false },
	{ "texkill", D3DSIO_TEXKILL, 0, true, false, 0, 4, false },
	{ "tex", D3DSIO_TEX, 0, true, false, 0, 3, false },
	{ "texld", D3DSIO_TEX, 1, true, false, 4, 4, false },
	{ "texbem", D3DSIO_TEXBEM, 1, true, false, 0, 3, false },
	{ "texbeml", D3DSIO_TEXBEML, 1, true, false, 0, 3, false },
	{ "texreg2ar", D3DSIO_TEXREG2AR, 1, true, false, 0, 3, false },
	{ "texreg2gb", D3DSIO_TEXREG2GB, 1, true, false, 0, 3, false },
	{ "texm3x2pad", D3DSIO_TEXM3x2PAD, 1, true, false, 0, 3, false },
	{ "texm3x2tex", D3DSIO_TEXM3x2TEX, 1, true, false, 0, 3, false },
	{ "texm3x3pad", D3DSIO_TEXM3x3PAD, 1, true, false, 0, 3, false },
	{ "texm3x3tex", D3DSIO_TEXM3x3TEX, 1, true, false, 0, 3, false },
	{ "texm3x3spec", D3DSIO_TEXM3x3SPEC, 2, true, false, 0, 3, false },
	{ "texm3x3vspec", D3DSIO_TEXM3x3VSPEC, 1, true, false, 0, 3, false },
	{ "expp", D3DSIO_EXPP, 1, false, true, 0, 4, false },
	{ "logp", D3DSIO_LOGP, 1, false, true, 0, 4, false },
	{ "cnd", D3DSIO_CND, 3, true, false, 0, 4, false },
	{ "texreg2rgb", D3DSIO_TEXREG2RGB, 1, true, false, 2, 3, false },
	{ "texdp3tex", D3DSIO_TEXDP3TEX, 1, true, false, 2, 3, false },
	{ "texm3x2depth", D3DSIO_TEXM3x2DEPTH, 1, true, false, 3, 3, false },
	{ "texdp3", D3DSIO_TEXDP3, 1, true, false, 2, 3, false },
	{ "texm3x3", D3DSIO_TEXM3x3, 1, true, false, 2, 3, false },
	{ "texdepth", D3DSIO_TEXDEPTH, 0, true, false, 4, 4, false },
	{ "cmp", D3DSIO_CMP, 3, true, false, 2, 4, false },
	{ "bem", D3DSIO_BEM, 2, true, false, 4, 4, false },
	{ "phase", D3DSIO_PHASE, 0, true, false, 4, 4, true },
};

struct Assembler
{
	bool pixel = false;
	int minor = 0;
	DWORD destType = 0;	// the last destination's register type and number
	DWORD destNumber = 0;
	int swizzleLength = 0;	// the last source's swizzle components (0: none)
	bool phaseSeen = false;	// ps.1.4: after the phase instruction
	int phase2Line = 0;		// ps.1.4: the first line using what only phase 2 may (0: none)
	std::string phase2What;
	std::vector<DWORD> tokens;
	std::string error;

	bool fail(int line, const std::string &message)
	{
		if (error.empty())
			error = "(" + std::to_string(line) + "): error: " + message;
		return false;
	}

	/// A register name: type and number (vertex shader output names too).
	bool reg(const std::string &name, DWORD &type, DWORD &number) const
	{
		std::string n = name;
		for (char &c : n)
			c = char(std::tolower(static_cast<unsigned char>(c)));
		auto num = [&](size_t at, DWORD &out) {
			// Decimal digits, at most D3DSP_REGNUM_MASK: never narrowed (a
			// number that does not fit is refused, not wrapped).
			if (at >= n.size())
				return false;
			uint64_t v = 0;
			for (size_t i = at; i < n.size(); ++i)
			{
				if (!std::isdigit(static_cast<unsigned char>(n[i])))
					return false;
				v = v * 10 + uint64_t(n[i] - '0');
				if (v > D3DSP_REGNUM_MASK)
					return false;
			}
			out = DWORD(v);
			return true;
		};
		if (!pixel)
		{
			if (n == "opos") { type = D3DSPR_RASTOUT; number = D3DSRO_POSITION; return true; }
			if (n == "ofog") { type = D3DSPR_RASTOUT; number = D3DSRO_FOG; return true; }
			if (n == "opts") { type = D3DSPR_RASTOUT; number = D3DSRO_POINT_SIZE; return true; }
			if (n.compare(0, 2, "od") == 0) { type = D3DSPR_ATTROUT; return num(2, number); }
			if (n.compare(0, 2, "ot") == 0) { type = D3DSPR_TEXCRDOUT; return num(2, number); }
			if (n == "a0") { type = D3DSPR_ADDR; number = 0; return true; }
		}
		// c[n]: the constant cn (c[a0.x + n], relative addressing, is refused:
		// the brackets must hold a number only).
		if (n.size() > 3 && n[0] == 'c' && n[1] == '[' && n.back() == ']')
		{
			n = "c" + n.substr(2, n.size() - 3);
			if (n.size() == 1)
				return false;
		}
		switch (n.empty() ? 0 : n[0])
		{
		case 'r': type = D3DSPR_TEMP; return num(1, number);
		case 'v': type = D3DSPR_INPUT; return num(1, number);
		case 'c': type = D3DSPR_CONST; return num(1, number);
		case 't': if (!pixel) return false; type = D3DSPR_TEXTURE; return num(1, number);
		default: return false;
		}
	}

	static int component(char c)
	{
		switch (c)
		{
		case 'x': case 'r': return 0;
		case 'y': case 'g': return 1;
		case 'z': case 'b': return 2;
		case 'w': case 'a': return 3;
		default: return -1;
		}
	}

	/// How many registers of TYPE the version has.
	DWORD registerCount(DWORD type) const
	{
		if (pixel)
			switch (type)
			{
			case D3DSPR_TEMP: return minor == 4 ? 6 : 2;
			case D3DSPR_INPUT: return 2;
			case D3DSPR_CONST: return 8;
			case D3DSPR_TEXTURE: return minor == 4 ? 6 : 4;
			default: return 0;
			}
		switch (type)
		{
		case D3DSPR_TEMP: return 12;
		case D3DSPR_INPUT: return 16;
		case D3DSPR_CONST: return 96;
		case D3DSPR_ADDR: return 1;
		case D3DSPR_RASTOUT: return 3;
		case D3DSPR_ATTROUT: return 2;
		case D3DSPR_TEXCRDOUT: return 8;
		default: return 0;
		}
	}

	static std::string typeName(DWORD type, bool pixel)
	{
		switch (type)
		{
		case D3DSPR_TEMP: return "r";
		case D3DSPR_INPUT: return "v";
		case D3DSPR_CONST: return "c";
		case D3DSPR_TEXTURE: return pixel ? "t" : "a";
		case D3DSPR_RASTOUT: return "o(Pos/Fog/Pts)";
		case D3DSPR_ATTROUT: return "oD";
		case D3DSPR_TEXCRDOUT: return "oT";
		default: return "?";
		}
	}

	/// The register's number within the version's range.
	bool inRange(int line, const std::string &text, DWORD type, DWORD number)
	{
		if (number >= registerCount(type))
			return fail(line, "register '" + text + "' out of range for this shader version (" + typeName(type, pixel) + "0-"
				+ typeName(type, pixel) + std::to_string(registerCount(type) - 1) + ")");
		return true;
	}

	bool destination(int line, std::string text, DWORD modifiers, DWORD &out)
	{
		DWORD mask = D3DSP_WRITEMASK_ALL;
		const size_t dot = text.find('.');
		if (dot != std::string::npos)
		{
			mask = 0;
			int last = -1;
			for (size_t i = dot + 1; i < text.size(); ++i)
			{
				const int c = component(char(std::tolower(static_cast<unsigned char>(text[i]))));
				if (c < 0 || c <= last)
					return fail(line, "invalid write mask '" + text.substr(dot) + "'");
				mask |= DWORD(D3DSP_WRITEMASK_0) << c;
				last = c;
			}
			if (mask == 0)
				return fail(line, "empty write mask in '" + text + "'");
			text.erase(dot);
		}
		DWORD type = 0, number = 0;
		if (!reg(text, type, number))
			return fail(line, "invalid destination register '" + text + "'");
		if (!inRange(line, text, type, number))
			return false;
		destType = type;
		destNumber = number;
		out = 0x80000000u | type | number | mask | modifiers;
		return true;
	}

	bool source(int line, std::string text, DWORD &out)
	{
		swizzleLength = 0;
		DWORD mod = D3DSPSM_NONE;
		bool negate = false, complement = false;
		if (!text.empty() && text[0] == '-')
			negate = true, text.erase(0, 1);
		if (text.size() > 2 && text[0] == '1' && text[1] == '-')
			complement = true, text.erase(0, 2);
		DWORD swizzle = D3DSP_NOSWIZZLE;
		const size_t dot = text.find('.');
		std::string suffix;
		if (dot != std::string::npos)
		{
			std::string sw = text.substr(dot + 1);
			text.erase(dot);
			const size_t us = sw.find('_');
			if (us != std::string::npos)
				suffix = sw.substr(us), sw.erase(us);
			// One to four components, the last replicated (vs.1.1's .xy is
			// x y y y, as the retail wave.vso encodes it); pixel shaders take
			// one or four, and three as ps.1.4's texld / texcrd selectors
			// (checkSource).
			int c[4];
			if (!sw.empty() && sw.size() <= 4)
				for (int i = 0; i < 4; ++i)
					c[i] = component(char(std::tolower(static_cast<unsigned char>(sw[std::min(size_t(i), sw.size() - 1)]))));
			else
				return fail(line, "invalid swizzle '." + sw + "'");
			swizzleLength = int(sw.size());
			swizzle = 0;
			for (int i = 0; i < 4; ++i)
			{
				if (c[i] < 0)
					return fail(line, "invalid swizzle '." + sw + "'");
				swizzle |= DWORD(c[i]) << (D3DSP_SWIZZLE_SHIFT + 2 * i);
			}
		}
		const size_t us = text.find('_');
		if (us != std::string::npos)
			suffix = text.substr(us) + suffix, text.erase(us);
		if (suffix == "_bias")
			mod = negate ? D3DSPSM_BIASNEG : D3DSPSM_BIAS;
		else if (suffix == "_bx2")
			mod = negate ? D3DSPSM_SIGNNEG : D3DSPSM_SIGN;
		else if (suffix == "_x2")
			mod = negate ? D3DSPSM_X2NEG : D3DSPSM_X2;
		else if (suffix == "_dz" || suffix == "_db")
			mod = D3DSPSM_DZ;
		else if (suffix == "_dw" || suffix == "_da")
			mod = D3DSPSM_DW;
		else if (!suffix.empty())
			return fail(line, "invalid source modifier '" + suffix + "'");
		else if (negate)
			mod = D3DSPSM_NEG;
		if (complement)
		{
			if (mod != D3DSPSM_NONE)
				return fail(line, "1- with another source modifier");
			mod = D3DSPSM_COMP;
		}
		if ((mod == D3DSPSM_DZ || mod == D3DSPSM_DW) && negate)
			return fail(line, "negated _dz / _dw");
		if ((mod == D3DSPSM_DZ || mod == D3DSPSM_DW) && !(pixel && minor == 4))
			return fail(line, "_dz / _dw before ps.1.4");
		if (!pixel && mod != D3DSPSM_NONE && mod != D3DSPSM_NEG)
			return fail(line, "vertex shaders have no source modifier but negation");
		DWORD type = 0, number = 0;
		if (!reg(text, type, number))
			return fail(line, "invalid source register '" + text + "'");
		// Sources: temporaries, inputs, constants (and texture registers in
		// pixel shaders); never an output or the address register.
		if (!(type == D3DSPR_TEMP || type == D3DSPR_INPUT || type == D3DSPR_CONST || (pixel && type == D3DSPR_TEXTURE)))
			return fail(line, "'" + text + "' cannot be a source");
		if (!inRange(line, text, type, number))
			return false;
		out = 0x80000000u | type | number | swizzle | DWORD(mod);
		return true;
	}

	/// Whether TYPE may be OP's destination in this version.
	bool destinationClass(DWORD opcode, DWORD type) const
	{
		if (!pixel)
			return type == D3DSPR_TEMP || type == D3DSPR_RASTOUT || type == D3DSPR_ATTROUT || type == D3DSPR_TEXCRDOUT
				|| (type == D3DSPR_ADDR && opcode == D3DSIO_MOV);
		const bool texOp = (opcode >= D3DSIO_TEXCOORD && opcode <= D3DSIO_TEXM3x3VSPEC) || opcode == D3DSIO_TEXREG2RGB
			|| opcode == D3DSIO_TEXDP3TEX || opcode == D3DSIO_TEXM3x2DEPTH || opcode == D3DSIO_TEXDP3
			|| opcode == D3DSIO_TEXM3x3 || opcode == D3DSIO_TEXDEPTH;
		if (opcode == D3DSIO_TEXKILL)
			return type == D3DSPR_TEXTURE || (minor == 4 && type == D3DSPR_TEMP);
		if (minor == 4)
			return type == D3DSPR_TEMP;	// texld, texcrd, texdepth and arithmetic write r registers
		return texOp ? type == D3DSPR_TEXTURE : (type == D3DSPR_TEMP || type == D3DSPR_TEXTURE);
	}

	/// Whether SRC (a source token) may be operand INDEX of OP in this
	/// version (the D3D8 pixel shader reference; the header lists the rules).
	bool checkSource(int line, const Op &op, int index, DWORD src, const std::string &text)
	{
		if (!pixel)
			return true;	// vertex shaders: source() checked the classes; any swizzle
		if (swizzleLength == 2)
			return fail(line, "'" + text + "': invalid swizzle (pixel shaders: one or four components)");
		const DWORD type = src & D3DSP_REGTYPE_MASK, number = src & D3DSP_REGNUM_MASK;
		const DWORD mod = src & D3DSP_SRCMOD_MASK, swizzle = src & D3DSP_SWIZZLE_MASK;
		const bool tReg = type == D3DSPR_TEXTURE, rReg = type == D3DSPR_TEMP;
		const bool divide = mod == D3DSPSM_DZ || mod == D3DSPSM_DW;
		const DWORD xyz = 0xa4u << D3DSP_SWIZZLE_SHIFT, xyw = 0xf4u << D3DSP_SWIZZLE_SHIFT;
		const std::string where = "'" + text + "' as source " + std::to_string(index + 1) + " of '" + op.name + "'";
		if (minor == 4)
		{
			if (op.opcode == D3DSIO_TEX || op.opcode == D3DSIO_TEXCOORD)	// texld, texcrd
			{
				if (!tReg && !(rReg && op.opcode == D3DSIO_TEX))
					return fail(line, where + ": " + (op.opcode == D3DSIO_TEX ? "texld reads t registers (r registers in phase 2)"
						: "texcrd reads t registers"));
				const bool sel = swizzleLength == 0 || (swizzleLength == 3 && (swizzle == xyz || swizzle == xyw));
				if (!sel)
					return fail(line, where + ": the selectors are .xyz and .xyw");
				if (rReg && swizzleLength && swizzle != xyz)
					return fail(line, where + ": an r register is read .xyz");
				if (mod == D3DSPSM_DZ && swizzleLength && swizzle != xyz)
					return fail(line, where + ": _dz goes with .xyz");
				if (mod == D3DSPSM_DW && ((swizzleLength && swizzle != xyw) || !tReg))
					return fail(line, where + ": _dw goes with .xyw, on a t register");
				if (mod != D3DSPSM_NONE && !divide)
					return fail(line, where + ": no modifier but _dz / _dw");
				if (rReg)
					phase2Only(line, "texld of an r register");
				return true;
			}
			// Arithmetic (and bem): r and c registers, v in phase 2; never t.
			if (tReg)
				return fail(line, where + ": ps.1.4 arithmetic does not read t registers (texcrd / texld first)");
			if (divide)
				return fail(line, where + ": _dz / _dw only on texld / texcrd sources");
			if (swizzleLength == 3)
				return fail(line, where + ": selectors only on texld / texcrd sources");
			if (type == D3DSPR_INPUT)
				phase2Only(line, "a v register");
			return true;
		}
		if (swizzleLength == 3)
			return fail(line, where + ": invalid swizzle");
		const bool texAddress = op.opcode == D3DSIO_TEXBEM || op.opcode == D3DSIO_TEXBEML || op.opcode == D3DSIO_TEXREG2AR
			|| op.opcode == D3DSIO_TEXREG2GB || op.opcode == D3DSIO_TEXREG2RGB || op.opcode == D3DSIO_TEXM3x2PAD
			|| op.opcode == D3DSIO_TEXM3x2TEX || op.opcode == D3DSIO_TEXM3x2DEPTH || op.opcode == D3DSIO_TEXM3x3PAD
			|| op.opcode == D3DSIO_TEXM3x3TEX || op.opcode == D3DSIO_TEXM3x3SPEC || op.opcode == D3DSIO_TEXM3x3VSPEC
			|| op.opcode == D3DSIO_TEXM3x3 || op.opcode == D3DSIO_TEXDP3 || op.opcode == D3DSIO_TEXDP3TEX;
		if (!texAddress)
			return true;	// ps.1.0-1.3 arithmetic: r, t, c and v registers
		if (op.opcode == D3DSIO_TEXM3x3SPEC && index == 1)
		{
			if (type != D3DSPR_CONST || mod != D3DSPSM_NONE || swizzleLength)
				return fail(line, where + ": the eye-ray vector is a constant register");
			return true;
		}
		if (!tReg)
			return fail(line, where + ": texture address instructions read t registers");
		if (number >= destNumber)
			return fail(line, where + ": the source's t register must be numbered below the destination's");
		if ((mod != D3DSPSM_NONE && mod != D3DSPSM_SIGN) || swizzleLength)
			return fail(line, where + ": no modifier but _bx2, no swizzle");
		return true;
	}

	/// Notes the first use of what ps.1.4 allows in phase 2 only; the phase
	/// instruction refuses the shader if one came before it.
	void phase2Only(int line, const std::string &what)
	{
		if (!phaseSeen && phase2Line == 0)
		{
			phase2Line = line;
			phase2What = what;
		}
	}

	bool statement(int line, std::string text)
	{
		// Split into words on whitespace and commas.
		std::vector<std::string> words;
		std::string w;
		for (char c : text)
		{
			if (std::isspace(static_cast<unsigned char>(c)) || c == ',')
			{
				if (!w.empty())
					words.push_back(w), w.clear();
			}
			else
				w += c;
		}
		if (!w.empty())
			words.push_back(w);
		if (words.empty())
			return true;
		std::string op = words[0];
		for (char &c : op)
			c = char(std::tolower(static_cast<unsigned char>(c)));
		if (tokens.empty())
		{
			// The version first.
			if (op.size() == 6 && (op.compare(0, 3, "ps.") == 0 || op.compare(0, 3, "vs.") == 0) && op[3] == '1' && op[4] == '.'
				&& op[5] >= '0' && op[5] <= '4')
			{
				pixel = op[0] == 'p';
				minor = op[5] - '0';
				if (!pixel && minor > 1)
					return fail(line, "unknown version '" + words[0] + "'");
				tokens.push_back(pixel ? D3DPS_VERSION(1, DWORD(minor)) : D3DVS_VERSION(1, DWORD(minor)));
				return words.size() == 1 || fail(line, "unexpected text after the version");
			}
			return fail(line, "the shader must start with its version (ps.1.x or vs.1.x)");
		}
		bool coissue = false;
		if (!op.empty() && op[0] == '+')
		{
			coissue = true;
			op.erase(0, 1);
			if (op.empty())
			{
				words.erase(words.begin());
				if (words.empty())
					return fail(line, "'+' without an instruction");
				op = words[0];
				for (char &c : op)
					c = char(std::tolower(static_cast<unsigned char>(c)));
			}
		}
		// Destination modifiers are suffixes of the instruction name: at most
		// one shift and one _sat; _x8 / _d4 / _d8 are ps.1.4's; vertex shaders
		// have none.
		DWORD dstMod = 0;
		bool saturate = false, shifted = false;
		for (;;)
		{
			const size_t us = op.rfind('_');
			if (us == std::string::npos)
				break;
			const std::string m = op.substr(us);
			DWORD shift = 0;
			if (m == "_sat")
			{
				if (saturate)
					return fail(line, "_sat given twice");
				saturate = true;
				dstMod |= D3DSPDM_SATURATE;
			}
			else if (m == "_x2")
				shift = 1;
			else if (m == "_x4")
				shift = 2;
			else if (m == "_x8")
				shift = 3;
			else if (m == "_d2")
				shift = 0xf;
			else if (m == "_d4")
				shift = 0xe;
			else if (m == "_d8")
				shift = 0xd;
			else
				break;
			if (shift)
			{
				if (shifted)
					return fail(line, "more than one shift ('" + words[0] + "')");
				if ((shift == 3 || shift == 0xe || shift == 0xd) && !(pixel && minor == 4))
					return fail(line, "'" + m + "' before ps.1.4");
				shifted = true;
				dstMod |= shift << D3DSP_DSTSHIFT_SHIFT;
			}
			op.erase(us);
		}
		if (dstMod && !pixel)
			return fail(line, "vertex shaders have no destination modifiers ('" + words[0] + "')");
		if (op == "def")
		{
			if (dstMod)
				return fail(line, "def takes no modifier ('" + words[0] + "')");
			if (words.size() != 6)
				return fail(line, "def takes a constant register and four values");
			DWORD dst = 0;
			if (!destination(line, words[1], 0, dst))
				return false;
			if (destType != D3DSPR_CONST)
				return fail(line, "def defines constant registers only ('" + words[1] + "')");
			tokens.push_back(D3DSIO_DEF);
			tokens.push_back(dst);
			for (int i = 0; i < 4; ++i)
			{
				char *end = nullptr;
				const float f = std::strtof(words[size_t(2 + i)].c_str(), &end);
				if (!end || *end)
					return fail(line, "invalid value '" + words[size_t(2 + i)] + "'");
				DWORD bits;
				std::memcpy(&bits, &f, sizeof(bits));
				tokens.push_back(bits);
			}
			return true;
		}
		const Op *found = nullptr;
		for (const Op &o : kOps)
			if (op == o.name)
				found = &o;
		if (!found)
			return fail(line, "unknown instruction '" + words[0] + "'");
		if (pixel ? !found->pixel || minor < found->minMinor || minor > found->maxMinor : !found->vertex)
			return fail(line, "'" + std::string(found->name) + "' is not an instruction of this shader version");
		const size_t params = (found->noDest ? 0 : 1) + size_t(found->sources);
		if (words.size() - 1 != params)
			return fail(line, "'" + std::string(found->name) + "' takes " + std::to_string(params) + " parameter(s)");
		if (found->opcode == D3DSIO_PHASE)
		{
			if (phaseSeen)
				return fail(line, "phase given twice");
			if (phase2Line)
				return fail(phase2Line, phase2What + " in phase 1 (before phase)");
			phaseSeen = true;
		}
		tokens.push_back(found->opcode | (coissue ? D3DSI_COISSUE : 0));
		if (!found->noDest)
		{
			DWORD dst = 0;
			if (!destination(line, words[1], dstMod, dst))
				return false;
			if (!destinationClass(found->opcode, destType))
				return fail(line, "'" + words[1] + "' cannot be the destination of '" + found->name + "' in this version");
			tokens.push_back(dst);
		}
		else if (dstMod)
			return fail(line, "'" + std::string(found->name) + "' takes no modifier");
		for (int i = 0; i < found->sources; ++i)
		{
			DWORD src = 0;
			if (!source(line, words[size_t(2 + i)], src) || !checkSource(line, *found, i, src, words[size_t(2 + i)]))
				return false;
			tokens.push_back(src);
		}
		return true;
	}
};

void setBuffer(LPD3DXBUFFER *out, const void *data, size_t size)
{
	if (!out)
		return;
	const BYTE *p = static_cast<const BYTE *>(data);
	*out = new Buffer(std::vector<BYTE>(p, p + size));
}

} // namespace

HRESULT WINAPI D3DXAssembleShader(LPCVOID srcData, UINT srcDataLen, DWORD, LPD3DXBUFFER *constants,
	LPD3DXBUFFER *compiledShader, LPD3DXBUFFER *compilationErrors)
{
	if (constants)
		*constants = nullptr;
	if (compiledShader)
		*compiledShader = nullptr;
	if (compilationErrors)
		*compilationErrors = nullptr;
	if (!srcData || srcDataLen == 0)
		return D3DERR_INVALIDCALL;
	// Every allocation (the text, the assembler's tables, the buffers) may
	// fail: E_OUTOFMEMORY, and no buffer handed out.
	return d3d8shim::guarded([&]() -> HRESULT {
		const std::string text(static_cast<const char *>(srcData), srcDataLen);
		Assembler a;
		int lineNumber = 1;
		bool ok = true;
		std::string line;
		for (size_t i = 0; i <= text.size() && ok; ++i)
		{
			const char c = i < text.size() ? text[i] : '\n';
			if (c != '\n')
			{
				line += c;
				continue;
			}
			// Comments: ';' and '//' to the end of the line.
			size_t cut = line.find(';');
			const size_t slashes = line.find("//");
			if (slashes != std::string::npos && (cut == std::string::npos || slashes < cut))
				cut = slashes;
			if (cut != std::string::npos)
				line.erase(cut);
			ok = a.statement(lineNumber, line);
			line.clear();
			++lineNumber;
		}
		if (ok && a.tokens.empty())
			ok = a.fail(lineNumber, "no version");
		if (!ok)
		{
			const std::string message = "D3DXAssembleShader" + a.error + "\n";
			setBuffer(compilationErrors, message.c_str(), message.size() + 1);
			return D3DXERR_INVALIDDATA;
		}
		a.tokens.push_back(D3DPS_END());
		setBuffer(compiledShader, a.tokens.data(), a.tokens.size() * sizeof(DWORD));
		return D3D_OK;
	});
}
