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

// The OpenGL 3.3 core entry points and enumerants the GL backend uses
// (internal). Declared here rather than taken from <GL/glcorearb.h>, which
// not every platform ships; the values are the Khronos registry's (copied
// from glcorearb.h). Functions are loaded at run time through a loader
// (SDL_GL_GetProcAddress): GLApi::load. With checking on (the tests'
// debug devices), every call is followed by glGetError and each error is
// counted with the name of the call that raised it.

#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

#if defined(_WIN32)
#define RB_GLAPIENTRY __stdcall
#else
#define RB_GLAPIENTRY
#endif

namespace rb
{
namespace gl
{

typedef unsigned int GLenum;
typedef unsigned char GLboolean;
typedef unsigned int GLbitfield;
typedef int GLint;
typedef int GLsizei;
typedef unsigned int GLuint;
typedef float GLfloat;
typedef double GLdouble;
typedef char GLchar;
typedef unsigned char GLubyte;
typedef std::ptrdiff_t GLintptr;
typedef std::ptrdiff_t GLsizeiptr;
typedef void (RB_GLAPIENTRY *GLDEBUGPROC)(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length,
	const GLchar *message, const void *userParam);

enum : GLenum
{
	GL_NO_ERROR = 0,
	GL_TRUE = 1,
	GL_FALSE = 0,
	GL_VENDOR = 0x1F00,
	GL_RENDERER = 0x1F01,
	GL_VERSION = 0x1F02,
	GL_SHADING_LANGUAGE_VERSION = 0x8B8C,
	GL_EXTENSIONS = 0x1F03,
	GL_NUM_EXTENSIONS = 0x821D,
	GL_MAJOR_VERSION = 0x821B,
	GL_MINOR_VERSION = 0x821C,
	GL_MAX_TEXTURE_SIZE = 0x0D33,
	GL_MAX_3D_TEXTURE_SIZE = 0x8073,
	GL_MAX_CUBE_MAP_TEXTURE_SIZE = 0x851C,
	GL_MAX_TEXTURE_IMAGE_UNITS = 0x8872,
	GL_MAX_TEXTURE_MAX_ANISOTROPY = 0x84FF,
	GL_POINT_SIZE_RANGE = 0x0B12,
	GL_DEPTH_TEST = 0x0B71,
	GL_STENCIL_TEST = 0x0B90,
	GL_BLEND = 0x0BE2,
	GL_CULL_FACE = 0x0B44,
	GL_SCISSOR_TEST = 0x0C11,
	GL_DEPTH_CLAMP = 0x864F,
	GL_CLIP_DISTANCE0 = 0x3000,
	GL_PROGRAM_POINT_SIZE = 0x8642,
	GL_DITHER = 0x0BD0,
	GL_MULTISAMPLE = 0x809D,
	GL_FRAMEBUFFER_SRGB = 0x8DB9,
	GL_TEXTURE_CUBE_MAP_SEAMLESS = 0x884F,
	GL_DEBUG_OUTPUT = 0x92E0,
	GL_DEBUG_OUTPUT_SYNCHRONOUS = 0x8242,
	GL_DONT_CARE = 0x1100,
	GL_DEBUG_SEVERITY_HIGH = 0x9146,
	GL_DEBUG_SEVERITY_MEDIUM = 0x9147,
	GL_DEBUG_SEVERITY_LOW = 0x9148,
	GL_DEBUG_SEVERITY_NOTIFICATION = 0x826B,
	GL_DEBUG_TYPE_ERROR = 0x824C,
	GL_POINT_SPRITE_COORD_ORIGIN = 0x8CA0,
	GL_LOWER_LEFT = 0x8CA1,
	GL_UPPER_LEFT = 0x8CA2,
	GL_NEGATIVE_ONE_TO_ONE = 0x935E,
	GL_ZERO_TO_ONE = 0x935F,
	GL_FIRST_VERTEX_CONVENTION = 0x8E4D,
	GL_CW = 0x0900,
	GL_CCW = 0x0901,
	GL_FRONT = 0x0404,
	GL_BACK = 0x0405,
	GL_FRONT_AND_BACK = 0x0408,
	GL_POINT = 0x1B00,
	GL_LINE = 0x1B01,
	GL_FILL = 0x1B02,
	GL_NEVER = 0x0200,
	GL_LESS = 0x0201,
	GL_EQUAL = 0x0202,
	GL_LEQUAL = 0x0203,
	GL_GREATER = 0x0204,
	GL_NOTEQUAL = 0x0205,
	GL_GEQUAL = 0x0206,
	GL_ALWAYS = 0x0207,
	GL_KEEP = 0x1E00,
	GL_ZERO = 0,
	GL_REPLACE = 0x1E01,
	GL_INCR = 0x1E02,
	GL_DECR = 0x1E03,
	GL_INVERT = 0x150A,
	GL_INCR_WRAP = 0x8507,
	GL_DECR_WRAP = 0x8508,
	GL_ONE = 1,
	GL_SRC_COLOR = 0x0300,
	GL_ONE_MINUS_SRC_COLOR = 0x0301,
	GL_SRC_ALPHA = 0x0302,
	GL_ONE_MINUS_SRC_ALPHA = 0x0303,
	GL_DST_ALPHA = 0x0304,
	GL_ONE_MINUS_DST_ALPHA = 0x0305,
	GL_DST_COLOR = 0x0306,
	GL_ONE_MINUS_DST_COLOR = 0x0307,
	GL_SRC_ALPHA_SATURATE = 0x0308,
	GL_FUNC_ADD = 0x8006,
	GL_FUNC_SUBTRACT = 0x800A,
	GL_FUNC_REVERSE_SUBTRACT = 0x800B,
	GL_MIN = 0x8007,
	GL_MAX = 0x8008,
	GL_POINTS = 0x0000,
	GL_LINES = 0x0001,
	GL_LINE_STRIP = 0x0003,
	GL_TRIANGLES = 0x0004,
	GL_TRIANGLE_STRIP = 0x0005,
	GL_TRIANGLE_FAN = 0x0006,
	GL_BYTE = 0x1400,
	GL_UNSIGNED_BYTE = 0x1401,
	GL_UNSIGNED_SHORT = 0x1403,
	GL_UNSIGNED_INT = 0x1405,
	GL_FLOAT = 0x1406,
	GL_RGBA = 0x1908,
	GL_RGB = 0x1907,
	GL_BGRA = 0x80E1,
	GL_BGR = 0x80E0,
	GL_RED = 0x1903,
	GL_DEPTH_STENCIL = 0x84F9,
	GL_RGBA8 = 0x8058,
	GL_RGB8 = 0x8051,
	GL_RGBA32F = 0x8814,
	GL_RGBA16F = 0x881A,
	GL_RGB565 = 0x8D62,
	GL_RGB5_A1 = 0x8057,
	GL_RGBA4 = 0x8056,
	GL_DEPTH24_STENCIL8 = 0x88F0,
	GL_UNSIGNED_SHORT_5_6_5 = 0x8363,
	GL_UNSIGNED_SHORT_1_5_5_5_REV = 0x8366,
	GL_UNSIGNED_SHORT_4_4_4_4_REV = 0x8365,
	GL_UNSIGNED_INT_24_8 = 0x84FA,
	GL_COMPRESSED_RGB_S3TC_DXT1_EXT = 0x83F0,
	GL_COMPRESSED_RGBA_S3TC_DXT1_EXT = 0x83F1,
	GL_COMPRESSED_RGBA_S3TC_DXT3_EXT = 0x83F2,
	GL_COMPRESSED_RGBA_S3TC_DXT5_EXT = 0x83F3,
	GL_TEXTURE_2D = 0x0DE1,
	GL_TEXTURE_3D = 0x806F,
	GL_TEXTURE_CUBE_MAP = 0x8513,
	GL_TEXTURE_CUBE_MAP_POSITIVE_X = 0x8515,
	GL_TEXTURE0 = 0x84C0,
	GL_TEXTURE_MIN_FILTER = 0x2801,
	GL_TEXTURE_MAG_FILTER = 0x2800,
	GL_TEXTURE_WRAP_S = 0x2802,
	GL_TEXTURE_WRAP_T = 0x2803,
	GL_TEXTURE_WRAP_R = 0x8072,
	GL_TEXTURE_BORDER_COLOR = 0x1004,
	GL_TEXTURE_LOD_BIAS = 0x8501,
	GL_TEXTURE_MIN_LOD = 0x813A,
	GL_TEXTURE_MAX_LOD = 0x813B,
	GL_TEXTURE_BASE_LEVEL = 0x813C,
	GL_TEXTURE_MAX_LEVEL = 0x813D,
	GL_TEXTURE_MAX_ANISOTROPY = 0x84FE,
	GL_TEXTURE_SWIZZLE_A = 0x8E45,
	GL_NEAREST = 0x2600,
	GL_LINEAR = 0x2601,
	GL_NEAREST_MIPMAP_NEAREST = 0x2700,
	GL_LINEAR_MIPMAP_NEAREST = 0x2701,
	GL_NEAREST_MIPMAP_LINEAR = 0x2702,
	GL_LINEAR_MIPMAP_LINEAR = 0x2703,
	GL_REPEAT = 0x2901,
	GL_MIRRORED_REPEAT = 0x8370,
	GL_CLAMP_TO_EDGE = 0x812F,
	GL_CLAMP_TO_BORDER = 0x812D,
	GL_MIRROR_CLAMP_TO_EDGE = 0x8743,
	GL_UNPACK_ALIGNMENT = 0x0CF5,
	GL_PACK_ALIGNMENT = 0x0D05,
	GL_UNPACK_ROW_LENGTH = 0x0CF2,
	GL_ARRAY_BUFFER = 0x8892,
	GL_ELEMENT_ARRAY_BUFFER = 0x8893,
	GL_STATIC_DRAW = 0x88E4,
	GL_DYNAMIC_DRAW = 0x88E8,
	GL_STREAM_DRAW = 0x88E0,
	GL_FRAMEBUFFER = 0x8D40,
	GL_READ_FRAMEBUFFER = 0x8CA8,
	GL_DRAW_FRAMEBUFFER = 0x8CA9,
	GL_RENDERBUFFER = 0x8D41,
	GL_COLOR_ATTACHMENT0 = 0x8CE0,
	GL_DEPTH_STENCIL_ATTACHMENT = 0x821A,
	GL_FRAMEBUFFER_COMPLETE = 0x8CD5,
	GL_COLOR_BUFFER_BIT = 0x00004000,
	GL_DEPTH_BUFFER_BIT = 0x00000100,
	GL_STENCIL_BUFFER_BIT = 0x00000400,
	GL_VERTEX_SHADER = 0x8B31,
	GL_FRAGMENT_SHADER = 0x8B30,
	GL_COMPILE_STATUS = 0x8B81,
	GL_LINK_STATUS = 0x8B82,
	GL_INFO_LOG_LENGTH = 0x8B84,
	GL_CONTEXT_FLAGS = 0x821E,
	GL_CONTEXT_FLAG_DEBUG_BIT = 0x00000002,
	GL_NONE = 0,
	GL_INVALID_ENUM = 0x0500,
	GL_INVALID_VALUE = 0x0501,
	GL_INVALID_OPERATION = 0x0502,
	GL_OUT_OF_MEMORY = 0x0505,
	GL_INVALID_FRAMEBUFFER_OPERATION = 0x0506,
	GL_BACK_LEFT = 0x0402,
};

// X(return type, name, (parameters), (arguments))
#define RB_GL_FUNCTIONS(X) \
	X(GLenum, GetError, (), ()) \
	X(const GLubyte *, GetString, (GLenum name), (name)) \
	X(const GLubyte *, GetStringi, (GLenum name, GLuint i), (name, i)) \
	X(void, GetIntegerv, (GLenum p, GLint *v), (p, v)) \
	X(void, GetFloatv, (GLenum p, GLfloat *v), (p, v)) \
	X(void, Enable, (GLenum c), (c)) \
	X(void, Disable, (GLenum c), (c)) \
	X(void, Viewport, (GLint x, GLint y, GLsizei w, GLsizei h), (x, y, w, h)) \
	X(void, Scissor, (GLint x, GLint y, GLsizei w, GLsizei h), (x, y, w, h)) \
	X(void, DepthRange, (GLdouble n, GLdouble f), (n, f)) \
	X(void, ClearColor, (GLfloat r, GLfloat g, GLfloat b, GLfloat a), (r, g, b, a)) \
	X(void, ClearDepth, (GLdouble d), (d)) \
	X(void, ClearStencil, (GLint s), (s)) \
	X(void, Clear, (GLbitfield m), (m)) \
	X(void, ColorMask, (GLboolean r, GLboolean g, GLboolean b, GLboolean a), (r, g, b, a)) \
	X(void, DepthMask, (GLboolean f), (f)) \
	X(void, DepthFunc, (GLenum f), (f)) \
	X(void, StencilFunc, (GLenum f, GLint r, GLuint m), (f, r, m)) \
	X(void, StencilOp, (GLenum a, GLenum b, GLenum c), (a, b, c)) \
	X(void, StencilMask, (GLuint m), (m)) \
	X(void, BlendFuncSeparate, (GLenum a, GLenum b, GLenum c, GLenum d), (a, b, c, d)) \
	X(void, BlendEquation, (GLenum m), (m)) \
	X(void, CullFace, (GLenum m), (m)) \
	X(void, FrontFace, (GLenum m), (m)) \
	X(void, PolygonMode, (GLenum f, GLenum m), (f, m)) \
	X(void, PixelStorei, (GLenum p, GLint v), (p, v)) \
	X(void, ReadPixels, (GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum t, void *p), (x, y, w, h, f, t, p)) \
	X(void, Finish, (), ()) \
	X(void, Flush, (), ()) \
	X(void, ProvokingVertex, (GLenum m), (m)) \
	X(void, PointParameteri, (GLenum p, GLint v), (p, v)) \
	X(void, GenTextures, (GLsizei n, GLuint *t), (n, t)) \
	X(void, DeleteTextures, (GLsizei n, const GLuint *t), (n, t)) \
	X(void, BindTexture, (GLenum target, GLuint t), (target, t)) \
	X(void, ActiveTexture, (GLenum u), (u)) \
	X(void, TexImage2D, (GLenum t, GLint l, GLint i, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum ty, const void *p), (t, l, i, w, h, b, f, ty, p)) \
	X(void, TexImage3D, (GLenum t, GLint l, GLint i, GLsizei w, GLsizei h, GLsizei d, GLint b, GLenum f, GLenum ty, const void *p), (t, l, i, w, h, d, b, f, ty, p)) \
	X(void, TexSubImage2D, (GLenum t, GLint l, GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum ty, const void *p), (t, l, x, y, w, h, f, ty, p)) \
	X(void, TexSubImage3D, (GLenum t, GLint l, GLint x, GLint y, GLint z, GLsizei w, GLsizei h, GLsizei d, GLenum f, GLenum ty, const void *p), (t, l, x, y, z, w, h, d, f, ty, p)) \
	X(void, CompressedTexImage2D, (GLenum t, GLint l, GLenum i, GLsizei w, GLsizei h, GLint b, GLsizei s, const void *p), (t, l, i, w, h, b, s, p)) \
	X(void, CompressedTexSubImage2D, (GLenum t, GLint l, GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLsizei s, const void *p), (t, l, x, y, w, h, f, s, p)) \
	X(void, TexParameteri, (GLenum t, GLenum p, GLint v), (t, p, v)) \
	X(void, GenSamplers, (GLsizei n, GLuint *s), (n, s)) \
	X(void, DeleteSamplers, (GLsizei n, const GLuint *s), (n, s)) \
	X(void, BindSampler, (GLuint u, GLuint s), (u, s)) \
	X(void, SamplerParameteri, (GLuint s, GLenum p, GLint v), (s, p, v)) \
	X(void, SamplerParameterf, (GLuint s, GLenum p, GLfloat v), (s, p, v)) \
	X(void, SamplerParameterfv, (GLuint s, GLenum p, const GLfloat *v), (s, p, v)) \
	X(void, GenBuffers, (GLsizei n, GLuint *b), (n, b)) \
	X(void, DeleteBuffers, (GLsizei n, const GLuint *b), (n, b)) \
	X(void, BindBuffer, (GLenum t, GLuint b), (t, b)) \
	X(void, BufferData, (GLenum t, GLsizeiptr s, const void *d, GLenum u), (t, s, d, u)) \
	X(void, BufferSubData, (GLenum t, GLintptr o, GLsizeiptr s, const void *d), (t, o, s, d)) \
	X(void, GenVertexArrays, (GLsizei n, GLuint *a), (n, a)) \
	X(void, DeleteVertexArrays, (GLsizei n, const GLuint *a), (n, a)) \
	X(void, BindVertexArray, (GLuint a), (a)) \
	X(void, EnableVertexAttribArray, (GLuint i), (i)) \
	X(void, DisableVertexAttribArray, (GLuint i), (i)) \
	X(void, VertexAttribPointer, (GLuint i, GLint s, GLenum t, GLboolean n, GLsizei st, const void *p), (i, s, t, n, st, p)) \
	X(void, VertexAttrib4f, (GLuint i, GLfloat x, GLfloat y, GLfloat z, GLfloat w), (i, x, y, z, w)) \
	X(void, DrawArrays, (GLenum m, GLint f, GLsizei c), (m, f, c)) \
	X(void, DrawElementsBaseVertex, (GLenum m, GLsizei c, GLenum t, const void *i, GLint b), (m, c, t, i, b)) \
	X(void, GenFramebuffers, (GLsizei n, GLuint *f), (n, f)) \
	X(void, DeleteFramebuffers, (GLsizei n, const GLuint *f), (n, f)) \
	X(void, BindFramebuffer, (GLenum t, GLuint f), (t, f)) \
	X(void, FramebufferTexture2D, (GLenum t, GLenum a, GLenum tt, GLuint tex, GLint l), (t, a, tt, tex, l)) \
	X(void, FramebufferRenderbuffer, (GLenum t, GLenum a, GLenum rt, GLuint r), (t, a, rt, r)) \
	X(GLenum, CheckFramebufferStatus, (GLenum t), (t)) \
	X(void, GenRenderbuffers, (GLsizei n, GLuint *r), (n, r)) \
	X(void, DeleteRenderbuffers, (GLsizei n, const GLuint *r), (n, r)) \
	X(void, BindRenderbuffer, (GLenum t, GLuint r), (t, r)) \
	X(void, RenderbufferStorage, (GLenum t, GLenum f, GLsizei w, GLsizei h), (t, f, w, h)) \
	X(void, BlitFramebuffer, (GLint a, GLint b, GLint c, GLint d, GLint e, GLint f, GLint g, GLint h, GLbitfield m, GLenum fl), (a, b, c, d, e, f, g, h, m, fl)) \
	X(void, DrawBuffer, (GLenum b), (b)) \
	X(void, ReadBuffer, (GLenum b), (b)) \
	X(GLuint, CreateShader, (GLenum t), (t)) \
	X(void, ShaderSource, (GLuint s, GLsizei n, const GLchar *const *str, const GLint *len), (s, n, str, len)) \
	X(void, CompileShader, (GLuint s), (s)) \
	X(void, GetShaderiv, (GLuint s, GLenum p, GLint *v), (s, p, v)) \
	X(void, GetShaderInfoLog, (GLuint s, GLsizei b, GLsizei *l, GLchar *log), (s, b, l, log)) \
	X(void, DeleteShader, (GLuint s), (s)) \
	X(GLuint, CreateProgram, (), ()) \
	X(void, AttachShader, (GLuint p, GLuint s), (p, s)) \
	X(void, DetachShader, (GLuint p, GLuint s), (p, s)) \
	X(void, LinkProgram, (GLuint p), (p)) \
	X(void, GetProgramiv, (GLuint p, GLenum q, GLint *v), (p, q, v)) \
	X(void, GetProgramInfoLog, (GLuint p, GLsizei b, GLsizei *l, GLchar *log), (p, b, l, log)) \
	X(void, DeleteProgram, (GLuint p), (p)) \
	X(void, UseProgram, (GLuint p), (p)) \
	X(GLint, GetUniformLocation, (GLuint p, const GLchar *n), (p, n)) \
	X(void, Uniform1i, (GLint l, GLint v), (l, v)) \
	X(void, Uniform1f, (GLint l, GLfloat v), (l, v)) \
	X(void, Uniform1fv, (GLint l, GLsizei n, const GLfloat *v), (l, n, v)) \
	X(void, Uniform2fv, (GLint l, GLsizei n, const GLfloat *v), (l, n, v)) \
	X(void, Uniform3fv, (GLint l, GLsizei n, const GLfloat *v), (l, n, v)) \
	X(void, Uniform4fv, (GLint l, GLsizei n, const GLfloat *v), (l, n, v)) \
	X(void, UniformMatrix3fv, (GLint l, GLsizei n, GLboolean t, const GLfloat *v), (l, n, t, v)) \
	X(void, UniformMatrix4fv, (GLint l, GLsizei n, GLboolean t, const GLfloat *v), (l, n, t, v))

// Optional: GL 4.5 / ARB_clip_control, GL 4.3 / KHR_debug, GL 4.5 /
// KHR_robustness (null when absent).
#define RB_GL_OPTIONAL_FUNCTIONS(X) \
	X(void, ClipControl, (GLenum o, GLenum d), (o, d)) \
	X(GLenum, GetGraphicsResetStatus, (), ()) \
	X(void, DebugMessageCallback, (GLDEBUGPROC cb, const void *user), (cb, user)) \
	X(void, DebugMessageControl, (GLenum s, GLenum t, GLenum sev, GLsizei n, const GLuint *ids, GLboolean e), (s, t, sev, n, ids, e))

struct GLApi;

/// A loaded entry point: calls it and, when the table checks, glGetError
/// after it (every error counted with the call's name).

template <class F> struct Entry;
template <class R, class... A> struct Entry<R (RB_GLAPIENTRY *)(A...)>
{
	typedef R (RB_GLAPIENTRY *Fn)(A...);
	Fn fn = nullptr;
	const char *name = "";
	GLApi *api = nullptr;
	inline R operator()(A... a) const;
	bool loaded() const { return fn != nullptr; }
};

struct GLApi
{
#define RB_GL_DECLARE(ret, name, params, args) typedef ret (RB_GLAPIENTRY *PFN_##name) params; Entry<PFN_##name> name;
	RB_GL_FUNCTIONS(RB_GL_DECLARE)
	RB_GL_OPTIONAL_FUNCTIONS(RB_GL_DECLARE)
#undef RB_GL_DECLARE
	bool check = false;			// glGetError after every call
	uint32_t errors = 0;		// errors glGetError reported
	/// Test-only (GLDevice::injectGLError): the call named injectName after
	/// injectSkip more is not made and reports GL_OUT_OF_MEMORY.
	const char *injectName = nullptr;
	uint32_t injectSkip = 0;
	uint32_t injected = 0;		// injected errors not yet drained
	bool injectNow(const char *name);
	char firstError[128] = {};	// the first: "name: 0x0502"
	char lastError[128] = {};

	/// Loads every entry point through LOOKUP (SDL_GL_GetProcAddress). False,
	/// with MISSING naming the first, when a required one is absent.
	bool load(void *(*lookup)(const char *name), const char **missing);
	/// Test-only (GLDevice::hideEntryPointForTest): the optional entry point
	/// NAME ("glGetGraphicsResetStatus") as if the driver did not export it.
	void forget(const char *name);
	/// Errors pending now (with checking off, the caller polls).
	void drainErrors(const char *where);
};

template <class R, class... A> inline R Entry<R (RB_GLAPIENTRY *)(A...)>::operator()(A... a) const
{
	if constexpr (std::is_void<R>::value)
	{
		if (api->injectName && api->injectNow(name))
		{
			if (api->check)
				api->drainErrors(name);
			return;
		}
		fn(a...);
		if (api->check)
			api->drainErrors(name);
	}
	else
	{
		R r = fn(a...);
		if (api->check && static_cast<const void *>(this) != static_cast<const void *>(&api->GetError))
			api->drainErrors(name);
		return r;
	}
}

} // namespace gl
} // namespace rb
