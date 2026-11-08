/* Reference build only: d3dx8d.dll for Wine, which has none. Every export
   reports itself on stderr (a headless replay should call none) and fails. */
#include <stdio.h>
typedef unsigned int U;
static void hit(const char *n) { fprintf(stderr, "d3dx8 stub: %s called\n", n); }
#define STUB(name, ...) __declspec(dllexport) long __stdcall name(__VA_ARGS__) { hit(#name); return 0x80004005L; }
#define STUBP(name, ...) __declspec(dllexport) void * __stdcall name(__VA_ARGS__) { hit(#name); return 0; }
STUB(D3DXAssembleShader, U a,U b,U c,U d,U e,U f)
STUB(D3DXCreateCubeTexture, U a,U b,U c,U d,U e,U f,U g)
STUB(D3DXCreateTexture, U a,U b,U c,U d,U e,U f,U g,U h)
STUB(D3DXCreateTextureFromFileExA, U a,U b,U c,U d,U e,U f,U g,U h,U i,U j,U k,U l,U m,U n)
STUB(D3DXCreateVolumeTexture, U a,U b,U c,U d,U e,U f,U g,U h,U i)
STUB(D3DXFilterTexture, U a,U b,U c,U d)
STUB(D3DXGetErrorStringA, U a,U b,U c)
__declspec(dllexport) U __stdcall D3DXGetFVFVertexSize(U a) { hit("D3DXGetFVFVertexSize"); return 0; }
STUB(D3DXLoadSurfaceFromSurface, U a,U b,U c,U d,U e,U f,U g,U h)
STUBP(D3DXMatrixInverse, U a,U b,U c)
STUBP(D3DXMatrixMultiply, U a,U b,U c)
STUBP(D3DXMatrixRotationZ, U a,U b)
STUBP(D3DXMatrixScaling, U a,U b,U c,U d)
STUBP(D3DXMatrixTranslation, U a,U b,U c,U d)
STUBP(D3DXMatrixTranspose, U a,U b)
STUBP(D3DXVec3Transform, U a,U b,U c)
STUBP(D3DXVec4Transform, U a,U b,U c)
