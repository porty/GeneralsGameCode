// The engine side of native_ww3d2_render_test (ww3d2_render.cpp): the game
// engine's file systems over a retail install's archives and the W3D file
// factory the renderer reads through (W3DFileSystem over TheFileSystem, as
// the game sets it up). Compiled like the engine (ww3d2_render_engine.cpp);
// this header is plain C++ so the renderer side, compiled against the D3D8
// shim, can include it.
#pragma once

#include <string>

namespace ww3d2_render
{

/// headless::Startup's memory, command line (-setCwd OVERLAY) and file
/// systems, BASE's archives loaded after the install's when BASE is not
/// empty (Zero Hour's ZH_Generals), then TheW3DFileSystem (which becomes
/// WWLib's _TheFileFactory). False when a step fails.
bool engineInit(const std::string &overlay, const std::string &base);
/// Undoes engineInit (TheW3DFileSystem first).
void engineShutdown();

} // namespace ww3d2_render
