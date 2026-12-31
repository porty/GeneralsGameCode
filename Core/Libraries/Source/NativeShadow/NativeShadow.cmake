# Native shadows of engine text (docs/renderer-backend-design.md, section 9,
# "Native shadows"): 64-bit fixes the engine's Windows-compiled files need
# natively, made without editing those files. Native builds only (the top
# level includes this file when not WIN32); a Windows build never sees it, so
# the Windows text and the Windows compile commands stay as they are.
#
# For each patched engine file a derived copy is generated at configure time
# under BUILD/native_shadow: the original's text with the patch applied
# (patches/NAME.old replaced by patches/NAME.new, which keeps every line where
# it is; patches/NAME.append added at the end). A file of the same directory
# that includes a shadowed file by its bare name ("mempool.h") would reach
# the original (a quoted include looks in the includer's directory first),
# so it is copied too, unchanged but for its includes of the directory's
# other files, which name the originals by absolute path: the closure of the
# patched files under "includes by bare name", computed here. Then, once the
# whole project is configured, every target's include directories get the
# shadow directory just before the original one (WWVegas, the root of
# "WWLib/..." includes, gets BUILD/native_shadow/core), and every target's
# sources the shadow copy instead of the original .cpp.
#
# Checks: configuration fails when a patch's text does not occur in its file
# exactly as often as declared (an upstream change there must be looked at);
# native_shadow_sources (Tests/Native) fails when a patched original differs
# from the one the patch was made against (its recorded SHA-256), and when
# any object of the build depends on an original that has a shadow (Ninja's
# dependency log). The originals stay byte-identical to upstream.
#
# What is shadowed (the reasons in the patches' text):
#   WWLib/mempool.h     ObjectPoolClass's objects after the block's link pointer
#   WWLib/buff.cpp      Buffer deletes the char array, not a void *
#   WWLib/cpudetect.cpp Init_Memory's figures from the system (were 0), also
#                       without CPUID (arm64, batch 45); a CPU
#                       signature for the detail level's tests (batch 41c)
#   WWLib/TARGA.h       the Targa 2.0 footer's and extension's 32-bit fields
#   WWMath/wwmath.h     Is_Valid_Double's 64-bit type (batch 51), Pow / Powf (with
#                       Lib/Trig.cpp's ACos / ASin: the C runtime's pow, acos
#                       and asin as the VC6 build gets them on Windows,
#                       Lib/VC6CrtMath.h; batches 44 and 54); every sine, cosine, tangent
#                       and arc from Lib/VC6Trig.h, wwmath.cpp's tables too
#                       (batch 53b)
#   WW3D2/FramGrab.cpp  ConvertFrame's 32-bit pixels and rows
#   WW3D2/render2dsentence.cpp  characters above U+FFFF (a 32-bit WCHAR, signed)
#   WW3D2/dx8renderer.cpp, .../Draw/W3DTank(Truck)Draw.cpp  the texture mapper
#                       downcast only when it is a linear offset mapper
#   GameEngine/.../UnicodeString.cpp  nextToken's copy of len characters; the
#                       wide formats formatted as MSVC's (also <game>/.../InGameUI.cpp,
#                       LocalFile.cpp's writeFormat)
#   GameEngine/.../LocalFile.cpp  wide-character reads and writes as UTF-16 units
#   <game>/WW3D2/ddsfile.h  the 124-byte DDS header (a 32-bit slot, not void *)
#   <game>/W3DDevice/GameClient/W3DGameClient.h  the SDL3 keyboard and mouse,
#                       the native display (batch 43), the video player
#                       (batch 42: w3dnative::createVideoPlayer)
#   GameEngine/.../GameMemoryNull.cpp  the nothrow forms of operator new/delete
#   GameEngineDevice/.../W3DParticleSys.cpp  a particle's angle to uint8 through Int
#   GameEngineDevice/.../W3DRadar.cpp  a stealthed unit's dot, the same (batch 48)
#   GameEngineDevice/.../W3DScreenshot.cpp  the Screenshots folder's separator
#   GameEngineDevice/.../W3DShaderManager.cpp  the detail level's chipset and
#                       CPU classes and its clock (testMinimumRequirements)
#   <game>/.../Shadow/W3DVolumetricShadow.cpp  a shadow caster cast to HLodClass
#                       only when it is one (batch 41b)
#   GameEngine/.../ParticleSys.cpp  a save keeps a finished system whose slave
#                       still runs (batch 48), however long the chain (48b)
#   GameEngineDevice/.../W3DDisplay.cpp  draw ends for a halted game whose
#                       script moves the camera (batch 48b)
#   GameEngineDevice/.../W3DScorch.h, BaseHeightMap.cpp  the scorch marks for
#                       the native save block (batch 48b)
#   GameEngine/.../MapUtil.cpp  the user's map cache in the Maps folder (48b)
#   <game>/.../RailroadGuideAIUpdate.cpp  trains loaded as they were (48b), moved as VC6 does (49)
#   <game>/.../Include/Common/BitFlagsIO.h  a bit set in a CRC is 4 bytes, as
#                       sizeof( this ) is on Windows (batch 49)
#   GameEngine/.../GameNetwork/udp.cpp, IPEnumeration.cpp  LAN broadcasts and
#                       the machine's addresses (batch 49)
#   GameEngine/.../GameNetwork/ConnectionManager.cpp, NetCommandWrapperList.cpp,
#   .../GameInfo.cpp    the map transfer ends and is whole; what a peer may not
#                       do with it or with a slot number (batch 49)
#   <game>/.../SaveGame/GameState.cpp, GameStateMap.cpp  a save is whole or
#                       not there (batches 48, 48b); and batch 46's state
#   GameEngine/.../GadgetVerticalSlider.cpp  float to Int as VC6 (NaN ticks)
#   GameEngine/.../GadgetListBox.cpp  rows moved within a list (batch 49b)
#   GameEngine/.../INI/INI.cpp  percentages and colors divided as VC6 (batch 44)
#   <game>/.../W3DGhostObject.cpp  the texture mapper as its base class
#   GameEngine/.../GameWindowTransitionsStyles.cpp  a debug log's %hs as %s
#   GameEngine/.../GameWindowTransitions.cpp  a window destroyed mid-transition
#                       takes its style with it (batch 45b; batch 45 had
#                       guarded one FadeTransition frame), and a window missing
#                       at init gets none (batch 45c)
#   <game>/.../W3DFileSystem.cpp  GameFileClass's paths formatted within the
#                       buffer (a long user data path overflowed it; batch 45)
#   Generals/.../Common/System/QuotedPrintable.cpp  the Unicode forms over
#                       UTF-16 units (Zero Hour's copy has them)
#   <game>/.../Common/Thing/Thing.cpp, GameEngineDevice/.../BaseHeightMap.cpp,
#   <game>/.../GameLogic/Object/Locomotor.cpp, .../Object/Update/ToppleUpdate.cpp,
#   .../Object/ObjectCreationList.cpp, .../Update/PhysicsUpdate.cpp,
#   .../Update/ProductionExitUpdate/*.cpp, GeneralsMD/.../Object/Weapon.cpp,
#   <game>/.../AI/AISkirmishPlayer.cpp, WWMath/matrix3d.cpp
#                       logic float expressions as VC6 compiles them (batch 44:
#                       the Windows replays' CRCs; Lib/VC6Expr.h)
#   <game>/.../Update/StructureCollapseUpdate.cpp, StructureToppleUpdate.cpp,
#   .../PhysicsUpdate.cpp  buildings that fall, as VC6 computes it (batch 49)
#   <game>/.../NeutronMissileUpdate.cpp, BridgeBehavior.cpp, SpectreGunship*.cpp,
#   TensileFormationUpdate.cpp, Railed*.cpp, BuildAssistant.cpp, PathfindLayer.cpp,
#   TerrainLogic.cpp and others  every length, direction and distance whose terms
#                       VC6 adds in another order than the text (batch 49b)
#   <game>/.../Common/System/Geometry.cpp, AI/AIGroup.cpp, Object/PartitionManager.cpp,
#   .../Contain/*.cpp, .../SlavedUpdate.cpp and others  places on a circle from
#                       unrounded sines and cosines, as VC6 (batch 49)
#   <game>/.../GameLogic/Object/Object.cpp  onDestroy drops the object from a
#                       contain list that still holds it (batch 44)
#   Batch 50, files a player may get from elsewhere (maps, replays, saves),
#   cut short or damaged; which check is for what is said at the patches below:
#   Compression/CompressionManager.cpp, <game>/.../DataChunk.cpp,
#   GameEngine/.../WorldHeightMapData.cpp, SidesList.cpp, PolygonTrigger.cpp,
#   MapUtil.cpp, INIMapCache.cpp, GameText.cpp, GameCommon.cpp, Xfer.cpp,
#   XferLoad.cpp, Radar.cpp, GameLogicDispatch.cpp, ReplaySimulation.cpp,
#   GameEngineDevice/.../WorldHeightMap.cpp, <game>/.../Scripts.cpp,
#   ScriptEngine.cpp, ScriptActions.cpp, VictoryConditions.cpp, GameLogic.cpp,
#   GameStateMap.cpp, GlobalData.cpp, Recorder.cpp, InGameUI.h, InGameUI.cpp,
#   Drawable.cpp, Object.cpp, Locomotor.cpp, AIUpdate.cpp, Player.cpp, Team.cpp,
#   CaveSystem.cpp, CaveContain.cpp
#   Batch 50b: such a file is refused only where the Windows game ends, hangs or
#   writes past its arrays; one it plays is played with its logic. What cannot
#   cope with a place far off the map (or none) is made to, as x86 does it:
#   PolygonTrigger.h, AIPathfind.h, AIPathfind.cpp, Path.cpp, DiscreteCircle.cpp,
#   Line2D.cpp, W3DWater.cpp, <game>/.../PartitionManager.cpp, AIStates.cpp,
#   DynamicShroudClearingRangeUpdate.cpp, SkirmishGameOptionsMenu.cpp, Zero
#   Hour's ObjectCreationList.cpp and ParachuteContain.cpp. What a save names
#   that is not there, or twice: ParticleSys.cpp, ParticleSys.h, <game>/.../
#   Energy.cpp, AIPlayer.cpp, AIDock.cpp, TunnelTracker.cpp, OpenContain.cpp,
#   GameClient.cpp, BridgeBehavior.cpp, W3DGhostObject.cpp. A map without an
#   area: W3DRadar.cpp
#   <game>/.../Locomotor.cpp, PartitionManager.cpp  compares that meet a NaN,
#                       which VC6 takes for "less" and "equal" (batch 51b)
#   GameEngine/.../GameNetwork/udp.cpp  (also) a datagram longer than the
#                       buffer is an error, as in WinSock (batch 51b)
#   GameEngine/.../GameNetwork/LANAPI.cpp, LANAPIhandlers.cpp  a Windows build
#                       of the same version joins with a warning (batch 52)
#                       (52b: by slot, with a marker direction, retries only
#                       for an answer to the request in flight; every lobby
#                       message zeroed before it is filled; 52c: refused as
#                       every build, the join fails at its time limit)
#   GameEngine/.../INI/INI.cpp, Generals' Common/GameEngine.cpp  the INI CRC
#                       retail Generals 1.08 computes, beside this one's
#                       (batch 52b)
#   <game>/.../Common/PartitionSolver.cpp  equal elements sorted as VC6's STLport
#                       leaves them, not as this C++ library does (batch 53c)
# Keyed on the build (not _WIN32): a 64-bit Windows build, if one is ever
# configured (none is: cmake/mingw.cmake refuses x86_64), would not get them.

if(WIN32)
 return()
endif()

set(rts_shadow_root "${CMAKE_BINARY_DIR}/native_shadow")
set(rts_shadow_patches "${CMAKE_CURRENT_LIST_DIR}/patches")
set(rts_shadow_ids)

# rts_shadow_dir(ID SOURCE_DIR SHADOW_DIR)
macro(rts_shadow_dir id src dst)
 list(APPEND rts_shadow_ids ${id})
 set(rts_shadow_${id}_src "${src}")
 set(rts_shadow_${id}_dst "${dst}")
 set(rts_shadow_${id}_seeds)
endmacro()

# rts_shadow_patch(ID FILE COUNT PATCH): PATCH.old, which occurs COUNT times
# in FILE, becomes PATCH.new.
macro(rts_shadow_patch id file count patch)
 list(APPEND rts_shadow_${id}_seeds "${file}")
 list(APPEND rts_shadow_${id}_${file}_patches "${count}:${patch}")
endmacro()

# rts_shadow_append(ID FILE PATCH): PATCH.append added at FILE's end.
macro(rts_shadow_append id file patch)
 list(APPEND rts_shadow_${id}_seeds "${file}")
 list(APPEND rts_shadow_${id}_${file}_appends "${patch}")
endmacro()

set(rts_wwvegas "${PROJECT_SOURCE_DIR}/Core/Libraries/Source/WWVegas")
rts_shadow_dir(wwlib "${rts_wwvegas}/WWLib" "${rts_shadow_root}/core/WWLib")
rts_shadow_patch(wwlib mempool.h 1 wwlib-mempool)
rts_shadow_patch(wwlib cpudetect.cpp 1 wwlib-cpudetect-memory)
rts_shadow_patch(wwlib cpudetect.cpp 1 wwlib-cpudetect-memory-nocpuid)
rts_shadow_patch(wwlib cpudetect.cpp 1 wwlib-cpudetect-testcpuid)
rts_shadow_patch(wwlib cpudetect.cpp 1 wwlib-cpudetect-reclassify)
rts_shadow_append(wwlib cpudetect.cpp wwlib-cpudetect)
rts_shadow_patch(wwlib buff.cpp 2 wwlib-buff)
rts_shadow_patch(wwlib TARGA.h 1 wwlib-targa-footer)
rts_shadow_patch(wwlib TARGA.h 1 wwlib-targa-keycolor)
rts_shadow_patch(wwlib TARGA.h 1 wwlib-targa-offsets)
rts_shadow_append(wwlib TARGA.h wwlib-targa)
rts_shadow_patch(wwlib TARGA.cpp 1 wwlib-targa-size)	# an image too large for a 32-bit size (batch 51b)
rts_shadow_dir(wwmath "${rts_wwvegas}/WWMath" "${rts_shadow_root}/core/WWMath")
rts_shadow_append(wwmath wwmath.h wwmath)
# The C runtime's acos, asin and pow as the VC6 build gets them (batch 44,
# Lib/VC6CrtMath.h): WWMath::Pow / Powf here, ACos / ASin in Lib/Trig.cpp.
rts_shadow_patch(wwmath wwmath.h 1 wwmath-double-bits)
rts_shadow_patch(wwmath wwmath.h 1 wwmath-crt-include)
rts_shadow_patch(wwmath wwmath.h 1 wwmath-crt-pow)
rts_shadow_patch(wwmath wwmath.h 1 wwmath-crt-powf)
# Batch 53b: sine, cosine, tangent and their inverses from Lib/VC6Trig.h (the
# x87's, the same bits on every platform) and Lib/VC6CrtMath.h, never from the
# system's C library; the lookup tables too (native_no_host_trig).
rts_shadow_patch(wwmath wwmath.h 3 wwmath-trig-cosf)
rts_shadow_patch(wwmath wwmath.h 1 wwmath-trig-cos)
rts_shadow_patch(wwmath wwmath.h 3 wwmath-trig-sinf)
rts_shadow_patch(wwmath wwmath.h 1 wwmath-trig-sin)
rts_shadow_patch(wwmath wwmath.h 2 wwmath-trig-tanf)
rts_shadow_patch(wwmath wwmath.h 1 wwmath-trig-tan)
rts_shadow_patch(wwmath wwmath.h 2 wwmath-trig-atanf)
rts_shadow_patch(wwmath wwmath.h 1 wwmath-trig-atan)
rts_shadow_patch(wwmath wwmath.h 2 wwmath-trig-atan2f)
rts_shadow_patch(wwmath wwmath.h 1 wwmath-trig-atan2)
rts_shadow_patch(wwmath wwmath.h 2 wwmath-trig-acosf)
rts_shadow_patch(wwmath wwmath.h 1 wwmath-trig-acos)
rts_shadow_patch(wwmath wwmath.h 2 wwmath-trig-asinf)
rts_shadow_patch(wwmath wwmath.h 1 wwmath-trig-asin)
rts_shadow_patch(wwmath wwmath.cpp 1 wwmath-tables-arc)
rts_shadow_patch(wwmath wwmath.cpp 1 wwmath-tables-sin)
# Matrix3D::Rotate_Vector's sums in the order of the VC6 build's one compiled
# copy (batch 44: a missile's orientation an ulp off for a frame).
rts_shadow_patch(wwmath matrix3d.cpp 1 matrix3d-rotate-vector)
# Matrix3D::mul and postMul (batch 47): where the VC6 build calls them, its one
# compiled copy of each sums every element's three products in its own order
# (x87sym.py); natively the inline functions compute in that order. Sites where
# VC6 inlines them in another order are patched where they are.
rts_shadow_patch(wwmath matrix3d.h 1 matrix3d-mul-vc6)
rts_shadow_patch(wwmath matrix3d.h 1 matrix3d-postmul-vc6)
rts_shadow_dir(lib "${PROJECT_SOURCE_DIR}/Core/Libraries/Source/Lib" "${rts_shadow_root}/core/Lib")
rts_shadow_patch(lib Trig.cpp 1 trig-crt-include)
rts_shadow_patch(lib Trig.cpp 1 trig-crt-acos)
rts_shadow_patch(lib Trig.cpp 1 trig-crt-asin)
rts_shadow_patch(lib Trig.cpp 1 trig-x87-sin)
rts_shadow_patch(lib Trig.cpp 1 trig-x87-cos)
rts_shadow_patch(lib Trig.cpp 1 trig-x87-tan)
# INI.cpp (batch 44): VC6 turns a division by a constant into a multiplication
# by its reciprocal rounded to float (x / 100.0f is x * 0.01f), which differs
# in the last bit for some x: the percentages (HealthBonus_Veteran) and colors.
rts_shadow_dir(ini "${PROJECT_SOURCE_DIR}/Core/GameEngine/Source/Common/INI" "${rts_shadow_root}/core/GameEngineINI")
rts_shadow_patch(ini INI.cpp 1 ini-percent)
rts_shadow_patch(ini INI.cpp 1 ini-rgb)
# Batch 52b: each line the INI CRC takes is also CRC'd as Generals' original
# readLine gave it (upstream's #2143 changed those bytes): the INI CRC retail
# Generals 1.08 sends, Common/NativeINIRetailCRC.h. Only Generals' GameEngine
# asks for it (generals_common GameEngine.cpp below).
rts_shadow_patch(ini INI.cpp 1 ini-retail-crc-start)
rts_shadow_patch(ini INI.cpp 1 ini-retail-crc-line)
rts_shadow_dir(ww3d2 "${rts_wwvegas}/WW3D2" "${rts_shadow_root}/core/WW3D2")
rts_shadow_patch(ww3d2 FramGrab.cpp 1 ww3d2-framgrab-image)
rts_shadow_patch(ww3d2 FramGrab.cpp 1 ww3d2-framgrab-rows)
rts_shadow_patch(ww3d2 FramGrab.cpp 1 ww3d2-framgrab-pixels)
# FontCharsClass's Unicode table is indexed by 16-bit values (Windows' WCHAR):
# a native 32-bit character above U+FFFF (U+1F600 in a typed name, a decoded
# surrogate pair) overflowed it and crashed the client (batch 39). Such a
# character is drawn as U+FFFD, the replacement character. Compared unsigned
# (batch 39b): WCHAR is a signed wchar_t, and a negative value indexed the
# table below its start.
rts_shadow_patch(ww3d2 render2dsentence.cpp 1 ww3d2-render2dsentence-wide)
# DX8TextureCategoryClass::Render (batch 39b) cast every vertex material's
# texture mapper to LinearOffsetTextureMapperClass before asking its ID: a
# downcast to the wrong type for any other mapper (UBSan's vptr check, met
# by the GLA match tests). Downcast only a linear offset mapper; the same for
# the tank treads' (W3DTankDraw.cpp, W3DTankTruckDraw.cpp).
rts_shadow_patch(ww3d2 dx8renderer.cpp 1 ww3d2-dx8renderer-mapper)
rts_shadow_dir(zh_ww3d2 "${PROJECT_SOURCE_DIR}/GeneralsMD/Code/Libraries/Source/WWVegas/WW3D2" "${rts_shadow_root}/zh/WW3D2")
rts_shadow_patch(zh_ww3d2 ddsfile.h 1 ww3d2-ddsfile)
rts_shadow_append(zh_ww3d2 ddsfile.h ww3d2-ddsfile)
rts_shadow_dir(generals_ww3d2 "${PROJECT_SOURCE_DIR}/Generals/Code/Libraries/Source/WWVegas/WW3D2" "${rts_shadow_root}/generals/WW3D2")
rts_shadow_patch(generals_ww3d2 ddsfile.h 1 ww3d2-ddsfile)
rts_shadow_append(generals_ww3d2 ddsfile.h ww3d2-ddsfile)
# The engine's replaced allocation functions with their nothrow forms (batch
# 37: sanitizer builds with the GL backend in the process).
rts_shadow_dir(gamememory "${PROJECT_SOURCE_DIR}/Core/GameEngine/Source/Common/System" "${rts_shadow_root}/core/GameEngineSystem")
rts_shadow_append(gamememory GameMemoryNull.cpp gamememorynull)
# UnicodeString::nextToken (batch 39b) copied a token as len * 2 bytes: half of
# each token's characters natively (the language filter's words, the chat's
# commands); len characters instead. LocalFile's generic wide-character
# reads and writes (readWideChar, writeChar, writeFormat of a WideChar
# format) moved native 4-byte characters; UTF-16 units instead, Windows'
# bytes (native_wide_text).
rts_shadow_patch(gamememory UnicodeString.cpp 1 unicodestring-token)
# UnicodeString::format_va and InGameUI's messages (batch 39b) hand formats
# written for MSVC's wide printf (%s a wide string, %S a narrow one; the
# string tables' formats are such too) to the C library's vswprintf, which
# reads %s as narrow: a wide argument printed its first character only (the
# superweapon timers, the replay list's dates, the version's build time).
# Formatted as MSVC's wide printf instead (rtsNativeVswprintf, appended to
# UnicodeString.cpp; batch 39c: a narrow argument's bytes from 0x80 as
# MSVC's C locale converts them, %lS / %wS wide, also LocalFile's
# writeFormat of a WideChar format).
rts_shadow_patch(gamememory UnicodeString.cpp 1 unicodestring-format)
rts_shadow_append(gamememory UnicodeString.cpp unicodestring)
foreach(game zh generals)
 if(game STREQUAL "zh")
  set(rts_shadow_ingameui "${PROJECT_SOURCE_DIR}/GeneralsMD/Code/GameEngine/Source/GameClient")
 else()
  set(rts_shadow_ingameui "${PROJECT_SOURCE_DIR}/Generals/Code/GameEngine/Source/GameClient")
 endif()
 rts_shadow_dir(${game}_ingameui "${rts_shadow_ingameui}" "${rts_shadow_root}/${game}/GameEngineClient")
 rts_shadow_patch(${game}_ingameui InGameUI.cpp 1 ingameui-format-label)
 rts_shadow_patch(${game}_ingameui InGameUI.cpp 2 ingameui-format)
 # Batch 46: InGameUI::resetIdleWorker keeps the idle worker button, which the
 # headless GameWindowManagerDummy answered with any window (the list's head:
 # the special power shortcut bar's); a load's reset destroys that window and
 # the next update enabled it after it was freed (ASan). Dropped under the
 # dummy manager, looked up again. Windows -headless has the same.
 rts_shadow_patch(${game}_ingameui InGameUI.cpp 1 ingameui-idle-worker-dummy)
endforeach()
rts_shadow_patch(gamememory LocalFile.cpp 1 localfile-readwide)
rts_shadow_patch(gamememory LocalFile.cpp 1 localfile-writeformat-va)
rts_shadow_patch(gamememory LocalFile.cpp 1 localfile-writeformat)
rts_shadow_patch(gamememory LocalFile.cpp 1 localfile-writechar)
rts_shadow_append(gamememory LocalFile.cpp localfile)
# The point-sprite angle of a particle (batch 37b): a negative float converted
# to uint8 directly is undefined (GCC on arm64 gives 0, x86 the low byte of the
# int); through Int it is VC6's and x86's value on every target.
rts_shadow_dir(w3dparticles "${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/W3DDevice/GameClient" "${rts_shadow_root}/core/device/W3DDevice/GameClient")
rts_shadow_patch(w3dparticles W3DParticleSys.cpp 1 w3dparticlesys-angle)
# A stealthed unit's blinking radar dot (batch 48; two copies of the text): a
# negative float to a byte, undefined as above.
rts_shadow_dir(w3dradar "${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/W3DDevice/Common/System" "${rts_shadow_root}/core/device/W3DDevice/Common/System")
rts_shadow_patch(w3dradar W3DRadar.cpp 2 w3dradar-stealth-alpha)
rts_shadow_patch(w3dradar W3DRadar.cpp 1 w3dradar-include)
rts_shadow_patch(w3dradar W3DRadar.cpp 1 w3dradar-view-corners)
rts_shadow_patch(w3dradar W3DRadar.cpp 1 w3dradar-hero-icon)
rts_shadow_patch(w3dradar W3DRadar.cpp 1 w3dradar-view-origin)
rts_shadow_patch(w3dradar W3DRadar.cpp 2 w3dradar-point)
# The screenshot's folder (batch 38b): W3DScreenshot.cpp appends
# "Screenshots\\" to the user data directory; natively that made a folder
# named "Screenshots\\" and wrote the file as "Screenshots\\sshot_...png"
# beside it. The native separator instead (CreateDirectory and the writer's
# file name both take the path).
rts_shadow_patch(w3dparticles W3DScreenshot.cpp 1 w3dscreenshot-folder)
# The logic's terrain height and normal (batch 44): VC6 adds the height's
# terms in another order (p3 + a + b as (a + b) + p3), computes 1.0 - fy and
# its products at the game's x87 precision (24 bits; GCC in double), and folds
# the normal's cross product with its constant axes (0*a - b*c as b*-c), which
# decides the signs of its zeros: the Windows replays' CRCs (VC6 builds
# compared word by word with RTS_DEBUG_CRC_WORD_DUMP). HeadlessTerrain.cpp
# computes the same.
rts_shadow_patch(w3dparticles BaseHeightMap.cpp 1 baseheightmap-height)
rts_shadow_patch(w3dparticles BaseHeightMap.cpp 1 baseheightmap-normal)
# The scorch marks in the native save block (batch 48b): nothing saved them.
rts_shadow_append(w3dparticles BaseHeightMap.cpp baseheightmap-scorches)
rts_shadow_dir(core_w3dclientinclude "${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Include/W3DDevice/GameClient" "${rts_shadow_root}/core/GameEngineDeviceInclude/W3DDevice/GameClient")
rts_shadow_patch(core_w3dclientinclude W3DScorch.h 1 w3dscorch-native-save-friend)
list(APPEND rts_shadow_device_dir_map "${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Include|${rts_shadow_root}/core/GameEngineDeviceInclude")
# W3DDisplay::draw (batch 48b): the loop that keeps moving a scripted camera
# while its movement freezes the time also runs while the game is halted, when
# the camera's time step is 0, and left it only for a game that was still
# paused: one unpaused between two updates, or a network game that stalled,
# drew for ever. (Upstream's, on Windows too.)
rts_shadow_patch(w3dparticles W3DDisplay.cpp 1 w3ddisplay-halted-loop)
# The detail level a new install is given (batch 41): an unknown chipset on
# a GPU's OpenGL device and a CPU cpudetect does not class are mapped to
# GameLOD.ini's presets, for the recommendation only (the append says why;
# getChipset, which picks rendering paths, unchanged).
rts_shadow_patch(w3dparticles W3DShaderManager.cpp 1 w3dshadermanager-lod-chip)
rts_shadow_patch(w3dparticles W3DShaderManager.cpp 1 w3dshadermanager-lod-cpu)
rts_shadow_append(w3dparticles W3DShaderManager.cpp w3dshadermanager-lod)
rts_shadow_dir(w3ddraw "${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/W3DDevice/GameClient/Drawable/Draw" "${rts_shadow_root}/core/device/W3DDevice/GameClient/Drawable/Draw")
rts_shadow_patch(w3ddraw W3DTankDraw.cpp 1 w3dtreads-mapper)
rts_shadow_patch(w3ddraw W3DTankTruckDraw.cpp 1 w3dtreads-mapper)
# CountUpTransition::init's debug log names MSVC's %hs (a narrow string):
# glibc prints it as %s, but AddressSanitizer's printf check stops at it with
# a warning (batch 37b: the W3D client's test no longer turns that check off).
rts_shadow_dir(transitions "${PROJECT_SOURCE_DIR}/Core/GameEngine/Source/GameClient/GUI" "${rts_shadow_root}/core/GameEngineGUI")
rts_shadow_patch(transitions GameWindowTransitionsStyles.cpp 1 transitions-countup-log)
# A window destroyed while its transition runs (batch 45, found under qemu:
# the arm64 tree's slow frames put a layout's teardown inside a fade):
# ~GameWindow -> TransitionWindow::unlinkGameWindow nulls the style's m_win,
# but the group keeps driving the style (update, reverse, skip, draw), and
# most styles' frames dereference m_win without a check; FadeTransition's end
# also waits for a window to finish, so the group never finished and the
# handler never started its pending group. The TransitionWindow drops its
# style instead (batch 45b): no style runs without its window, and a
# TransitionWindow without a style is finished (its isFinished, reverse,
# skip, draw and getTotalFrames already allow none; update now too).
# The same when the window does not exist as the group is initialised
# (batch 45c: TransitionWindow::init gave the style a null window, and the
# same styles crashed or never finished; reached through the handler's
# setGroup and reverse(name), e.g. a group set again after its window went):
# init makes no style then. The screen fade and the reverse sound never use
# their window; they keep their style without one (and after an unlink), as
# in the Windows build.
# Checked by native_window_transitions (every style, both games; the client's
# window lookup, which finds no window for a missing name).
rts_shadow_patch(transitions GameWindowTransitions.cpp 1 transitions-window-unlinked-update)
rts_shadow_patch(transitions GameWindowTransitions.cpp 1 transitions-window-unlinked)
rts_shadow_patch(transitions GameWindowTransitions.cpp 1 transitions-window-missing)
# GameFileClass::Set_Name (batch 45) formatted the user data, map preview and
# localized directories into its _MAX_PATH buffer with sprintf: a user data
# path near 260 characters wrote past it (glibc's _FORTIFY_SOURCE stopped the
# arm64 build's W3D engine in a test whose run directory is long). Bounded;
# a truncated path names no file, as strlcat's truncation of the name already.
rts_shadow_dir(zh_w3dfs "${PROJECT_SOURCE_DIR}/GeneralsMD/Code/GameEngineDevice/Source/W3DDevice/GameClient" "${rts_shadow_root}/zh/devicesrc/W3DDevice/GameClient")
rts_shadow_patch(zh_w3dfs W3DFileSystem.cpp 5 w3dfilesystem-bounded-path)
rts_shadow_dir(generals_w3dfs "${PROJECT_SOURCE_DIR}/Generals/Code/GameEngineDevice/Source/W3DDevice/GameClient" "${rts_shadow_root}/generals/devicesrc/W3DDevice/GameClient")
rts_shadow_patch(generals_w3dfs W3DFileSystem.cpp 4 w3dfilesystem-bounded-path)
# GadgetVerticalSliderSystem's float-to-Int conversions (batch 38b): an empty
# list box's slider has numTicks 0 / 0 = NaN (the options menu), and six
# conversions of it (two unclamped) are undefined; VC6's __ftol and x86 give
# INT_MIN, arm64 0. Through nativeFtol, VC6's value on every target (checked
# by native_shadow_slider_ftol; no UBSan suppression).
rts_shadow_dir(gadgets "${PROJECT_SOURCE_DIR}/Core/GameEngine/Source/GameClient/GUI/Gadget" "${rts_shadow_root}/core/GameEngineGadget")
rts_shadow_patch(gadgets GadgetVerticalSlider.cpp 1 slider-ftol-helper)
rts_shadow_patch(gadgets GadgetVerticalSlider.cpp 2 slider-ftol-track)
rts_shadow_patch(gadgets GadgetVerticalSlider.cpp 1 slider-ftol-drag)
rts_shadow_patch(gadgets GadgetVerticalSlider.cpp 1 slider-ftol-set)
rts_shadow_patch(gadgets GadgetVerticalSlider.cpp 1 slider-ftol-clamp)
rts_shadow_patch(gadgets GadgetVerticalSlider.cpp 1 slider-ftol-range)
# A full list box (the lobby's chat after 100 lines) moves its rows up with
# memcpy over itself, undefined where VC6's copies it right (batch 49b, AddressSanitizer).
rts_shadow_patch(gadgets GadgetListBox.cpp 1 listbox-selection-move)
rts_shadow_patch(gadgets GadgetListBox.cpp 1 listbox-delete-move)
rts_shadow_patch(gadgets GadgetListBox.cpp 1 listbox-scroll-move)
# W3DGhostObject.cpp's disableUVAnimations (batch 38b): every texture mapper
# cast to LinearOffsetTextureMapperClass before its ID is asked, a downcast to
# the wrong type for other mappers (UBSan's vptr check); the mapper taken as
# its base class instead (the same virtual call through its own vtable).
foreach(game zh generals)
 if(game STREQUAL "zh")
  set(rts_shadow_ghost "${PROJECT_SOURCE_DIR}/GeneralsMD/Code/GameEngineDevice/Source/W3DDevice/GameLogic")
 else()
  set(rts_shadow_ghost "${PROJECT_SOURCE_DIR}/Generals/Code/GameEngineDevice/Source/W3DDevice/GameLogic")
 endif()
 rts_shadow_dir(${game}_w3dghost "${rts_shadow_ghost}" "${rts_shadow_root}/${game}/devicesrc/W3DDevice/GameLogic")
 rts_shadow_patch(${game}_w3dghost W3DGhostObject.cpp 1 w3dghostobject-mapper)
endforeach()
# W3DVolumetricShadow.cpp (batch 41b, the review of batch 41): the shadow
# volumes (High detail and up) cast every caster to HLodClass, a mesh one
# too (a downcast to the wrong type: UBSan's vptr check, in RenderVolume and
# updateVolumes, and the debug build's getRenderCost); the cast made only
# for an HLOD (dynamic_cast; null otherwise, where it is never used), the
# debug assertion on the caster itself.
foreach(game zh generals)
 if(game STREQUAL "zh")
  set(rts_shadow_volumes "${PROJECT_SOURCE_DIR}/GeneralsMD/Code/GameEngineDevice/Source/W3DDevice/GameClient/Shadow")
 else()
  set(rts_shadow_volumes "${PROJECT_SOURCE_DIR}/Generals/Code/GameEngineDevice/Source/W3DDevice/GameClient/Shadow")
 endif()
 rts_shadow_dir(${game}_w3dvolumes "${rts_shadow_volumes}" "${rts_shadow_root}/${game}/devicesrc/W3DDevice/GameClient/Shadow")
 rts_shadow_patch(${game}_w3dvolumes W3DVolumetricShadow.cpp 3 w3dvolumetricshadow-hlod)
 rts_shadow_patch(${game}_w3dvolumes W3DVolumetricShadow.cpp 1 w3dvolumetricshadow-hlod-assert)
endforeach()
# Thing::setOrientation (batch 44): VC6 folds the cross products of the
# constant up axis (0*a to 0, 0 - b to -b); the matrix's zeros (their signs,
# which the logic CRC hashes) as VC6's code computes them.
foreach(game zh generals)
 if(game STREQUAL "zh")
  set(rts_shadow_thing "${PROJECT_SOURCE_DIR}/GeneralsMD/Code/GameEngine/Source/Common/Thing")
 else()
  set(rts_shadow_thing "${PROJECT_SOURCE_DIR}/Generals/Code/GameEngine/Source/Common/Thing")
 endif()
 rts_shadow_dir(${game}_thing "${rts_shadow_thing}" "${rts_shadow_root}/${game}/GameEngineThing")
 rts_shadow_patch(${game}_thing Thing.cpp 1 thing-orientation)
 # getUnitDirectionVector3D: VC6 inlines Normalize with Length2 summed z
 # first, (z*z + y*y) + x*x (Lib/VC6Expr.h).
 rts_shadow_patch(${game}_thing Thing.cpp 1 thing-unit-direction-zyx)
endforeach()
# Locomotor.cpp (batch 44): where VC6 keeps fpatan's result in a register
# and subtracts the current angle from it unrounded (the turn of a moving
# unit), the subtraction in double before the one rounding to float.
foreach(game zh generals)
 if(game STREQUAL "zh")
  set(rts_shadow_object "${PROJECT_SOURCE_DIR}/GeneralsMD/Code/GameEngine/Source/GameLogic/Object")
 else()
  set(rts_shadow_object "${PROJECT_SOURCE_DIR}/Generals/Code/GameEngine/Source/GameLogic/Object")
 endif()
 rts_shadow_dir(${game}_object "${rts_shadow_object}" "${rts_shadow_root}/${game}/GameLogicObject")
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-pivot-turn)
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-turn)
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-angle-minspeed)
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-angle-goal)
 # Divisions by a constant, which VC6 turns into multiplications by its
 # reciprocal rounded to float (as INI.cpp).
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-recip-treads-angle)
 rts_shadow_patch(${game}_object Locomotor.cpp 2 locomotor-recip-quarterpi)
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-recip-treads-slowdown)
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-recip-wheels-slowdown)
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-recip-fix-position)
 # tryToRotateVector3D's rotation matrix: fcos and fsin unrounded (Lib/VC6Expr.h).
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-rotate-axis)
 # Its Normalize, Normalized_Cross_Product and Dot_Product summed z first as
 # VC6 inlines them (a missile's turn decided by cos == 1).
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-rotate-zyx)
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-cross-zyx)
 # ObjectCreationList.cpp's calcRandomForce (debris thrown by a death): the
 # rotations with fsin and fcos unrounded; ApplyRandomForceNugget's inlined
 # copy stores the second sine.
 rts_shadow_patch(${game}_object ObjectCreationList.cpp 1 ocl-random-force-signature)
 rts_shadow_patch(${game}_object ObjectCreationList.cpp 1 ocl-random-force-rotate)
 rts_shadow_patch(${game}_object ObjectCreationList.cpp 1 ocl-random-force-apply)
 # Object::onDestroy: a contain list still holding the object after its
 # containedBy was cleared elsewhere (a stale tunnel exit's
 # TunnelContain::removeFromContain while it sat in a garrison) drops it before
 # it is freed. The retail engine reads it after the free; past a mismatch that
 # crashed a replay when its memory was reused by a missile. Only a container's
 # own list (OpenContain's): a tunnel tracker's shared list is cleared by a
 # cave-in itself, after its occupants are destroyed (batch 44b).
 rts_shadow_patch(${game}_object Object.cpp 1 object-destroy-stale-contain)
 rts_shadow_patch(${game}_object Object.cpp 1 object-destroy-include-opencontain)
 if(game STREQUAL "zh")
  # Weapon.cpp's damage cone: damageVector's Normalize and the dot summed z
  # first, compared with Cos's result unrounded.
  rts_shadow_patch(${game}_object Weapon.cpp 1 weapon-damage-cone-zyx)
 endif()
 # ToppleUpdate.cpp: the fall's rotations multiply fsin's result unrounded
 # (Lib/VC6Expr.h).
 rts_shadow_dir(${game}_objectupdate "${rts_shadow_object}/Update" "${rts_shadow_root}/${game}/GameLogicObjectUpdate")
 rts_shadow_patch(${game}_objectupdate ToppleUpdate.cpp 1 topple-rotate)
 # PhysicsBehavior::update's tumbling: Rotate_X/Y/Z inlined with fsin's and
 # fcos's results unrounded, and the centre-of-mass pitch's fpatan and Sin.
 rts_shadow_patch(${game}_objectupdate PhysicsUpdate.cpp 1 physics-rotate-unrounded)
 rts_shadow_patch(${game}_objectupdate PhysicsUpdate.cpp 1 physics-ypr-damping-round)
 # The production exits' rally point offset: Normalize summed z first.
 rts_shadow_dir(${game}_productionexit "${rts_shadow_object}/Update/ProductionExitUpdate" "${rts_shadow_root}/${game}/GameLogicProductionExit")
 rts_shadow_patch(${game}_productionexit DefaultProductionExitUpdate.cpp 1 productionexit-offset-zyx)
 rts_shadow_patch(${game}_productionexit QueueProductionExitUpdate.cpp 1 productionexit-offset-zyx)
 rts_shadow_patch(${game}_productionexit SupplyCenterProductionExitUpdate.cpp 1 productionexit-offset-zyx)
 # AISkirmishPlayer::buildAIBaseDefenseStructure: the defense's position
 # rotated by fcos's result unrounded (the sine stored as a float).
 if(game STREQUAL "zh")
  set(rts_shadow_ai "${PROJECT_SOURCE_DIR}/GeneralsMD/Code/GameEngine/Source/GameLogic/AI")
 else()
  set(rts_shadow_ai "${PROJECT_SOURCE_DIR}/Generals/Code/GameEngine/Source/GameLogic/AI")
 endif()
 rts_shadow_dir(${game}_ai "${rts_shadow_ai}" "${rts_shadow_root}/${game}/GameLogicAI")
 rts_shadow_patch(${game}_ai AISkirmishPlayer.cpp 1 aiskirmish-defense-cos)
 # Batch 46: AIStateMachine::clear set its goal squad to null without
 # deleting it: a leak each time a machine with one is cleared (a script's
 # attack-team order, then an idle command; upstream, Windows too).
 rts_shadow_patch(${game}_ai AIStates.cpp 1 aistates-clear-goal-squad)
endforeach()
# Generals' QuotedPrintable.cpp (batch 39): its Unicode forms stepped through a
# 4-byte WideChar two bytes at a time (Zero Hour's copy was ported, this one
# not): the map cache's display names decoded into characters above U+FFFF and
# the skirmish menu's font crashed on them. The two forms renamed (unused) and
# Zero Hour's UTF-16 versions appended.
rts_shadow_dir(generals_qp "${PROJECT_SOURCE_DIR}/Generals/Code/GameEngine/Source/Common/System" "${rts_shadow_root}/generals/GameEngineSystem")
rts_shadow_patch(generals_qp QuotedPrintable.cpp 1 generals-qp-encode)
rts_shadow_patch(generals_qp QuotedPrintable.cpp 1 generals-qp-decode)
# (Its decoders never counted their output: QuotedPrintableToAsciiString wrote
# past its 1024 bytes for long input. Bounded, as Zero Hour's.)
rts_shadow_patch(generals_qp QuotedPrintable.cpp 2 generals-qp-bound)
rts_shadow_append(generals_qp QuotedPrintable.cpp generals-qp)
# The W3D game client's keyboard and mouse (batch 37): the platform layer's.
# Its include root, GameEngineDevice/Include, reaches the directory by a path
# ("W3DDevice/GameClient/W3DGameClient.h"): the shadow root before it.
foreach(game zh generals)
 if(game STREQUAL "zh")
  set(rts_shadow_device "${PROJECT_SOURCE_DIR}/GeneralsMD/Code/GameEngineDevice/Include")
 else()
  set(rts_shadow_device "${PROJECT_SOURCE_DIR}/Generals/Code/GameEngineDevice/Include")
 endif()
 rts_shadow_dir(${game}_w3dclient "${rts_shadow_device}/W3DDevice/GameClient" "${rts_shadow_root}/${game}/device/W3DDevice/GameClient")
 rts_shadow_patch(${game}_w3dclient W3DGameClient.h 1 w3dgameclient-includes)
 rts_shadow_patch(${game}_w3dclient W3DGameClient.h 1 w3dgameclient-devices)
 rts_shadow_patch(${game}_w3dclient W3DGameClient.h 1 w3dgameclient-mouse)
 # (batch 43) The display: W3DNativeDisplay, W3DDisplay with the native client's display modes.
 rts_shadow_patch(${game}_w3dclient W3DGameClient.h 1 w3dgameclient-display)
 # The video player (batch 42): the native one with RTS_BUILD_FFMPEG_VIDEO
 # (Zero Hour's file chooses upstream's FFmpegVideoPlayer under RTS_HAS_FFMPEG,
 # which no native build defines; replaced as a whole).
 if(game STREQUAL "zh")
  rts_shadow_patch(${game}_w3dclient W3DGameClient.h 1 w3dgameclient-video-zh)
 else()
  rts_shadow_patch(${game}_w3dclient W3DGameClient.h 1 w3dgameclient-video)
 endif()
 list(APPEND rts_shadow_device_dir_map "${rts_shadow_device}|${rts_shadow_root}/${game}/device")
endforeach()

# Save games (batch 46). GameState.cpp: the save folder's separator (XferSave
# opens the path with fopen: "Save\\" named a file "Save\\00000000.sav" beside
# the folder); a portable map path lowercased below its base directory only
# (the user data directory is a real, case-sensitive path, which
# FileSystem::isPathInDirectory compares: every load was refused); and the
# native block, Common/System/SaveGame/NativeSaveState.cpp, registered after
# the engine's own: the logic state a save does not hold (the random
# generator, the ID counters, the partition's cells and threat and value
# maps, the pathfinder's queue), so that a loaded game continues with the
# CRCs of the game that was saved. A Windows build skips the block as an
# unknown one. Friends of that block: Object.h, PartitionManager.h (its
# PartitionData), ScriptEngine.h, GameLogic.h, AI.h (AI and AIGroup), Team.h
# (Team and TeamFactory), Energy.h, Player.h, GameClient.h and AIPathfind.h,
# through the include roots.
# GameLogic.cpp: the control bar's command set overrides and the buildable
# overrides are saved in name order, Team.cpp's and Player.cpp's relation maps
# in ID order (hash maps' order, which the load changes, made the files differ).
# AIUpdate.cpp: a unit's pathfinding goal cell comes back as saved (its load
# post-process put a unit at rest's goal at its position, and a moving
# one's half a cell in, which Pathfinder::updateGoal rounds to the next cell
# for a unit not centred in a cell).
# WeaponSet.cpp: a slot saved empty is emptied on load (the dozer's
# construction armed its mine-clearing weapon, which the load kept).
# Team.cpp: the members in their saved order (each object's xfer prepended
# itself: the lists came back reversed) and the team ID counter as saved, or
# the highest ID in use if higher (the post-process made it the highest ID in
# use plus one, while the counter is the last ID handed out: the next team
# after a load got another ID).
# While a load runs (GameState::isInLoadGame), the load creates each object on
# the neutral team and under a temporary ID (GameLogic::xfer; Object::xfer sets
# the saved ID and team afterwards, without onCapture), so what an object's
# creation does for its player went to the neutral player, and what it keeps
# of its ID is stale (the next objects made get those IDs, as the counter is
# restored). Not while a load runs: RadarUpgrade.cpp's radar (GrantUpgradeCreate
# upgraded the object), PowerPlantUpgrade.cpp's power bonus (its load
# post-process adds it for the owner), CostModifierUpgrade.cpp's cost change,
# GrantScienceUpgrade.cpp's science, GrantUpgradeCreate.cpp's player upgrade
# and its academy record, TunnelContain.cpp's tunnel registration (Zero Hour),
# SpecialPowerModule.cpp's superweapon timer (the load post-process adds it for
# the owner) and ResourceGatheringManager.cpp's supply lists; the saved players
# hold the rest. MissileLauncherBuildingUpdate.cpp: its sound follows the
# object's saved ID after a load.
# RandomValue.cpp: the logic generator's state for the native block.
# The side channel: RETAIL_COMPATIBLE_XFER_SAVE writes the older versions of
# some snapshots, which leave logic fields out (the experience tracker's
# trainable flag, the firing tracker's reload and sound frames, a projectile's
# flight path step, the poison's and the flame's source, the spawn burst
# countdown, the uplink's laser radius, the assault transport's new members,
# the dozer's and worker's previous task and their action state machine, a
# jet's helipad landing position, a script's next evaluation frame, the
# turret's state machine, the weapon set's pitch limit, the income buckets).
# At each such site the field goes, in the same order, to a side channel that
# the native block carries (rtsNativeSideXfer); the load reads the native block
# ahead (rtsNativeSideBegin from GameState.cpp). The file itself keeps the
# retail versions, so a Windows build reads it as before. Through the side
# channel too, fields that no version of their snapshot saves: AIUpdate.cpp's
# path timestamp (commented out of AIUpdateInterface::xfer; requestPath waits
# on it), InactiveBody.cpp's die-called flag (a load ran the die modules again:
# SlowDeathBehavior::onDie's random draws, the death restarted),
# HordeUpdate.cpp's true-member flag and refresh frame, AIUpdate.cpp's moving
# flag (the retail xfer writes m_isSafePath twice and never m_isMoving),
# AIDock.h's next dock action frame ("you may complete a Action a few frames
# sooner") and Team.cpp's production condition script copy (its next
# evaluation frame and its conditions' caches: after a load every AI team's
# condition was evaluated at once). GameState.cpp, after the load's partition
# update: each cell's object order and the dirty list as saved (that update
# would undo both). Friends of the native block also: Weapon.h's WeaponStore
# (the delayed damage), and in Core's GameLogic/Pathfinder (a subfolder: a
# shadow directory of its own, before GameLogic's, whose AIPathfind.h includes
# its shadows) PathfindCell.h, PathfindCellInfo.h and PathfindZoneManager.h
# (the cells' types, obstacles and units, the zones' next frame).
# The guard machines (AIGuard.cpp, AITNGuard.cpp, Zero Hour's
# AIGuardRetaliate.cpp): the inner, outer and attack-aggressor states save a
# version only and their load post-process entered them again (a new attack,
# the nemesis taken again, the weapon's shot count reset; the outer state's
# "AIGuardOuterState onEnter();" declares a function and came back with no
# attack): their exit conditions and attack (and enter) sub-states go through
# the side channel, and a load with the native block does not enter them
# again. AIUpdate.cpp: the blocked state and the bump speed limit ("Not
# needed - jba"). StateMachine.cpp: an attack machine's states other than the
# current one (the retail format saves the current state only; the pursue
# state took its first approach again).
# PartitionManager.cpp: the partition update that ends a load
# (gameStatePostProcessLoad) neither runs the shroud's pending unlooks (they
# belong to the next frame's update: the shroud opened a frame early) nor
# processes the contact list (the frame's collisions, already applied before
# the save, applied a second time). OpenContain.cpp: an occupant taken out of
# the world on load keeps the pathfinding cell it was saved in (in the saved game
# the container's redeploy put it back on the map; the load only removed it);
# AIUpdate.cpp likewise for a unit saved off the pathfinder's map, and none
# for a unit saved without one (a drone). ScoreKeeper.cpp and ScriptEngine.cpp (attack priority
# sets): maps keyed by pointer saved in name order (the load allocates in
# another order, and the next save, and the CRC, followed it).
foreach(game zh generals)
 if(game STREQUAL "zh")
  set(rts_shadow_game "${PROJECT_SOURCE_DIR}/GeneralsMD/Code/GameEngine")
 else()
  set(rts_shadow_game "${PROJECT_SOURCE_DIR}/Generals/Code/GameEngine")
 endif()
 rts_shadow_dir(${game}_savegame "${rts_shadow_game}/Source/Common/System/SaveGame" "${rts_shadow_root}/${game}/GameEngineSaveGame")
 rts_shadow_patch(${game}_savegame GameState.cpp 1 gamestate-save-dir)
 rts_shadow_patch(${game}_savegame GameState.cpp 1 gamestate-map-path-case)
 rts_shadow_patch(${game}_savegame GameState.cpp 1 gamestate-portable-separators)
 rts_shadow_patch(${game}_savegame GameState.cpp 1 gamestate-native-block)
 # Batch 51d: the marker block, "CHUNK_NativeSave", right after the game state's
 # (a Windows build's save menu reads up to that block and refuses one it does
 # not know; its load skips it): a native build's save is known as one
 # whatever becomes of its native block (NativeSaveState.cpp).
 rts_shadow_patch(${game}_savegame GameState.cpp 1 gamestate-native-marker)
 rts_shadow_patch(${game}_savegame GameState.cpp 1 gamestate-side-save)
 rts_shadow_patch(${game}_savegame GameState.cpp 1 gamestate-side-load)
 rts_shadow_patch(${game}_savegame GameState.cpp 1 gamestate-partition-order)
 # (Batch 48, the save through the menus; NativeSaveFile.cpp.) A save is
 # written to a new file beside the one it replaces and takes its name once it
 # is whole on the disk and closed (a full disk left the old save cut short,
 # and the last buffered write's failure passed as "Game saved"); a new save
 # takes no name that a folder or a link that leads nowhere has (batch 48b).
 # The lists' dates and times in the user's locale, as Windows'.
 # ScoreScreen.cpp: "Game saved" after a mission only when it was.
 # GameStateMap.cpp: no file or buffer left open by a save or load that fails,
 # and a scratch map cut short by a full disk fails the load.
 rts_shadow_patch(${game}_savegame GameState.cpp 1 gamestate-save-open)
 rts_shadow_patch(${game}_savegame GameState.cpp 1 gamestate-save-failed)
 rts_shadow_patch(${game}_savegame GameState.cpp 1 gamestate-save-done)
 rts_shadow_patch(${game}_savegame GameState.cpp 1 gamestate-save-name)
 rts_shadow_patch(${game}_savegame GameState.cpp 1 gamestate-native-date)
 rts_shadow_patch(${game}_savegame GameState.cpp 1 gamestate-native-time)
 rts_shadow_patch(${game}_savegame GameStateMap.cpp 2 gamestatemap-embed-leak)
 rts_shadow_patch(${game}_savegame GameStateMap.cpp 1 gamestatemap-embed-close)
 rts_shadow_patch(${game}_savegame GameStateMap.cpp 1 gamestatemap-embed-closed)
 rts_shadow_patch(${game}_savegame GameStateMap.cpp 1 gamestatemap-extract-close)
 rts_shadow_patch(${game}_savegame GameStateMap.cpp 1 gamestatemap-extract-read)
 rts_shadow_patch(${game}_savegame GameStateMap.cpp 1 gamestatemap-extract-closed)
 rts_shadow_dir(${game}_guimenus "${rts_shadow_game}/Source/GameClient/GUI/GUICallbacks/Menus" "${rts_shadow_root}/${game}/GameEngineMenus")
 rts_shadow_patch(${game}_guimenus ScoreScreen.cpp 1 scorescreen-mission-saved)
 rts_shadow_patch(${game}_object ExperienceTracker.cpp 1 side-experiencetracker)
 rts_shadow_patch(${game}_object FiringTracker.cpp 1 side-firingtracker)
 rts_shadow_patch(${game}_object WeaponSet.cpp 1 side-weaponset-pitch)
 rts_shadow_dir(${game}_objectbehavior "${rts_shadow_game}/Source/GameLogic/Object/Behavior" "${rts_shadow_root}/${game}/GameLogicObjectBehavior")
 rts_shadow_patch(${game}_objectbehavior DumbProjectileBehavior.cpp 1 side-dumbprojectile)
 rts_shadow_patch(${game}_objectbehavior PoisonedBehavior.cpp 1 side-poisoned)
 rts_shadow_patch(${game}_objectbehavior SpawnBehavior.cpp 1 side-spawn)
 rts_shadow_patch(${game}_objectupdate FlammableUpdate.cpp 1 side-flammable)
 rts_shadow_patch(${game}_objectupdate ParticleUplinkCannonUpdate.cpp 1 side-uplink)
 rts_shadow_dir(${game}_aiupdate "${rts_shadow_game}/Source/GameLogic/Object/Update/AIUpdate" "${rts_shadow_root}/${game}/GameLogicAIUpdate")
 rts_shadow_patch(${game}_aiupdate AssaultTransportAIUpdate.cpp 1 side-assault-member)
 rts_shadow_patch(${game}_aiupdate AssaultTransportAIUpdate.cpp 1 side-assault-occupants)
 rts_shadow_patch(${game}_aiupdate DozerAIUpdate.cpp 1 side-dozer-previous-task)
 rts_shadow_patch(${game}_aiupdate DozerAIUpdate.cpp 1 side-state-machine)
 rts_shadow_patch(${game}_aiupdate WorkerAIUpdate.cpp 1 side-dozer-previous-task)
 rts_shadow_patch(${game}_aiupdate JetAIUpdate.cpp 1 side-jet-landing)
 # Trains (batch 48b): the last car of a train loaded while its cars still stood
 # on each other (a Zero Hour USA01 save from the first seconds) took its own
 # locomotive for a trailer, and getPulled went round that ring for ever; a
 # locomotive that had lost its cars got new ones at a load, and cars that had
 # lost their locomotive stopped dead (each now knows its track's first
 # waypoint, in the field the locomotive's own is saved in). Distances along a
 # track wrap only while that gets anywhere, and a path into a ring the train
 # does not start on ends.
 rts_shadow_patch(${game}_aiupdate RailroadGuideAIUpdate.cpp 2 railroad-hitch-track)
 rts_shadow_patch(${game}_aiupdate RailroadGuideAIUpdate.cpp 1 railroad-hitch-search)
 rts_shadow_patch(${game}_aiupdate RailroadGuideAIUpdate.cpp 1 railroad-load-no-new-cars)
 rts_shadow_patch(${game}_aiupdate RailroadGuideAIUpdate.cpp 1 railroad-detached-track)
 rts_shadow_patch(${game}_aiupdate RailroadGuideAIUpdate.cpp 1 railroad-wrap-conductor)
 rts_shadow_patch(${game}_aiupdate RailroadGuideAIUpdate.cpp 1 railroad-wrap-position)
 rts_shadow_patch(${game}_aiupdate RailroadGuideAIUpdate.cpp 1 railroad-track-end)
 # (Batch 48c) The load's hitch made each car's maker the car ahead of it, not
 # the locomotive that made them all from its list of templates: a blast spares
 # its source's maker, so a car that blew up no longer took the one ahead along.
 rts_shadow_patch(${game}_aiupdate RailroadGuideAIUpdate.cpp 1 railroad-load-producer)
 # The trains again (batch 49): a VC6 build in a network game with a native one
 # differed from frame 2 on, in the trains alone. VC6 sums every three-term
 # product of this file z first (as it inlines Coord3D::length), subtracts
 # Get_Z_Rotation's unrounded result, folds the turn's products with 0 (no -0)
 # and multiplies by a reciprocal (Lib/VC6Expr.h).
 rts_shadow_patch(${game}_aiupdate RailroadGuideAIUpdate.cpp 1 railroad-collide-dist-zyx)
 rts_shadow_patch(${game}_aiupdate RailroadGuideAIUpdate.cpp 1 railroad-collide-push-zyx)
 rts_shadow_patch(${game}_aiupdate RailroadGuideAIUpdate.cpp 3 railroad-normalize-zyx)
 rts_shadow_patch(${game}_aiupdate RailroadGuideAIUpdate.cpp 1 railroad-collide-dot-zyx)
 rts_shadow_patch(${game}_aiupdate RailroadGuideAIUpdate.cpp 1 railroad-collide-heft-recip)
 rts_shadow_patch(${game}_aiupdate RailroadGuideAIUpdate.cpp 1 railroad-collide-spin-zyx)
 rts_shadow_patch(${game}_aiupdate RailroadGuideAIUpdate.cpp 1 railroad-collide-spin-rate)
 rts_shadow_patch(${game}_aiupdate RailroadGuideAIUpdate.cpp 1 railroad-anchor-dist-zyx)
 rts_shadow_patch(${game}_aiupdate RailroadGuideAIUpdate.cpp 1 railroad-track-dist-zyx)
 rts_shadow_patch(${game}_aiupdate RailroadGuideAIUpdate.cpp 1 railroad-turn-unrounded)
 rts_shadow_patch(${game}_aiupdate RailroadGuideAIUpdate.cpp 1 railroad-turn-zeros)
 rts_shadow_dir(${game}_scriptengine "${rts_shadow_game}/Source/GameLogic/ScriptEngine" "${rts_shadow_root}/${game}/GameLogicScriptEngine")
 rts_shadow_patch(${game}_scriptengine Scripts.cpp 1 side-script-frame)
 # (Batch 48c) Generals' script groups: whether each is on, which scripts
 # change and no Generals save says (Zero Hour's does).
 if(game STREQUAL "generals")
  rts_shadow_patch(${game}_scriptengine Scripts.cpp 1 side-script-group-active)
 endif()
 rts_shadow_patch(${game}_scriptengine ScriptEngine.cpp 1 attackpriority-save-order)
 rts_shadow_patch(${game}_ai TurretAI.cpp 1 side-state-machine)
 rts_shadow_patch(${game}_ai AIGuard.cpp 1 guard-substates-outer)
 rts_shadow_patch(${game}_ai AIGuard.cpp 1 guard-substates-aggressor)
 rts_shadow_patch(${game}_ai AITNGuard.cpp 1 guard-substates-tn-inner)
 rts_shadow_patch(${game}_ai AITNGuard.cpp 1 guard-substates-tn-outer)
 rts_shadow_patch(${game}_ai AITNGuard.cpp 1 guard-substates-tn-aggressor)
 if(game STREQUAL "zh")
  rts_shadow_patch(${game}_ai AIGuard.cpp 1 guard-substates-inner-zh)
  rts_shadow_patch(${game}_ai AIGuardRetaliate.cpp 1 guard-substates-retaliate-inner)
  rts_shadow_patch(${game}_ai AIGuardRetaliate.cpp 1 guard-substates-retaliate-outer)
  rts_shadow_patch(${game}_ai AIGuardRetaliate.cpp 1 guard-substates-retaliate-aggressor)
 else()
  rts_shadow_patch(${game}_ai AIGuard.cpp 1 guard-substates-inner)
 endif()
 rts_shadow_dir(${game}_common "${rts_shadow_game}/Source/Common" "${rts_shadow_root}/${game}/GameEngineCommon")
 rts_shadow_patch(${game}_common StateMachine.cpp 1 statemachine-side-idle-states)
 if(game STREQUAL "generals")
  # The INI CRC retail 1.08 computes, beside this one's (batch 52b; ini INI.cpp above).
  rts_shadow_patch(generals_common GameEngine.cpp 1 gameengine-ini-retail-begin)
  rts_shadow_patch(generals_common GameEngine.cpp 1 gameengine-ini-retail-end)
 endif()
 # Batch 53c: scripts that load a team into transports sort units and transports
 # by size with std::sort, which leaves 17 and more of equal sizes in an order
 # each C++ library chooses for itself (libstdc++, libc++ and VC6's STLport all
 # differ): which unit boards which transport. STLport's order everywhere
 # (Lib/VC6Sort.h; native_vc6_sort, native_partition_solver_*).
 rts_shadow_patch(${game}_common PartitionSolver.cpp 1 partitionsolver-include)
 rts_shadow_patch(${game}_common PartitionSolver.cpp 1 partitionsolver-sort-units)
 rts_shadow_patch(${game}_common PartitionSolver.cpp 1 partitionsolver-sort-spaces)
 rts_shadow_dir(${game}_specialpower "${rts_shadow_game}/Source/GameLogic/Object/SpecialPower" "${rts_shadow_root}/${game}/GameLogicSpecialPower")
 rts_shadow_patch(${game}_specialpower SpecialPowerModule.cpp 1 specialpower-load-timer)
 rts_shadow_dir(${game}_upgrade "${rts_shadow_game}/Source/GameLogic/Object/Upgrade" "${rts_shadow_root}/${game}/GameLogicUpgrade")
 rts_shadow_patch(${game}_upgrade RadarUpgrade.cpp 1 radarupgrade-load-count)
 rts_shadow_patch(${game}_upgrade PowerPlantUpgrade.cpp 1 powerplant-load-bonus)
 rts_shadow_patch(${game}_upgrade CostModifierUpgrade.cpp 1 costmodifier-load)
 rts_shadow_dir(${game}_create "${rts_shadow_game}/Source/GameLogic/Object/Create" "${rts_shadow_root}/${game}/GameLogicCreate")
 rts_shadow_patch(${game}_create GrantUpgradeCreate.cpp 1 grantupgrade-load-player)
 rts_shadow_patch(${game}_objectupdate MissileLauncherBuildingUpdate.cpp 1 missilelauncher-load-sound)
 rts_shadow_patch(${game}_objectupdate AIUpdate.cpp 1 aiupdate-load-goal-cell)
 rts_shadow_patch(${game}_objectupdate AIUpdate.cpp 1 aiupdate-side-path-timestamp)
 rts_shadow_patch(${game}_objectupdate AIUpdate.cpp 1 aiupdate-side-is-moving)
 rts_shadow_patch(${game}_objectupdate AIUpdate.cpp 1 aiupdate-side-blocked)
 rts_shadow_patch(${game}_objectupdate HordeUpdate.cpp 1 side-horde)
 rts_shadow_dir(${game}_logicsystem "${rts_shadow_game}/Source/GameLogic/System" "${rts_shadow_root}/${game}/GameLogicSystem")
 rts_shadow_patch(${game}_logicsystem GameLogic.cpp 1 gamelogic-overrides-order)
 rts_shadow_patch(${game}_logicsystem GameLogic.cpp 1 gamelogic-buildable-order)
 if(game STREQUAL "zh")
  rts_shadow_patch(${game}_upgrade GrantScienceUpgrade.cpp 1 grantscience-load)
  rts_shadow_patch(${game}_create GrantUpgradeCreate.cpp 1 grantupgrade-load-stats)
 endif()
 rts_shadow_dir(${game}_contain "${rts_shadow_game}/Source/GameLogic/Object/Contain" "${rts_shadow_root}/${game}/GameLogicContain")
 if(game STREQUAL "zh")
  rts_shadow_patch(${game}_contain TunnelContain.cpp 1 tunnel-load-register)
 endif()
 rts_shadow_patch(${game}_contain OpenContain.cpp 1 opencontain-load-pathfind-cell)
 rts_shadow_dir(${game}_objectbody "${rts_shadow_game}/Source/GameLogic/Object/Body" "${rts_shadow_root}/${game}/GameLogicObjectBody")
 rts_shadow_patch(${game}_objectbody InactiveBody.cpp 1 inactivebody-die-called)
 rts_shadow_patch(${game}_object WeaponSet.cpp 1 weaponset-load-empty-slot)
 rts_shadow_patch(${game}_object PartitionManager.cpp 1 partition-load-unlook)
 rts_shadow_patch(${game}_object PartitionManager.cpp 1 partition-load-no-collide)
 rts_shadow_dir(${game}_rts "${rts_shadow_game}/Source/Common/RTS" "${rts_shadow_root}/${game}/GameEngineRTS")
 rts_shadow_patch(${game}_rts Team.cpp 1 team-member-order)
 rts_shadow_patch(${game}_rts ScoreKeeper.cpp 1 scorekeeper-save-order)
 rts_shadow_patch(${game}_rts Team.cpp 1 team-id-counter-loaded)
 rts_shadow_patch(${game}_rts Team.cpp 1 team-id-counter-save)
 rts_shadow_patch(${game}_rts Team.cpp 1 team-id-counter-keep)
 rts_shadow_patch(${game}_rts Team.cpp 1 team-id-counter-max)
 rts_shadow_patch(${game}_rts Team.cpp 1 team-production-script)
 rts_shadow_patch(${game}_rts Team.cpp 1 team-relation-save-order)
 rts_shadow_patch(${game}_rts Player.cpp 1 player-relation-save-order)
 rts_shadow_patch(${game}_rts Money.cpp 1 side-money-income)
 rts_shadow_patch(${game}_rts ResourceGatheringManager.cpp 1 rgm-center-load)
 rts_shadow_patch(${game}_rts ResourceGatheringManager.cpp 1 rgm-warehouse-load)
 rts_shadow_dir(${game}_logicinclude "${rts_shadow_game}/Include/GameLogic" "${rts_shadow_root}/${game}/GameEngineInclude/GameLogic")
 rts_shadow_patch(${game}_logicinclude Object.h 1 object-native-save-friend)
 rts_shadow_patch(${game}_logicinclude PartitionManager.h 1 partitiondata-native-save-friend)
 rts_shadow_patch(${game}_logicinclude Weapon.h 1 weaponstore-native-save-friend)
 rts_shadow_patch(${game}_logicinclude AIDock.h 1 aidock-side-action-frame)
 rts_shadow_patch(${game}_logicinclude ScriptEngine.h 1 scriptengine-native-save-friend)
 rts_shadow_patch(${game}_logicinclude GameLogic.h 1 gamelogic-native-save-friend)
 rts_shadow_patch(${game}_logicinclude AI.h 1 aigroup-native-save-friend)
 rts_shadow_patch(${game}_logicinclude AI.h 1 ai-native-save-friend)
 rts_shadow_dir(${game}_commoninclude "${rts_shadow_game}/Include/Common" "${rts_shadow_root}/${game}/GameEngineInclude/Common")
 rts_shadow_patch(${game}_commoninclude Team.h 1 team-native-save-friend)
 rts_shadow_patch(${game}_commoninclude Team.h 1 teamfactory-native-save-friend)
 rts_shadow_patch(${game}_commoninclude Energy.h 1 energy-native-save-friend)
 rts_shadow_patch(${game}_commoninclude Player.h 1 player-native-save-friend)
 # (batch 49) sizeof( this ) in a logic CRC: a pointer's size.
 rts_shadow_patch(${game}_commoninclude BitFlagsIO.h 1 bitflags-crc-size)
 rts_shadow_dir(${game}_clientinclude "${rts_shadow_game}/Include/GameClient" "${rts_shadow_root}/${game}/GameEngineInclude/GameClient")
 rts_shadow_patch(${game}_clientinclude GameClient.h 1 gameclient-native-save-friend)
 list(APPEND rts_shadow_device_dir_map "${rts_shadow_game}/Include|${rts_shadow_root}/${game}/GameEngineInclude")
endforeach()
# Batch 46b (review of batch 46): more of what a load lost or redid, each
# through the side channel (its fields gated on the native block's version 2,
# rtsNativeSideXferSince: a version 1 block does not have them) or patched not
# to run while a load runs. AIGuard.cpp's and Zero Hour's AIGuardRetaliate.cpp's
# return states saved their scan frame only, not their move-to base (the goal,
# the path request: after a load the unit asked for a path to (0,0,0));
# ScriptEngine.cpp saved only the head of each team's or object's chain of
# sequential scripts (m_nextScriptInSequence: the scripts queued behind it
# vanished); the containers that make their payload as the object is made
# (Zero Hour's OverlordContain.cpp and HelixContain.cpp, GarrisonContain.cpp's
# initial roster and MobNexusContain.cpp's payload) made it again under every
# load, beside the saved one (a second Avenger turret); DumbProjectileBehavior.cpp
# dropped the launcher's weapon bonus its shell detonates with
# (m_extraBonusFlags, no version saves it); Path.cpp dropped computePointOnPath's
# cache and the flight path's recent start; Zero Hour's
# GenerateMinefieldBehavior.cpp is an update module whose xfer extends
# BehaviorModule's, so its wake frame was never saved; PropagandaTowerBehavior.cpp
# put each loaded inside-list entry at the head (the list came back reversed);
# ParkingPlaceBehavior.cpp built an airfield's parking info as the load began,
# though the save had not built it yet (it is built lazily, and the later
# build sets the doors not held); Player.cpp's power brown-out edges fired as a
# load added each object's energy in turn (consumers before their power), and
# paused and unpaused the special powers, overwriting their saved pause frame
# and percent (the save holds the radar and disabled states the edges set);
# Zero Hour's SpectreGunshipUpdate.cpp read a version 1 save's decals raw, at
# this build's size of the struct (24 bytes, the file has 12: the rest of the
# object was read off by 12 for each); JetAIUpdate.cpp's takeoff and landing
# state saved only its path-following base, so a load left the lift and speed
# its onEnter took (a jet on the runway climbs by that lift) as the pool gave
# them; GameState.cpp's load emptied a map name it could not place (a challenge
# game's "nomap"), which its save had kept; AIStates.cpp's attack move saved
# no command source to restore when its attack ends (m_commandSrc, which the
# constructor does not set: after a load a Red Guard's AI capture took the
# pool's value, a player's command, and stopped); SpecialPowerModule.cpp's load
# post-process added a superweapon timer for the object's controlling player
# beside the ones InGameUI::xfer had put back as saved (a second timer for a
# command center that had changed sides); Team.cpp's prototype kept its own
# copies of its generic scripts, which all its teams evaluate, out of the
# save (their conditions' caches: after a load a condition whose cached value
# had stood was evaluated anew, and a team's script ran a frame early or late).
# Friends of the native block also: WeaponSet.h (a reskinned object's weapon
# set, which the load looks up through the template it was parsed in: the next
# weapon set update saw another set and rebuilt the weapons) and, in Core's
# Pathfinder, ZoneBlock.h (the zones, saved as they were: pending zones were
# calculated at once by a load), and AIStateMachine.h (an AI machine's move
# states other than its current one: AIFollowPathState::onEnter asks for its
# first path before it sets whether that path's goal is adjusted, so it took
# the flag its last entry left; after a load, the constructor's).
foreach(game zh generals)
 rts_shadow_patch(${game}_ai AIGuard.cpp 1 guard-return-base)
 rts_shadow_patch(${game}_ai AIStates.cpp 1 side-attackmove-command-source)
 # (Batch 48c) Who gave a command that waits (AICommandParmsStorage::doXfer).
 rts_shadow_patch(${game}_ai AIStates.cpp 1 side-command-source)
 rts_shadow_patch(${game}_rts Team.cpp 1 team-generic-scripts)
 rts_shadow_patch(${game}_specialpower SpecialPowerModule.cpp 1 specialpower-load-ui-saved)
 rts_shadow_patch(${game}_scriptengine ScriptEngine.cpp 1 seqscript-side-chain)
 # setTimer and adjustTimer (batch 49): seconds to frames in the order VC6
 # multiplies (a 10 second timer ran out a frame late natively).
 rts_shadow_patch(${game}_scriptengine ScriptEngine.cpp 2 scriptengine-timer-frames)
 rts_shadow_patch(${game}_contain GarrisonContain.cpp 1 payload-load-garrison)
 rts_shadow_patch(${game}_contain MobNexusContain.cpp 1 payload-load-mobnexus)
 rts_shadow_patch(${game}_objectbehavior DumbProjectileBehavior.cpp 1 side-dumbprojectile-bonus)
 rts_shadow_patch(${game}_objectbehavior PropagandaTowerBehavior.cpp 1 propaganda-inside-order)
 rts_shadow_patch(${game}_objectbehavior ParkingPlaceBehavior.cpp 1 parking-load-lazy-info)
 rts_shadow_patch(${game}_rts Player.cpp 1 brownout-load-quiet)
 rts_shadow_patch(${game}_aiupdate JetAIUpdate.cpp 1 side-jet-takeoff-lift)
 rts_shadow_patch(${game}_savegame GameState.cpp 1 gamestate-portable-bare-name)
 rts_shadow_patch(${game}_logicinclude WeaponSet.h 1 weaponset-native-save-friend)
 rts_shadow_patch(${game}_logicinclude AIStateMachine.h 1 aimove-native-save-friend)
 if(game STREQUAL "zh")
  # (Batch 48c) Zero Hour's aircraft carrier, likewise: a save from before its
  # first update had none of its jets, and they never came after the load.
  rts_shadow_patch(${game}_objectbehavior FlightDeckBehavior.cpp 1 flightdeck-load-lazy-info)
  rts_shadow_patch(${game}_ai AIGuardRetaliate.cpp 1 guard-return-base)
  rts_shadow_patch(${game}_contain OverlordContain.cpp 1 payload-load-overlord)
  rts_shadow_patch(${game}_contain HelixContain.cpp 1 payload-load-helix)
  rts_shadow_patch(${game}_objectbehavior GenerateMinefieldBehavior.cpp 1 minefield-side-wake)
  rts_shadow_patch(${game}_objectupdate SpectreGunshipUpdate.cpp 1 spectre-v1-decal-skip)
 endif()
endforeach()
# Batch 46c (review of batch 46b): more of what a load lost or redid, through
# the side channel (gated on the native block's version 3) or not run while a
# load runs. GrantUpgradeCreate.cpp's object branch gave the object its
# upgrade as the load made it (the player branch was already patched): the
# upgrade's modules ran on an object with no position yet (an Infantry
# general's bunker laid its mines again, at the map origin). EMPUpdate.cpp's
# pulse saved a version only, not even its UpdateModule base (its timers and
# wake frame restarted; the saved sleepy heap no longer fitted), and Zero
# Hour's LeafletDropBehavior there its wake frame; Zero Hour's
# DeliverPayloadAIUpdate.h's HeadOffMapState the facing it turns away from
# (a cargo plane was killed on its first turn after a load); Generals'
# DeliverPayloadAIUpdate.cpp the last approach distance and the pre-open
# distance (Zero Hour saves both); Zero Hour's BunkerBusterBehavior.cpp its
# victim; SpawnBehavior.cpp the next spawn's template (an Angry Mob's next
# member) and its wake frame; PhysicsUpdate.cpp the last object collided
# with (the slow deaths read it). Object.cpp's xfer set the object's matrix
# again while saving: that re-derived the cached angle and dirtied the
# partition data, so a game that saved went on differently from one that did
# not; the native block now restores the cached angle and heights a load
# would re-derive (Thing.h: a friend). RadiusDecal.cpp: no decal without a
# projected shadow manager (the headless engine has none; the local player's
# delivery superweapons crashed). TunnelTracker.cpp: the network's nemesis and its
# age (the guards inside attack it for four seconds; after a load they picked
# another target). TurretAI.cpp: the victim's team when the attack began
# (its load post-process took the team at the load: a turret whose victim had
# changed teams kept aiming rather than ending the attack). GameLogic.cpp's
# destroy list: a load that failed before GameLogic's load post-process left
# the sleepy heap holding modules whose index UpdateModule::xfer had cleared
# (-1); the cleanup (GameLogic::reset) erased index -1 and crashed. The index
# is taken from the heap's array when it does not point at the module.
# ScoreKeeper.cpp: a count map's entry saved its template by name only; a
# map's template override and its base share the name, and the load gave both
# entries the base (one count lost): the entry's place in the overrides.
# AIUpdate.cpp's aiupdate-load-goal-cell (batch 46b) now also keeps a unit's
# saved cell when its position gives another (a container moves its riders
# without Pathfinder::updatePos: a garrisoned stinger soldier's cell changed
# at a load). Zero Hour's AnimationSteeringUpdate.cpp: the turn animation in
# progress and its next transition frame (a load restarted a turning vehicle as
# straight while its drawable kept the turn flags; its container saw the
# flags change and redeployed its riders).
foreach(game zh generals)
 rts_shadow_patch(${game}_create GrantUpgradeCreate.cpp 1 grantupgrade-load-object)
 rts_shadow_patch(${game}_logicsystem GameLogic.cpp 1 gamelogic-destroy-stale-index)
 rts_shadow_patch(${game}_objectupdate EMPUpdate.cpp 1 emp-side-state)
 rts_shadow_patch(${game}_objectbehavior SpawnBehavior.cpp 1 spawn-side-template-index)
 rts_shadow_patch(${game}_commoninclude Thing.h 1 thing-native-save-friend)
 rts_shadow_patch(${game}_object Object.cpp 1 object-save-no-transform)
 rts_shadow_patch(${game}_objectupdate PhysicsUpdate.cpp 1 physics-side-last-collidee)
 rts_shadow_patch(${game}_rts TunnelTracker.cpp 1 tunneltracker-side-nemesis)
 rts_shadow_patch(${game}_rts ScoreKeeper.cpp 1 scorekeeper-side-override-save)
 rts_shadow_patch(${game}_rts ScoreKeeper.cpp 1 scorekeeper-side-override-load)
 rts_shadow_patch(${game}_ai TurretAI.cpp 1 turretai-side-victim-team)
 rts_shadow_patch(${game}_ai TurretAI.cpp 1 turretai-load-victim-team)
 if(game STREQUAL "zh")
  rts_shadow_patch(${game}_objectupdate EMPUpdate.cpp 1 leafletdrop-side-state)
  rts_shadow_patch(${game}_objectbehavior BunkerBusterBehavior.cpp 1 bunkerbuster-side-victim)
  rts_shadow_patch(${game}_objectupdate AnimationSteeringUpdate.cpp 1 animsteer-side-state)
  rts_shadow_dir(${game}_moduleinclude "${PROJECT_SOURCE_DIR}/GeneralsMD/Code/GameEngine/Include/GameLogic/Module" "${rts_shadow_root}/${game}/GameEngineInclude/GameLogic/Module")
  rts_shadow_patch(${game}_moduleinclude DeliverPayloadAIUpdate.h 1 headoffmap-side-facing)
 else()
  rts_shadow_patch(${game}_aiupdate DeliverPayloadAIUpdate.cpp 1 deliverpayload-side-distance)
 endif()
endforeach()
# Batch 46d (the reviews of batch 46c), native block version 4: the side
# channel carries a guard's last position of the object it guards (AIGuard.cpp's
# AIGuardIdleState::m_guardeePos, which its constructor leaves unset and no
# version saves: a unit guarding an object walked back to it after a load), an
# attack's victim team when it began (AIStates.cpp's AIAttackState, the same
# gap as 46c's TurretAI: its load post-process took the victim's team at the
# load), and Zero Hour's MOAB's target and whether it was given
# (SmartBombTargetHomingUpdate.cpp: a falling MOAB stopped homing after a
# load). VictoryConditions.cpp has no xfer: its defeat and victory state goes
# in the block (a load announced a player's defeat again, revealed the map
# and killed the player again; victory-native-save.append). StateMachine.cpp,
# a machine with no current state (AIUpdateInterface::joinTeam, a finished
# reinforcement with no teammate that has an AI): Zero Hour's save no longer
# sets the default state as current (its heal: the first save wrote 999999,
# the next 0; statemachine-save-no-heal); Generals' save threw (xferSnapshot
# of null) and now writes the default state, its ID and snapshot (its load
# throws on Zero Hour's 999999; statemachine-save-default-id,
# statemachine-save-no-current); a native load gives it none again.
# StealthUpdate.cpp: the disguise that update() puts back after a load with
# the native block keeps the physics the save holds (the reset stopped a
# moving bomb truck for a frame).
# VeterancyGainCreate.cpp: no start level while a load makes the object (as
# GrantUpgradeCreate's: the object's xfer restores its level and what the
# level gave). AIUpdate.cpp's aiupdate-load-goal-cell (batch 46b, 46c) applies
# only to a load with the native block: a save without it (a Windows one)
# loads as upstream's (the cells it kept rely on the block's restore of the
# cells' units; without it the position's cell stayed marked).
# MinefieldBehavior.cpp: the units that set a minefield off and where they
# were, which the load cleared (one still standing on it set it off again),
# go through the side channel.
foreach(game zh generals)
 rts_shadow_patch(${game}_ai AIGuard.cpp 1 guard-idle-side-pos)
 rts_shadow_patch(${game}_ai AIStates.cpp 1 attack-side-victim-team)
 rts_shadow_patch(${game}_ai AIStates.cpp 1 attack-load-victim-team)
 rts_shadow_patch(${game}_scriptengine VictoryConditions.cpp 1 victory-native-save-friend)
 rts_shadow_append(${game}_scriptengine VictoryConditions.cpp victory-native-save)
 rts_shadow_patch(${game}_objectupdate StealthUpdate.cpp 2 stealth-load-keep-physics)
 rts_shadow_patch(${game}_create VeterancyGainCreate.cpp 1 veterancygain-load)
 rts_shadow_patch(${game}_objectbehavior MinefieldBehavior.cpp 1 minefield-side-detonators)
 if(game STREQUAL "zh")
  rts_shadow_patch(${game}_objectupdate SmartBombTargetHomingUpdate.cpp 1 smartbomb-side-target)
  rts_shadow_patch(${game}_common StateMachine.cpp 1 statemachine-save-no-heal)
 else()
  rts_shadow_patch(${game}_common StateMachine.cpp 1 statemachine-save-default-id)
  rts_shadow_patch(${game}_common StateMachine.cpp 1 statemachine-save-no-current)
 endif()
endforeach()
# Batch 46e (the reviews of batch 46d), native block version 5:
# AIGuard.cpp's AIGuardMachine::xfer saves its idle state through the side
# channel whichever state is current (StateMachine::xfer saves the current
# one only, and the idle state keeps the guarded object's last position,
# guard-idle-side-pos: a save while the guard returned, fought or chased lost
# it, and the unit walked back once more after the load). AITNGuard.cpp's and
# Zero Hour's AIGuardRetaliate.cpp's states keep nothing from one entry to the
# next (their idle states' m_guardeePos is never used; the scan frames are
# set on entry). TurretAI.cpp: whether the turret's attack is a force attack
# (m_isForceAttacking, which no version saves: a turret force-attacking a
# neutral or own building stopped after a load), in the side record of
# turretai-side-victim-team. MinefieldBehavior.cpp's detonator count
# (minefield-side-detonators) is an UnsignedInt from version 5 on, checked
# against the side channel's bytes left (rtsNativeSideXferCount).
foreach(game zh generals)
 rts_shadow_patch(${game}_ai AIGuard.cpp 1 guard-machine-side-idle)
 rts_shadow_patch(${game}_ai TurretAI.cpp 1 turretai-side-force-attack)
endforeach()
# Batch 46f (the review of batch 46e), native block version 6: the guard mode,
# which no version saves. AIGuard.cpp: AIGuardMachine::m_guardMode, in the side
# record of guard-machine-side-idle (AIGuardState::xfer makes a new machine,
# GUARDMODE_NORMAL; only onEnter set the mode). AIUpdate.cpp: the AI's copy
# (AIUpdateInterface::m_guardMode), which AIGuardState::onEnter gives the next
# guard machine. A guard of flying units only (the jets' "guard air") or
# without pursuit was a normal guard after a load. AITNGuard.cpp's machine is
# not patched: the only tunnel guard order (a script's) is GUARDMODE_NORMAL,
# which its load's new machine has.
foreach(game zh generals)
 rts_shadow_patch(${game}_ai AIGuard.cpp 1 guard-machine-side-mode)
 rts_shadow_patch(${game}_objectupdate AIUpdate.cpp 1 aiupdate-side-guard-mode)
endforeach()
# Generals' DeliverPayloadAIUpdate.cpp (batch 46e, the scenario tests in the
# GCC ASan tree): a delivered cluster mine's GenerateMinefieldBehavior is found
# with findUpdateModule, whose cast to UpdateModule is undefined there (Generals'
# GenerateMinefieldBehavior is a BehaviorModule; Zero Hour's is an UpdateModule)
# and UBSan reports it. The patch does the same lookup (Object::findModule's,
# the first module of that name) and casts from BehaviorModule.
rts_shadow_patch(generals_aiupdate DeliverPayloadAIUpdate.cpp 1 deliverpayload-minefield-cast)
# Batch 47: more logic float expressions as VC6 compiles them (the Windows
# replays' CRCs against a VC6 build's word dumps; Lib/VC6Expr.h).
foreach(game zh generals)
 if(game STREQUAL "zh")
  set(rts_shadow_game "${PROJECT_SOURCE_DIR}/GeneralsMD/Code/GameEngine")
 else()
  set(rts_shadow_game "${PROJECT_SOURCE_DIR}/Generals/Code/GameEngine")
 endif()
 rts_shadow_dir(${game}_dockupdate "${rts_shadow_game}/Source/GameLogic/Object/Update/DockUpdate" "${rts_shadow_root}/${game}/GameLogicDockUpdate")
 # MissileAIUpdate::projectileFireAtObjectOrPosition: the launch direction's
 # first Normalize summed z first as VC6 inlines it (the second is in order).
 rts_shadow_patch(${game}_aiupdate MissileAIUpdate.cpp 1 missile-fire-dir-zyx)
 # Thing.cpp: Matrix3D::Transform_Vector inlined into convertBonePosToWorldPos
 # and transformPoint, each row's three products summed in VC6's order (its
 # inlined mul is as matrix3d-mul-vc6).
 rts_shadow_patch(${game}_thing Thing.cpp 1 thing-bone-world-pos)
 rts_shadow_patch(${game}_thing Thing.cpp 1 thing-transform-point)
 # Buildings that fall (batch 49): the collapse's speed, rounded at each step (a
 # double 1.0 made it double natively, and the ruin went a frame late), and the
 # topple's, its crushed ground (weapons fired along it), its rotations and its
 # burst: Sin's and Cos's results unrounded, sums in VC6's order; the heading
 # it is turned to when it lies (batch 54: ACos's result unrounded, which only
 # Windows' msvcrt shows, a double where Wine's has a float). And how near
 # a crushed vehicle's one crush point has to be.
 rts_shadow_patch(${game}_objectupdate StructureCollapseUpdate.cpp 1 structurecollapse-fall-rate)
 rts_shadow_patch(${game}_objectupdate StructureToppleUpdate.cpp 1 structuretopple-burst-trig)
 rts_shadow_patch(${game}_objectupdate StructureToppleUpdate.cpp 1 structuretopple-acceleration)
 rts_shadow_patch(${game}_objectupdate StructureToppleUpdate.cpp 1 structuretopple-rotate)
 rts_shadow_patch(${game}_objectupdate StructureToppleUpdate.cpp 1 structuretopple-component-trig)
 rts_shadow_patch(${game}_objectupdate StructureToppleUpdate.cpp 1 structuretopple-max-distance)
 rts_shadow_patch(${game}_objectupdate StructureToppleUpdate.cpp 1 structuretopple-crush-trig)
 rts_shadow_patch(${game}_objectupdate StructureToppleUpdate.cpp 1 structuretopple-crush-last-trig)
 rts_shadow_patch(${game}_objectupdate StructureToppleUpdate.cpp 1 structuretopple-line-trig)
 rts_shadow_patch(${game}_objectupdate StructureToppleUpdate.cpp 1 structuretopple-line-end-trig)
 rts_shadow_patch(${game}_objectupdate StructureToppleUpdate.cpp 1 structuretopple-done-rotate)
 rts_shadow_patch(${game}_objectupdate PhysicsUpdate.cpp 1 physics-crush-too-far)
 # Places on a circle (batch 49: a starting unit an ulp off in a VC6 build's
 # first frame): "r * Cos(a)" and the like, whose product VC6 makes from fcos's
 # unrounded result (Lib/VC6Expr.h, UnroundedTrig), in every game logic file
 # that has one; and a rectangle's corners and bounds, where one of the two
 # results stays in its register, with two sums in VC6's order.
 rts_shadow_dir(${game}_commonsystem "${rts_shadow_game}/Source/Common/System" "${rts_shadow_root}/${game}/GameEngineSystem")
 rts_shadow_patch(${game}_object PartitionManager.cpp 1 partition-findposition-trig)
 rts_shadow_patch(${game}_object PartitionManager.cpp 1 partition-rect-points-trig)
 rts_shadow_patch(${game}_object PartitionManager.cpp 1 partition-rect-corners-trig)
 rts_shadow_patch(${game}_object PartitionManager.cpp 1 partition-rect-corners-sums)
 rts_shadow_patch(${game}_object PartitionManager.cpp 1 partition-rect-corners-sums-x)
 # An angle read without having been set (rotateObjAroundLocoPivot returns
 # before it sets relAngle): 0, no chance between two native builds. VC6 finds
 # a heap address there as a float, a number so small that the tank's speed is
 # what 0 gives as long as the address is below 0x32C90FDB (batch 51b; batch
 # 49b took it for the locomotor's address and the cause of two replays'
 # difference, which was a NaN compare, locomotor-force-clamp-nan below).
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-treads-rel-angle)
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-wheels-offset-trig)
 rts_shadow_patch(${game}_object ObjectCreationList.cpp 1 ocl-payload-error-trig)
 rts_shadow_patch(${game}_object ObjectCreationList.cpp 1 ocl-payload-start-trig)
 rts_shadow_patch(${game}_object Weapon.cpp 1 weapon-scatter-cos)
 rts_shadow_patch(${game}_object Weapon.cpp 1 weapon-scatter-sin)
 rts_shadow_patch(${game}_ai AIStates.cpp 1 aistates-rappel-trig)
 rts_shadow_patch(${game}_ai AIGroup.cpp 1 aigroup-helicopter-trig)
 rts_shadow_patch(${game}_objectupdate HelicopterSlowDeathUpdate.cpp 1 helicopterdeath-force-trig)
 rts_shadow_patch(${game}_objectupdate MobMemberSlavedUpdate.cpp 1 mobmember-catchup-trig)
 rts_shadow_patch(${game}_objectupdate SlavedUpdate.cpp 5 slaved-guard-offset-cos)
 rts_shadow_patch(${game}_objectupdate SlavedUpdate.cpp 5 slaved-guard-offset-sin)
 rts_shadow_patch(${game}_contain OpenContain.cpp 1 contain-scatter-trig)
 rts_shadow_patch(${game}_contain TunnelContain.cpp 1 contain-scatter-trig)
 rts_shadow_patch(${game}_contain GarrisonContain.cpp 1 garrison-exit-trig)
 rts_shadow_patch(${game}_contain GarrisonContain.cpp 1 garrison-exit-other-side-trig)
 rts_shadow_patch(${game}_objectbehavior GenerateMinefieldBehavior.cpp 1 minefield-circle-trig)
 rts_shadow_patch(${game}_objectbehavior ParkingPlaceBehavior.cpp 1 parking-offset-trig)
 rts_shadow_patch(${game}_aiupdate JetAIUpdate.cpp 1 jet-taxi-lines-trig)
 rts_shadow_patch(${game}_commonsystem Geometry.cpp 1 geometry-2dbounds-trig)
 rts_shadow_patch(${game}_commonsystem Geometry.cpp 1 geometry-2dbounds-sums)
 rts_shadow_patch(${game}_commonsystem Geometry.cpp 1 geometry-2dbounds-sums-x)
 if(game STREQUAL "zh")
  rts_shadow_patch(${game}_objectbehavior FlightDeckBehavior.cpp 1 flightdeck-offset-trig)
 endif()
 # SlowDeathBehavior.cpp's calcRandomForce (an infantry flung by its death):
 # VC6 calls out-of-line Rotate_Z and Rotate_Y copies, fsin and fcos unrounded.
 rts_shadow_patch(${game}_objectbehavior SlowDeathBehavior.cpp 1 slowdeath-random-force-rotate)
 # PhysicsUpdate.cpp: VC6 sums onCollide's distance, the velocity's squares (getVelocityMagnitude,
 # inlined in onCollide too) and getForwardSpeed3D's terms z first.
 rts_shadow_patch(${game}_objectupdate PhysicsUpdate.cpp 1 physics-velmag-zyx)
 rts_shadow_patch(${game}_objectupdate PhysicsUpdate.cpp 1 physics-forward3d-zyx)
 rts_shadow_patch(${game}_objectupdate PhysicsUpdate.cpp 1 physics-collide-dist-zyx)
 # AIStates.cpp's missile lead (AIMoveToState::update): the length summed x last, then
 # float arithmetic rounded at each step, as VC6 computes it (natively 0.5 made it double).
 rts_shadow_patch(${game}_ai AIStates.cpp 1 aistates-missile-lead-zyx)
 # DumbProjectileBehavior.cpp: the flight direction's Normalize (one in Generals,
 # two in Zero Hour), Length2 summed z first.
 if(game STREQUAL "zh")
  rts_shadow_patch(${game}_objectbehavior DumbProjectileBehavior.cpp 2 dumbprojectile-dir-zyx)
 else()
  rts_shadow_patch(${game}_objectbehavior DumbProjectileBehavior.cpp 1 dumbprojectile-dir-zyx)
 endif()
 # PartitionManager.cpp: the 3D squared distances (calcSqrDist_3D, inlined only in
 # collideTest_Sphere_Sphere, and distCalcProc_CenterAndCenter_3D and _BoundaryAndBoundary_3D)
 # summed z first, as VC6 compiles them.
 rts_shadow_patch(${game}_object PartitionManager.cpp 1 partition-sqrdist3d-zyx)
 rts_shadow_patch(${game}_object PartitionManager.cpp 1 partition-center3d-zyx)
 rts_shadow_patch(${game}_object PartitionManager.cpp 1 partition-boundary3d-zyx)
 # DockUpdate::computeApproachPosition and DozerAIUpdate::findGoodBuildOrRepairPosition:
 # the offset's Normalize, Length2 summed z first as VC6 inlines it.
 rts_shadow_patch(${game}_dockupdate DockUpdate.cpp 1 dock-approach-dir-zyx)
 rts_shadow_patch(${game}_aiupdate DozerAIUpdate.cpp 1 dozer-repair-dir-zyx)
 # NeutronMissileSlowDeathUpdate.cpp's blast: the distance summed x last ((y + z) + x).
 rts_shadow_patch(${game}_objectupdate NeutronMissileSlowDeathUpdate.cpp 1 neutron-blast-dist-yzx)
 # Locomotor::locoUpdate_moveTowardsPosition: a braking projectile's 3D distance; VC6
 # reuses the 2D distance's dx*dx and dy*dy, so the sum is (dz*dz + dx*dx) + dy*dy.
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-projectile-dist-zxy)
 # maintainCurrentPositionWings: the aim angle (VC6 adds aimDir to fpatan's unrounded
 # result) and the aim point (it multiplies Cos's and Sin's unrounded results).
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-maintain-wings-atan-unrounded)
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-maintain-wings-trig-unrounded)
 # calcFlightPath's length and direction of the shot: Length2 summed x last
 # (y first for the length, z first for Normalize), as VC6 inlines both.
 rts_shadow_patch(${game}_objectbehavior DumbProjectileBehavior.cpp 1 dumbprojectile-flightpath-yzx)
 # ToppleUpdate::onCollide's topple speed: the crusher's speed summed z first, as
 # VC6 inlines Coord3D::length there.
 rts_shadow_patch(${game}_objectupdate ToppleUpdate.cpp 1 topple-speed-zyx)
 # update's flight path adjustment for a moving victim: the distance summed z
 # first, and delta.normalize()'s length the same sum (VC6 reuses it).
 rts_shadow_patch(${game}_objectbehavior DumbProjectileBehavior.cpp 1 dumbprojectile-victim-moved-zyx)
 rts_shadow_patch(${game}_objectbehavior DumbProjectileBehavior.cpp 1 dumbprojectile-victim-normalize-cse)
 # Zero Hour's JetTakeoffOrLandingState::update: the takeoff's distance to the runway
 # end (which scales the jet's lift) summed z first, as VC6 inlines Coord3D::length.
 if(game STREQUAL "zh")
  rts_shadow_patch(${game}_aiupdate JetAIUpdate.cpp 1 jet-takeoff-dist-zyx)
 endif()
endforeach()
rts_shadow_dir(core_gameclient "${PROJECT_SOURCE_DIR}/Core/GameEngine/Source/GameClient" "${rts_shadow_root}/core/GameEngineClient")
rts_shadow_patch(core_gameclient RadiusDecal.cpp 1 radiusdecal-no-shadow-manager)
# The user's map cache (batch 48b): written to "Maps/MapCache.ini", where the
# next start reads it, not to a file named "Maps\MapCache.ini"; such a file
# is removed. (Batch 48c) It takes the old one's place only once it is whole,
# and it stands for a map only while the map's time is the cached one too (and,
# in Generals, whose cache has no name tags, only for a map without one).
rts_shadow_patch(core_gameclient MapUtil.cpp 1 maputil-cache-include)
rts_shadow_patch(core_gameclient MapUtil.cpp 1 maputil-cache-separator)
rts_shadow_patch(core_gameclient MapUtil.cpp 1 maputil-cache-open)
rts_shadow_patch(core_gameclient MapUtil.cpp 1 maputil-cache-close)
rts_shadow_patch(core_gameclient MapUtil.cpp 1 maputil-cache-same)
rts_shadow_append(core_gameclient MapUtil.cpp maputil-cache)
# Before GameLogic's: its AIPathfind.h includes these by "Pathfinder/NAME.h".
rts_shadow_dir(core_pathfinderinclude "${PROJECT_SOURCE_DIR}/Core/GameEngine/Include/GameLogic/Pathfinder" "${rts_shadow_root}/core/GameEngineInclude/GameLogic/Pathfinder")
rts_shadow_patch(core_pathfinderinclude PathfindCell.h 1 pathfindcell-native-save-friend)
rts_shadow_patch(core_pathfinderinclude PathfindZoneManager.h 1 zonemanager-native-save-friend)
rts_shadow_patch(core_pathfinderinclude PathfindCellInfo.h 1 pathfindcellinfo-native-save-friend)
rts_shadow_patch(core_pathfinderinclude ZoneBlock.h 1 zoneblock-native-save-friend)
# Batch 47: PATHFIND_CELL_SIZE_F divides as VC6 compiles x / 10.0f (a
# multiplication by 0.1f; the macro is upstream's own way to keep that in VC6)
# wherever the logic divides by it (Lib/VC6Expr.h's VC6ConstDivisor).
rts_shadow_patch(core_pathfinderinclude PathfindConstants.h 1 pathfind-cell-size-recip)
rts_shadow_dir(core_logicinclude "${PROJECT_SOURCE_DIR}/Core/GameEngine/Include/GameLogic" "${rts_shadow_root}/core/GameEngineInclude/GameLogic")
rts_shadow_patch(core_logicinclude AIPathfind.h 1 pathfinder-native-save-friend)
# Batch 50b: a water area without a point (Generals keeps one) has a first one.
rts_shadow_patch(core_logicinclude PolygonTrigger.h 1 polygontrigger-h-point)
rts_shadow_patch(core_logicinclude PolygonTrigger.h 1 polygontrigger-h-repeats)
rts_shadow_patch(core_logicinclude PolygonTrigger.h 1 polygontrigger-h-count)
list(APPEND rts_shadow_device_dir_map "${PROJECT_SOURCE_DIR}/Core/GameEngine/Include|${rts_shadow_root}/core/GameEngineInclude")
# SaveLoadFeedback.cpp (batch 48): a save whose file cannot be opened gets the
# error box with its path that a failed write gets (the message said "Error"
# only, and the score screen shows no messages).
rts_shadow_dir(core_guicallbacks "${PROJECT_SOURCE_DIR}/Core/GameEngine/Source/GameClient/GUI/GUICallbacks" "${rts_shadow_root}/core/GameEngineGUICallbacks")
rts_shadow_patch(core_guicallbacks SaveLoadFeedback.cpp 1 saveload-feedback-open)
# ParticleSys.cpp (batch 48): a save made while a finished particle system waits
# for its slave (any vehicle explosion whose flames outlast the smoke) left the
# master out but kept the slave that names it; no load of that save succeeded.
# Batch 48b: every system a saved one leads to by master or slave, so a chain
# of any length (retail data has pairs only).
rts_shadow_dir(core_clientsystem "${PROJECT_SOURCE_DIR}/Core/GameEngine/Source/GameClient/System" "${rts_shadow_root}/core/GameEngineClientSystem")
rts_shadow_patch(core_clientsystem ParticleSys.cpp 1 particlesys-save-waiting-master)
rts_shadow_dir(core_common "${PROJECT_SOURCE_DIR}/Core/GameEngine/Source/Common" "${rts_shadow_root}/core/GameEngineCommon")
rts_shadow_append(core_common RandomValue.cpp randomvalue)
# Batch 47: BezFwdIterator::start's forward differences as VC6 compiles them
# (projectile flight paths: Windows replays' CRCs): c*d + b*d2 first, and
# 6*a*d3 as (a*d3)*6, a*d3 evaluated once.
rts_shadow_dir(core_bezier "${PROJECT_SOURCE_DIR}/Core/GameEngine/Source/Common/Bezier" "${rts_shadow_root}/core/GameEngineCommonBezier")
rts_shadow_patch(core_bezier BezFwdIterator.cpp 1 bezfwd-start-vc6)
# getApproximateLength's four lengths (DumbProjectile's flight path segment
# count): Coord3D::length summed x last, as VC6 inlines it there.
rts_shadow_patch(core_bezier BezierSegment.cpp 1 bezier-approx-length-x-last)
# Bridge::getBridgeHeight's plane (the height on a bridge): its distance D
# summed x last, as VC6 inlines PlaneClass::Set there.
rts_shadow_dir(core_map "${PROJECT_SOURCE_DIR}/Core/GameEngine/Source/GameLogic/Map" "${rts_shadow_root}/core/GameEngineLogicMap")
rts_shadow_patch(core_map TerrainLogic.cpp 1 bridge-height-plane-x-last)
# makeAlignToNormalMatrix: the x axis's normalize summed z first, as VC6 inlines it
# (objects aligned to the terrain, such as a poison field left by a toxin shell).
rts_shadow_patch(core_map TerrainLogic.cpp 1 align-normal-x-zyx)
# Batch 46: Path::xfer writes an obsolete value it never sets: 4 bytes of the
# stack in every saved path (Windows' saves too; no load reads them). Zero, so
# two saves of one state are the same bytes (an ASan build's stack differed).
rts_shadow_dir(core_pathfinder "${PROJECT_SOURCE_DIR}/Core/GameEngine/Source/GameLogic/AI/Pathfinder" "${rts_shadow_root}/core/GameEngineLogicPathfinder")
rts_shadow_patch(core_pathfinder Path.cpp 1 path-obsolete-zero)
rts_shadow_patch(core_pathfinder Path.cpp 1 path-side-cpop)
rts_shadow_patch(core_pathfinder Path.cpp 2 path-far-step)
# Batch 46b: SkirmishGameInfo::xfer's load put back a slot's accepted flag only
# when set (GameSlot::setState accepts every slot but a player's: a challenge
# game's slots, saved not accepted, came back accepted).
rts_shadow_dir(core_gamenetwork "${PROJECT_SOURCE_DIR}/Core/GameEngine/Source/GameNetwork" "${rts_shadow_root}/core/GameEngineNetwork")
rts_shadow_patch(core_gamenetwork GameInfo.cpp 1 gameinfo-load-unaccepted)
# Batch 50: files a player may get from elsewhere, cut short or damaged: maps,
# their map.ini and map.str, MapCache.ini, replays, saves. The checks throw as
# the engine's own do; each bug is in the Windows build too.
rts_shadow_dir(core_compression "${PROJECT_SOURCE_DIR}/Core/Libraries/Source/Compression" "${rts_shadow_root}/core/Compression")
rts_shadow_dir(core_logicsystem "${PROJECT_SOURCE_DIR}/Core/GameEngine/Source/GameLogic/System" "${rts_shadow_root}/core/GameEngineLogicSystem")
# CompressionManager.cpp: the EAC decoders within the input's and output's
# bounds (Compression/NativeDecode.h).
rts_shadow_patch(core_compression CompressionManager.cpp 1 compression-decode-include)
rts_shadow_patch(core_compression CompressionManager.cpp 1 compression-decode-btree)
rts_shadow_patch(core_compression CompressionManager.cpp 1 compression-decode-huff)
rts_shadow_patch(core_compression CompressionManager.cpp 1 compression-decode-refpack)
# WorldHeightMapData.cpp: the sizes and indexes of the height map and its
# blend tiles; a map without them is refused, with its arrays freed.
rts_shadow_patch(core_common WorldHeightMapData.cpp 1 heightmap-include)
rts_shadow_patch(core_common WorldHeightMapData.cpp 1 heightmap-parse-checked)
rts_shadow_patch(core_common WorldHeightMapData.cpp 2 heightmap-size)
rts_shadow_patch(core_common WorldHeightMapData.cpp 2 heightmap-borders)
rts_shadow_patch(core_common WorldHeightMapData.cpp 2 heightmap-borders-size)
rts_shadow_patch(core_common WorldHeightMapData.cpp 1 heightmap-blend-start)
rts_shadow_patch(core_common WorldHeightMapData.cpp 1 heightmap-blend-arrays)
rts_shadow_patch(core_common WorldHeightMapData.cpp 1 heightmap-blend-counts)
rts_shadow_patch(core_common WorldHeightMapData.cpp 1 heightmap-texclass)
rts_shadow_patch(core_common WorldHeightMapData.cpp 1 heightmap-texclass-first)
rts_shadow_patch(core_common WorldHeightMapData.cpp 1 heightmap-edgeclasses)
rts_shadow_patch(core_common WorldHeightMapData.cpp 1 heightmap-edgeclass)
rts_shadow_patch(core_common WorldHeightMapData.cpp 1 heightmap-object-place)
# SidesList.cpp, PolygonTrigger.cpp: point counts, and what is read is deleted
# when the file ends in it (batch 50b: places may be any, as on Windows).
rts_shadow_patch(core_map SidesList.cpp 1 sideslist-build-place)
rts_shadow_patch(core_map SidesList.cpp 1 sideslist-build-add)
rts_shadow_patch(core_map PolygonTrigger.cpp 1 polygontrigger-v4-begin)
rts_shadow_patch(core_map PolygonTrigger.cpp 1 polygontrigger-v4-head)
rts_shadow_patch(core_map PolygonTrigger.cpp 1 polygontrigger-v4-points)
rts_shadow_patch(core_map PolygonTrigger.cpp 1 polygontrigger-points)
rts_shadow_patch(core_map PolygonTrigger.cpp 1 polygontrigger-link)
rts_shadow_patch(core_map PolygonTrigger.cpp 1 polygontrigger-delete)
rts_shadow_patch(core_map PolygonTrigger.cpp 1 polygontrigger-load-points)
rts_shadow_patch(core_map PolygonTrigger.cpp 1 polygontrigger-load-count)
rts_shadow_patch(core_map PolygonTrigger.cpp 1 polygontrigger-wrap-bounds)
rts_shadow_patch(core_map PolygonTrigger.cpp 1 polygontrigger-wrap-height)
rts_shadow_patch(core_map PolygonTrigger.cpp 1 polygontrigger-wrap-center)
rts_shadow_patch(core_map PolygonTrigger.cpp 1 polygontrigger-wrap-cross)
# Batch 51d: an area's last point repeated (an area of a Zero Hour map read past
# the end of its file by a retail compatible Generals) is kept once with its
# count, in memory and in the native block's side channel (polygontrigger-
# load-points); an edit makes the repeats points first; TerrainLogic.cpp's
# water height sets every point's height through setAllHeightsNative.
rts_shadow_patch(core_map PolygonTrigger.cpp 1 polygontrigger-add-repeats)
rts_shadow_patch(core_map PolygonTrigger.cpp 1 polygontrigger-set-repeats)
rts_shadow_patch(core_map PolygonTrigger.cpp 1 polygontrigger-insert-repeats)
rts_shadow_patch(core_map PolygonTrigger.cpp 1 polygontrigger-delete-repeats)
rts_shadow_append(core_map PolygonTrigger.cpp polygontrigger-repeats)
rts_shadow_patch(core_map TerrainLogic.cpp 1 terrainlogic-water-repeats)
# AIPathfind.cpp, DiscreteCircle.cpp, Line2D.cpp: cells of places far off the
# map, whose numbers overflow (Common/NativeWrapInt.h).
rts_shadow_dir(core_ai "${PROJECT_SOURCE_DIR}/Core/GameEngine/Source/GameLogic/AI" "${rts_shadow_root}/core/GameEngineLogicAI")
rts_shadow_patch(core_logicinclude AIPathfind.h 2 pathfindh-grid-x)
rts_shadow_patch(core_logicinclude AIPathfind.h 2 pathfindh-grid-y)
rts_shadow_patch(core_ai AIPathfind.cpp 1 pathfind-modify-bounds)
rts_shadow_patch(core_ai AIPathfind.cpp 1 pathfind-group-far)
rts_shadow_patch(core_ai AIPathfind.cpp 1 pathfind-classify-end)
rts_shadow_patch(core_ai AIPathfind.cpp 3 pathfind-loop-new)
rts_shadow_patch(core_ai AIPathfind.cpp 1 pathfind-loop-goal)
rts_shadow_patch(core_ai AIPathfind.cpp 3 pathfind-loop-cur)
rts_shadow_patch(core_ai AIPathfind.cpp 1 pathfind-loop-info)
rts_shadow_patch(core_ai AIPathfind.cpp 1 pathfind-loop-check)
rts_shadow_patch(core_ai AIPathfind.cpp 1 pathfind-loop-clear)
# PathfindZoneManager.cpp: more than 24000 zones are past the end of two arrays
# on the stack (a play area of 1550 x 1550 cells has that many).
rts_shadow_dir(core_aipathfinder "${PROJECT_SOURCE_DIR}/Core/GameEngine/Source/GameLogic/AI/Pathfinder" "${rts_shadow_root}/core/GameEngineLogicAIPathfinder")
rts_shadow_patch(core_aipathfinder PathfindZoneManager.cpp 1 zonemanager-equivalency)
rts_shadow_patch(core_aipathfinder PathfindZoneManager.cpp 1 zonemanager-collapse)
rts_shadow_patch(core_aipathfinder PathfindZoneManager.cpp 1 zonemanager-collapsed)
rts_shadow_patch(core_common DiscreteCircle.cpp 1 discretecircle-wrap)
rts_shadow_patch(core_gameclient Line2D.cpp 1 line2d-include)
rts_shadow_patch(core_gameclient Line2D.cpp 1 line2d-clip-wrap)
# W3DWater.cpp: a river's start may be any number (the original returns or
# takes the first point), and one of 2 or 3 points has nothing to draw.
rts_shadow_dir(core_w3dwater "${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/W3DDevice/GameClient/Water" "${rts_shadow_root}/core/device/W3DDevice/GameClient/Water")
rts_shadow_patch(core_w3dwater W3DWater.cpp 1 w3dwater-river-none)
rts_shadow_patch(core_w3dwater W3DWater.cpp 1 w3dwater-river-start)
# GameCommon.cpp: normalizeAngle never ended for a large angle.
rts_shadow_patch(gamememory GameCommon.cpp 1 normalizeangle-large)
# MapUtil.cpp: the map list without the maps that cannot be read, which
# ended the game at startup; a damaged MapCache.ini.
rts_shadow_patch(core_gameclient MapUtil.cpp 1 maputil-include)
rts_shadow_patch(core_gameclient MapUtil.cpp 1 maputil-borders)
rts_shadow_patch(core_gameclient MapUtil.cpp 1 maputil-size)
rts_shadow_patch(core_gameclient MapUtil.cpp 1 maputil-no-size)
rts_shadow_patch(core_gameclient MapUtil.cpp 1 maputil-no-size-found)
rts_shadow_patch(core_gameclient MapUtil.cpp 1 maputil-refused)
rts_shadow_patch(core_gameclient MapUtil.cpp 1 maputil-name-tag)
rts_shadow_patch(core_gameclient MapUtil.cpp 1 maputil-cache-load)
rts_shadow_append(core_gameclient MapUtil.cpp maputil-drop-others)
# INIMapCache.cpp: an entry's player count is an array's length.
rts_shadow_patch(ini INIMapCache.cpp 1 inimapcache-include)
rts_shadow_patch(ini INIMapCache.cpp 1 inimapcache-empty)
rts_shadow_patch(ini INIMapCache.cpp 1 inimapcache-checked)
# GameText.cpp: a map.str cut short inside a string never ended.
rts_shadow_patch(core_gameclient GameText.cpp 1 gametext-quote-end)
rts_shadow_patch(core_gameclient GameText.cpp 1 gametext-wave-end)
rts_shadow_patch(core_gameclient GameText.cpp 1 gametext-map-count)
rts_shadow_patch(core_gameclient GameText.cpp 1 gametext-map-label)
rts_shadow_patch(core_gameclient GameText.cpp 1 gametext-line-end)
rts_shadow_patch(core_gameclient GameText.cpp 2 gametext-line-end-parse)
rts_shadow_patch(core_gameclient GameText.cpp 1 gametext-text-end)
# WorldHeightMap.cpp: the time of day, an index (HeadlessTerrain.cpp's too).
rts_shadow_patch(w3dparticles WorldHeightMap.cpp 1 worldheightmap-timeofday)
# and the tiles that texture classes and cells name (batch 50b).
rts_shadow_patch(w3dparticles WorldHeightMap.cpp 2 worldheightmap-bitmap-tiles)
rts_shadow_patch(w3dparticles WorldHeightMap.cpp 1 worldheightmap-source-base)
rts_shadow_patch(w3dparticles WorldHeightMap.cpp 1 worldheightmap-edge-base)
rts_shadow_patch(w3dparticles WorldHeightMap.cpp 1 worldheightmap-edge-width)
rts_shadow_patch(w3dparticles WorldHeightMap.cpp 1 worldheightmap-uv-tile)
rts_shadow_patch(w3dparticles WorldHeightMap.cpp 1 worldheightmap-raw-tile)
rts_shadow_patch(core_common ReplaySimulation.cpp 1 replaysimulation-refused)
rts_shadow_patch(core_common ReplaySimulation.cpp 1 replaysimulation-refused-window)
# Xfer.cpp, Radar.cpp, Object.cpp, Team.cpp, Drawable.cpp,
# XferLoad.cpp, GameStateMap.cpp: what a damaged save (a Windows one, which
# has no checksum) gives.
rts_shadow_patch(gamememory Xfer.cpp 1 xfer-bool-byte)
rts_shadow_patch(gamememory Radar.cpp 1 radar-no-object)
rts_shadow_patch(gamememory Radar.cpp 1 radar-load-twice)
rts_shadow_patch(gamememory Radar.cpp 1 radar-include)
rts_shadow_patch(gamememory Radar.cpp 1 radar-cell)
rts_shadow_patch(gamememory Radar.cpp 1 radar-draw-place)
rts_shadow_patch(core_clientsystem ParticleSys.cpp 1 particlesys-load-control)
rts_shadow_patch(core_clientsystem ParticleSys.cpp 1 particlesys-load-links)
rts_shadow_dir(core_clientinclude "${PROJECT_SOURCE_DIR}/Core/GameEngine/Include/GameClient" "${rts_shadow_root}/core/GameEngineInclude/GameClient")
rts_shadow_patch(core_clientinclude ParticleSys.h 1 particlesys-h-control)
# GameLogicDispatch.cpp: a start left pending by a replay cut short.
rts_shadow_patch(core_logicsystem GameLogicDispatch.cpp 1 gamelogicdispatch-pending-start)
rts_shadow_patch(gamememory XferLoad.cpp 1 xferload-block-size)
# CaveSystem.cpp, CaveContain.cpp: a cave's index, up to which a vector
# grows.
rts_shadow_patch(core_logicsystem CaveSystem.cpp 1 cavesystem-switch)
foreach(game zh generals)
 if(game STREQUAL "zh")
  set(rts_shadow_datachunk zh_commonsystem)
 else()
  set(rts_shadow_datachunk generals_qp)
 endif()
 # DataChunk.cpp: no read past the file's or the chunk's end, the names and
 # sizes the file gives within it (NativeFileChecks.h).
 rts_shadow_patch(${rts_shadow_datachunk} DataChunk.cpp 1 datachunk-include)
 rts_shadow_patch(${rts_shadow_datachunk} DataChunk.cpp 1 datachunk-open-size)
 rts_shadow_patch(${rts_shadow_datachunk} DataChunk.cpp 1 datachunk-cached-read)
 rts_shadow_patch(${rts_shadow_datachunk} DataChunk.cpp 1 datachunk-toc)
 rts_shadow_patch(${rts_shadow_datachunk} DataChunk.cpp 1 datachunk-toc-name)
 rts_shadow_patch(${rts_shadow_datachunk} DataChunk.cpp 1 datachunk-header-size)
 rts_shadow_patch(${rts_shadow_datachunk} DataChunk.cpp 1 datachunk-data-left)
 rts_shadow_patch(${rts_shadow_datachunk} DataChunk.cpp 1 datachunk-read-real)
 rts_shadow_patch(${rts_shadow_datachunk} DataChunk.cpp 1 datachunk-read-int)
 rts_shadow_patch(${rts_shadow_datachunk} DataChunk.cpp 1 datachunk-read-byte)
 rts_shadow_patch(${rts_shadow_datachunk} DataChunk.cpp 1 datachunk-read-array)
 rts_shadow_patch(${rts_shadow_datachunk} DataChunk.cpp 3 datachunk-read-length)
 rts_shadow_patch(${rts_shadow_datachunk} DataChunk.cpp 1 datachunk-read-ascii)
 rts_shadow_patch(${rts_shadow_datachunk} DataChunk.cpp 1 datachunk-read-unicode)
 # Scripts.cpp: what a damaged script leaves is freed.
 rts_shadow_patch(${game}_scriptengine Scripts.cpp 1 scripts-include)
 rts_shadow_patch(${game}_scriptengine Scripts.cpp 1 scripts-parameter-hold)
 rts_shadow_patch(${game}_scriptengine Scripts.cpp 1 scripts-parameter-done)
 rts_shadow_patch(${game}_scriptengine Scripts.cpp 1 scripts-script-hold)
 rts_shadow_patch(${game}_scriptengine Scripts.cpp 1 scripts-script-done)
 rts_shadow_patch(${game}_scriptengine Scripts.cpp 1 scripts-lists-hold)
 rts_shadow_patch(${game}_scriptengine Scripts.cpp 1 scripts-lists-done)
 rts_shadow_patch(${game}_scriptengine Scripts.cpp 1 scripts-group-hold)
 rts_shadow_patch(${game}_scriptengine Scripts.cpp 1 scripts-group-done)
 rts_shadow_patch(${game}_scriptengine Scripts.cpp 1 scripts-condition-hold)
 rts_shadow_patch(${game}_scriptengine Scripts.cpp 1 scripts-condition-done)
 # ScriptEngine.cpp: a counter's or flag's index comes from the map file.
 rts_shadow_patch(${game}_scriptengine ScriptEngine.cpp 1 scriptengine-reset-track)
 # InGameUI.h, InGameUI.cpp: a text of a map's map.str is no format.
 rts_shadow_patch(${game}_clientinclude InGameUI.h 1 ingameui-h-message)
 rts_shadow_patch(${game}_ingameui InGameUI.cpp 1 ingameui-message-label)
 rts_shadow_patch(${game}_ingameui InGameUI.cpp 1 ingameui-message)
 rts_shadow_append(${game}_ingameui InGameUI.cpp ingameui-message)
 # GameLogic.cpp: a game whose map cannot be loaded goes back to the menu
 # with a message; ReplaySimulation.cpp counts it as an error.
 rts_shadow_patch(${game}_logicsystem GameLogic.cpp 1 gamelogic-refused-map)
 rts_shadow_patch(${game}_logicsystem GameLogic.cpp 1 gamelogic-missing-map)
 rts_shadow_patch(${game}_logicsystem GameLogic.cpp 1 gamelogic-load-no-team)
 rts_shadow_patch(${game}_logicsystem GameLogic.cpp 1 gamelogic-mapini-known)
 rts_shadow_patch(${game}_logicsystem GameLogic.cpp 1 gamelogic-mapini-objects)
 rts_shadow_patch(${game}_logicsystem GameLogic.cpp 1 gamelogic-load-frame)
 rts_shadow_append(${game}_logicsystem GameLogic.cpp gamelogic-refused)
 rts_shadow_append(${game}_logicsystem GameLogic.cpp gamelogic-mapini-objects)
 # Recorder.cpp: a replay's header and commands (NativeCommandCheck.h).
 rts_shadow_patch(${game}_common Recorder.cpp 1 recorder-read-ascii)
 rts_shadow_patch(${game}_common Recorder.cpp 1 recorder-header-bools)
 rts_shadow_patch(${game}_common Recorder.cpp 1 recorder-header-discons)
 rts_shadow_patch(${game}_common Recorder.cpp 1 recorder-header-interval)
 rts_shadow_patch(${game}_common Recorder.cpp 1 recorder-command)
 rts_shadow_patch(${game}_common Recorder.cpp 1 recorder-difficulty)
 rts_shadow_patch(${game}_common Recorder.cpp 1 recorder-include)
 rts_shadow_patch(${game}_common Recorder.cpp 1 recorder-read-int)
 rts_shadow_patch(${game}_common Recorder.cpp 1 recorder-read-real)
 rts_shadow_patch(${game}_common Recorder.cpp 1 recorder-read-bool)
 rts_shadow_patch(${game}_common Recorder.cpp 1 recorder-read-object)
 rts_shadow_patch(${game}_common Recorder.cpp 1 recorder-read-drawable)
 rts_shadow_patch(${game}_common Recorder.cpp 1 recorder-read-team)
 rts_shadow_patch(${game}_common Recorder.cpp 1 recorder-read-location)
 rts_shadow_patch(${game}_common Recorder.cpp 1 recorder-read-pixel)
 rts_shadow_patch(${game}_common Recorder.cpp 1 recorder-read-region)
 rts_shadow_patch(${game}_common Recorder.cpp 1 recorder-read-stamp)
 # GlobalData.cpp: a map.ini's GameData block made the next reset loop for
 # ever and freed the game's own weapon bonuses.
 rts_shadow_patch(${game}_common GlobalData.cpp 1 globaldata-reset-next)
 rts_shadow_patch(${game}_common GlobalData.cpp 1 globaldata-override-bonuses)
 # VictoryConditions.cpp: a solo game has no local slot to look up.
 rts_shadow_patch(${game}_scriptengine VictoryConditions.cpp 1 victory-no-local-slot)
 rts_shadow_patch(${game}_scriptengine VictoryConditions.cpp 1 victory-no-local-slot-defeat)
 # ScriptActions.cpp: script actions with arguments that lead nowhere.
 rts_shadow_patch(${game}_scriptengine ScriptActions.cpp 1 scriptactions-cinematic-font)
 rts_shadow_patch(${game}_scriptengine ScriptActions.cpp 1 scriptactions-cinematic-size)
 rts_shadow_patch(${game}_scriptengine ScriptActions.cpp 1 scriptactions-all-on-named)
 # Batch 50b: an object far off the map, or at no number at all, stays in the
 # game as on Windows. Object.cpp: one with an AI and no body.
 rts_shadow_patch(${game}_object Object.cpp 1 object-ai-no-body-room)
 rts_shadow_patch(${game}_object Object.cpp 1 object-ai-no-body)
 rts_shadow_append(${game}_object Object.cpp object-ai-no-body)
 rts_shadow_patch(${game}_object PartitionManager.cpp 2 partition-coi-count)
 rts_shadow_patch(${game}_object PartitionManager.cpp 1 partition-coi-cells)
 rts_shadow_patch(${game}_object PartitionManager.cpp 1 partition-circle-center)
 rts_shadow_patch(${game}_object PartitionManager.cpp 1 partition-circle-lines)
 rts_shadow_patch(${game}_object PartitionManager.cpp 1 partition-circle-dec)
 rts_shadow_patch(${game}_object PartitionManager.cpp 1 partition-circle-clip)
 rts_shadow_patch(${game}_object PartitionManager.cpp 1 partition-circle-cells)
 # What a refused map.ini or save had just made is freed (batch 49b).
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-template-hold)
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-template-new)
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-template-done)
 rts_shadow_patch(${game}_object PartitionManager.cpp 1 partition-load-sighting)
 rts_shadow_patch(${game}_object Object.cpp 1 object-trigger-place)
 rts_shadow_patch(${game}_object Object.cpp 2 object-off-map-nan)
 rts_shadow_patch(${game}_ai AIStates.cpp 1 aistates-cell-in)
 rts_shadow_patch(${game}_ai AIStates.cpp 1 aistates-cell)
 rts_shadow_patch(${game}_objectupdate DynamicShroudClearingRangeUpdate.cpp 1 dynamicshroud-include)
 rts_shadow_patch(${game}_objectupdate DynamicShroudClearingRangeUpdate.cpp 1 dynamicshroud-place)
 if(game STREQUAL "zh")
  rts_shadow_patch(${game}_object ObjectCreationList.cpp 1 ocl-cell)
  rts_shadow_patch(${game}_contain ParachuteContain.cpp 1 parachute-cell)
 endif()
 # SkirmishGameOptionsMenu.cpp: such a start position on the map's preview.
 rts_shadow_patch(${game}_guimenus SkirmishGameOptionsMenu.cpp 1 skirmishmenu-include)
 rts_shadow_patch(${game}_guimenus SkirmishGameOptionsMenu.cpp 1 skirmishmenu-preview-places)
 rts_shadow_patch(${game}_rts Team.cpp 1 team-load-no-owner)
 # What else a save names by an ID or a name and the load took as found, with
 # an assertion or none (batch 50b): such a save is refused.
 rts_shadow_patch(${game}_rts Energy.cpp 1 energy-include)
 rts_shadow_patch(${game}_rts Energy.cpp 1 energy-load-owner)
 rts_shadow_patch(${game}_rts Player.cpp 1 player-load-team)
 rts_shadow_patch(${game}_rts TunnelTracker.cpp 1 tunneltracker-load-twice)
 rts_shadow_patch(${game}_ai AIPlayer.cpp 1 aiplayer-load-team)
 rts_shadow_patch(${game}_ai AIPlayer.cpp 1 aiplayer-load-thing)
 rts_shadow_patch(${game}_ai AIDock.cpp 1 aidock-include)
 rts_shadow_patch(${game}_ai AIDock.cpp 1 aidock-load-goal)
 rts_shadow_patch(${game}_scriptengine ScriptEngine.cpp 1 seqscript-load-script)
 rts_shadow_patch(${game}_objectbehavior BridgeBehavior.cpp 1 bridgebehavior-include)
 rts_shadow_patch(${game}_objectbehavior BridgeBehavior.cpp 2 bridgebehavior-load-bridge)
 rts_shadow_patch(${game}_contain OpenContain.cpp 1 opencontain-load-twice)
 rts_shadow_patch(${game}_ingameui GameClient.cpp 1 gameclient-load-twice-set)
 rts_shadow_patch(${game}_ingameui GameClient.cpp 1 gameclient-load-twice)
 rts_shadow_patch(${game}_w3dghost W3DGhostObject.cpp 1 w3dghostobject-include)
 rts_shadow_patch(${game}_w3dghost W3DGhostObject.cpp 1 w3dghostobject-load-partition)
 rts_shadow_patch(${game}_ingameui Drawable.cpp 1 drawable-load-icon)
 rts_shadow_patch(${game}_savegame GameStateMap.cpp 1 gamestatemap-load-name)
 rts_shadow_patch(${game}_savegame GameStateMap.cpp 1 gamestatemap-load-mode)
 # Locomotor.cpp, AIUpdate.cpp: the game's units kept a map.ini's locomotors
 # after the map; Player.cpp: a player kept the teams of a damaged save.
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-map-sets-new)
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-map-sets-reset)
 rts_shadow_append(${game}_object Locomotor.cpp locomotor-map-sets)
 rts_shadow_patch(${game}_objectupdate AIUpdate.cpp 1 aiupdate-map-locomotors)
 rts_shadow_patch(${game}_rts Player.cpp 1 player-init-teams)
 rts_shadow_patch(${game}_contain CaveContain.cpp 1 cavecontain-index)
 rts_shadow_patch(${game}_contain CaveContain.cpp 1 cavecontain-load-index)
endforeach()
rts_shadow_patch(zh_scriptengine Scripts.cpp 1 scripts-condition-parms-none)
rts_shadow_patch(zh_scriptengine Scripts.cpp 1 scripts-action-parms-none)
rts_shadow_patch(zh_scriptengine Scripts.cpp 1 scripts-action-hold)
rts_shadow_patch(zh_scriptengine Scripts.cpp 1 scripts-action-done)
rts_shadow_patch(zh_scriptengine Scripts.cpp 1 scripts-condition-mismatch)
rts_shadow_patch(zh_scriptengine Scripts.cpp 1 scripts-action-mismatch)
rts_shadow_patch(zh_scriptengine ScriptEngine.cpp 9 scriptengine-counter-index)
rts_shadow_patch(zh_scriptengine ScriptEngine.cpp 2 scriptengine-flag-index)
rts_shadow_patch(zh_scriptengine ScriptEngine.cpp 1 scriptengine-load-counters)
rts_shadow_patch(zh_scriptengine ScriptEngine.cpp 1 scriptengine-load-flags)
rts_shadow_patch(zh_scriptengine ScriptEngine.cpp 1 scriptengine-load-attack)
rts_shadow_patch(zh_scriptengine ScriptActions.cpp 1 scriptactions-shake-no-waypoint)
# Generals' parameter counts and kind-of index; Zero Hour's are upstream's
# own checks since #3578 (scripts-*-parms-none: what they refuse is deleted).
rts_shadow_patch(generals_scriptengine Scripts.cpp 1 scripts-condition-parms)
rts_shadow_patch(generals_scriptengine Scripts.cpp 1 scripts-condition-ver2)
rts_shadow_patch(generals_scriptengine Scripts.cpp 1 scripts-kindof-index)
rts_shadow_patch(generals_scriptengine Scripts.cpp 2 scripts-action-parms-generals)
rts_shadow_patch(generals_scriptengine Scripts.cpp 2 scripts-action-hold-generals)
rts_shadow_patch(generals_scriptengine Scripts.cpp 1 scripts-action-done-generals)
rts_shadow_patch(generals_scriptengine Scripts.cpp 1 scripts-action-done-false-generals)
rts_shadow_patch(generals_scriptengine Scripts.cpp 1 scripts-generals-fit-action)
rts_shadow_patch(generals_scriptengine Scripts.cpp 1 scripts-generals-fit-false)
rts_shadow_patch(generals_scriptengine Scripts.cpp 1 scripts-generals-fit-condition)
rts_shadow_append(generals_scriptengine Scripts.cpp scripts-generals-fit)
rts_shadow_patch(generals_scriptengine ScriptEngine.cpp 9 scriptengine-counter-index)
rts_shadow_patch(generals_scriptengine ScriptEngine.cpp 2 scriptengine-flag-index)
rts_shadow_patch(generals_scriptengine ScriptEngine.cpp 1 scriptengine-load-counters)
rts_shadow_patch(generals_scriptengine ScriptEngine.cpp 1 scriptengine-load-flags)
rts_shadow_patch(generals_scriptengine ScriptEngine.cpp 1 scriptengine-load-attack)
# Batch 49, LAN games. A BSD socket bound to an address receives no broadcast
# (WinSock's does): UDP opens a second one for them when broadcasts are
# allowed. The local addresses are the network interfaces', not the host
# name's in /etc/hosts (GameNetwork/NativeSocket.h).
rts_shadow_patch(core_gamenetwork udp.cpp 1 udp-broadcast-include)
rts_shadow_patch(core_gamenetwork udp.cpp 1 udp-broadcast-open)
rts_shadow_patch(core_gamenetwork udp.cpp 1 udp-broadcast-close)
rts_shadow_patch(core_gamenetwork udp.cpp 1 udp-broadcast-read)
rts_shadow_patch(core_gamenetwork udp.cpp 1 udp-broadcast-allow)
rts_shadow_patch(core_gamenetwork udp.cpp 1 udp-address-gone)	# the local address taken away with the lobby open (batch 49b)
rts_shadow_patch(core_gamenetwork udp.cpp 1 udp-status-address)
rts_shadow_patch(core_gamenetwork udp.cpp 1 udp-read-truncated)	# a datagram longer than the buffer (batch 51b)
rts_shadow_patch(core_gamenetwork IPEnumeration.cpp 1 ipenumeration-include)
rts_shadow_patch(core_gamenetwork IPEnumeration.cpp 1 ipenumeration-interfaces)
rts_shadow_patch(core_gamenetwork IPEnumeration.cpp 1 ipenumeration-list)
# The map transfer: the host never saw a file arrive (it compared two
# spellings of one path) and never sent a user map's map.ini; a received file
# goes into a folder of the user's Maps and nowhere else (what a map holds is
# for the map's reader, batch 50); no received slot indexes out
# of an array, and two wrappers with the same command crash nothing
# (GameNetwork/NativeNetGuard.h).
rts_shadow_patch(core_gamenetwork LANAPI.cpp 1 lanapi-include)
rts_shadow_patch(core_gamenetwork LANAPI.cpp 1 lanapi-inbox-order)	# game settings of a join applied after newer ones (batch 49b: those received meanwhile, too); a lobby message's yes or no as 121, its chat type as 999
rts_shadow_patch(core_gamenetwork LANAPI.cpp 1 lanapi-inbox-taken)
rts_shadow_patch(core_gamenetwork LANAPI.cpp 1 lanapi-broadcast-failed)	# a lobby that hears nobody (batch 49b)
# Batch 52: a native client and a Windows build of the same game version join
# each other's games, with a warning in the lobby's chat; the rule (INI CRC as
# before; the executable's as before, or a known build of this version) and
# the marker in the join messages' unused tail: GameNetwork/NativeLANBuild.h.
rts_shadow_patch(core_gamenetwork LANAPI.cpp 1 lanapi-join-mark)
rts_shadow_patch(core_gamenetwork LANAPI.cpp 1 lanapi-join-kept)
rts_shadow_patch(core_gamenetwork LANAPI.cpp 1 lanapi-build-warnings)
rts_shadow_patch(core_gamenetwork LANAPI.cpp 1 lanapi-join-timeout)	# batch 52c: refused as every build, the mismatch is shown at the join's time limit (the last request's answer can still let it in)
rts_shadow_patch(core_gamenetwork LANAPIhandlers.cpp 1 lanapihandlers-include)
rts_shadow_patch(core_gamenetwork LANAPIhandlers.cpp 1 lanapihandlers-join-crcs)
rts_shadow_patch(core_gamenetwork LANAPIhandlers.cpp 1 lanapihandlers-join-admitted)	# batch 52b: what the game is told, by slot, at the admission
rts_shadow_patch(core_gamenetwork LANAPIhandlers.cpp 1 lanapihandlers-join-reply)
rts_shadow_patch(core_gamenetwork LANAPIhandlers.cpp 1 lanapihandlers-joined)
rts_shadow_patch(core_gamenetwork LANAPIhandlers.cpp 1 lanapihandlers-join-answered)	# batch 53b: a late accept of a join given up is not the next join's answer
rts_shadow_patch(core_gamenetwork LANAPIhandlers.cpp 1 lanapihandlers-join-retry)
# Batch 52b: every lobby message zeroed before it is filled. The originals send
# what the stack held in the bytes their fields leave (strings past their end,
# the union past its member): addresses of the process, broadcast
# (docs/upstream-bugs.md). The copies in comments are patched too (harmless).
rts_shadow_patch(core_gamenetwork LANAPI.cpp 17 lanapi-zero-msg)
rts_shadow_patch(core_gamenetwork LANAPI.cpp 2 lanapi-zero-reply)
rts_shadow_patch(core_gamenetwork LANAPIhandlers.cpp 4 lanapi-zero-reply)
rts_shadow_patch(core_gamenetwork ConnectionManager.cpp 1 connectionmanager-include)
rts_shadow_patch(core_gamenetwork ConnectionManager.cpp 1 connectionmanager-usable)
rts_shadow_patch(core_gamenetwork ConnectionManager.cpp 1 connectionmanager-receive-folder)
rts_shadow_patch(core_gamenetwork ConnectionManager.cpp 1 connectionmanager-progress-path)
rts_shadow_patch(core_gamenetwork NetCommandWrapperList.cpp 1 netcommandwrapperlist-repeated)
rts_shadow_patch(core_gamenetwork GameInfo.cpp 1 gameinfo-map-ini-mask)
# Batch 49b: the rest of the logic's float expressions that VC6 computes in
# another order than the text, or from an unrounded fsin, fcos or fpatan (the
# reviews of batches 49 and 50b; each read off the VC6 objects of both games).
# NAME-zyx: the squares (or products) of a length, a normalize or a distance
# with x added last; -y-last: with y; -rows: each row of an inlined
# Transform_Vector by its own order; -recip: a division by a constant as a
# multiplication. Most came from a sweep of every length() and normalize() of
# the logic against the objects: VC6 decides the order site by site (its
# out-of-line copies sum in the text's order), so each site has its own patch.
rts_shadow_patch(core_ai AIPathfind.cpp 2 pathfind-footprint-steps)
rts_shadow_patch(core_ai AIPathfind.cpp 2 pathfind-footprint-steps-y)
rts_shadow_patch(core_ai AIPathfind.cpp 2 pathfind-footprint-num-steps-x)
rts_shadow_patch(core_ai AIPathfind.cpp 2 pathfind-footprint-num-steps-y)
rts_shadow_patch(core_pathfinder PathfindLayer.cpp 1 pathfindlayer-wall-x)
rts_shadow_patch(core_pathfinder PathfindLayer.cpp 1 pathfindlayer-bridge-dir-zyx)
rts_shadow_patch(core_map TerrainLogic.cpp 1 terrainlogic-map-recip)
rts_shadow_patch(core_map TerrainLogic.cpp 1 terrainlogic-height-recip)
rts_shadow_patch(core_map TerrainLogic.cpp 3 bridge-end-vector-zyx)
rts_shadow_patch(core_map TerrainLogic.cpp 1 bridge-entry-vector-zyx)
rts_shadow_patch(core_map TerrainLogic.cpp 1 bridge-attack-delta-zyx)
rts_shadow_patch(core_map TerrainLogic.cpp 1 bridge-attack-width-zyx)
rts_shadow_patch(core_map TerrainLogic.cpp 1 flatten-sin-unrounded)
rts_shadow_patch(core_map TerrainLogic.cpp 1 water-grid-corner-rows)
foreach(game zh generals)
 rts_shadow_patch(${game}_objectupdate NeutronMissileUpdate.cpp 1 neutron-truedir-zyx)
 rts_shadow_patch(${game}_objectupdate NeutronMissileUpdate.cpp 1 neutron-launch-rotate)
 rts_shadow_patch(${game}_objectupdate NeutronMissileUpdate.cpp 1 neutron-turn-dot)
 rts_shadow_patch(${game}_objectupdate NeutronMissileUpdate.cpp 1 neutron-turn-limit)
 rts_shadow_patch(${game}_objectupdate NeutronMissileUpdate.cpp 1 neutron-turn-axis)
 rts_shadow_patch(${game}_objectupdate NeutronMissileUpdate.cpp 1 neutron-intermediate-speed)
 rts_shadow_patch(${game}_objectupdate NeutronMissileUpdate.cpp 1 neutron-noturn-dist-zyx)
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-wheels-rel-angle)
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-climb-rel-angle)
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-wheels-turn-amount)
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-thrust-near-zyx)
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-fix-kill-velocity-order)
 rts_shadow_patch(${game}_commonsystem BuildAssistant.cpp 1 buildassistant-my-exit-cos)
 rts_shadow_patch(${game}_commonsystem BuildAssistant.cpp 1 buildassistant-his-exit-cos)
 rts_shadow_patch(${game}_commonsystem BuildAssistant.cpp 1 buildassistant-move-cos)
 rts_shadow_patch(${game}_commonsystem Geometry.cpp 1 geometry-bounding-sphere-sum)
 rts_shadow_patch(${game}_aiupdate RailroadGuideAIUpdate.cpp 1 railroad-align-x-zyx)
 rts_shadow_patch(${game}_objectbehavior BridgeBehavior.cpp 1 bridge-scaffold-angle)
 rts_shadow_patch(${game}_objectbehavior BridgeBehavior.cpp 1 bridge-scaffold-buildup-zyx)
 rts_shadow_patch(${game}_objectbehavior BridgeBehavior.cpp 1 bridge-scaffold-riseto-zyx)
 rts_shadow_patch(${game}_objectbehavior BridgeBehavior.cpp 1 bridge-scaffold-tiles-zyx)
 rts_shadow_patch(${game}_objectbehavior BridgeBehavior.cpp 1 bridge-scaffold-vectors-zyx)
 rts_shadow_patch(${game}_objectbehavior BridgeScaffoldBehavior.cpp 1 scaffold-move-dir-zyx)
 rts_shadow_patch(${game}_objectbehavior BridgeScaffoldBehavior.cpp 1 scaffold-total-dist-zyx)
 rts_shadow_patch(${game}_objectbehavior BridgeScaffoldBehavior.cpp 1 scaffold-our-dist-zyx)
 rts_shadow_patch(${game}_aiupdate ChinookAIUpdate.cpp 1 chinook-dist-zyx)
 rts_shadow_patch(${game}_aiupdate JetAIUpdate.cpp 1 jet-heli-dist-zyx)
 rts_shadow_patch(${game}_contain GarrisonContain.cpp 1 garrison-point-dist-zyx)
 rts_shadow_patch(${game}_objectbehavior MinefieldBehavior.cpp 1 minefield-immune-dist-y-last)
 rts_shadow_patch(${game}_object PartitionManager.cpp 1 partition-reject-behind-zyx)
 rts_shadow_patch(${game}_object PartitionManager.cpp 1 partition-reject-behind-dot)
 rts_shadow_patch(${game}_aiupdate MissileAIUpdate.cpp 1 missile-miss-dist-yzx)
 rts_shadow_patch(${game}_aiupdate RailedTransportAIUpdate.cpp 2 railedtransport-waypoint-zyx)
 rts_shadow_patch(${game}_dockupdate RailedTransportDockUpdate.cpp 2 raileddock-pull-dist-zyx)
 rts_shadow_patch(${game}_dockupdate RailedTransportDockUpdate.cpp 2 raileddock-pull-dir-zyx)
 rts_shadow_patch(${game}_aiupdate SupplyTruckAIUpdate.cpp 1 supplytruck-scan-zyx)
 rts_shadow_patch(${game}_aiupdate WorkerAIUpdate.cpp 1 worker-scan-zyx)
 rts_shadow_patch(${game}_objectupdate MobMemberSlavedUpdate.cpp 1 mobmember-origin-zyx)
 rts_shadow_patch(${game}_objectupdate MobMemberSlavedUpdate.cpp 1 mobmember-goal-y-last)
 rts_shadow_patch(${game}_objectupdate SlavedUpdate.cpp 2 slaved-stay-near-zyx)
 rts_shadow_patch(${game}_objectupdate StealthUpdate.cpp 1 stealth-vision-zyx)
 rts_shadow_patch(${game}_objectupdate TensileFormationUpdate.cpp 1 tensile-link-dist-zyx)
 rts_shadow_patch(${game}_objectupdate TensileFormationUpdate.cpp 1 tensile-tensor-zyx)
 rts_shadow_patch(${game}_objectupdate TensileFormationUpdate.cpp 1 tensile-tensor-sum-zyx)
 rts_shadow_patch(${game}_objectupdate TensileFormationUpdate.cpp 1 tensile-inertia-zyx)
 rts_shadow_patch(${game}_object Weapon.cpp 1 weapon-approach-dist-zyx)
 rts_shadow_patch(${game}_object Weapon.cpp 1 weapon-approach-turnaround)
 rts_shadow_patch(${game}_object Weapon.cpp 2 weapon-approach-offset)
 rts_shadow_patch(${game}_objectupdate AIUpdate.cpp 1 aiupdate-quickpath-zyx)
 rts_shadow_patch(${game}_aiupdate JetAIUpdate.cpp 1 jet-taxi-orient)
 rts_shadow_patch(${game}_object ObjectCreationList.cpp 1 ocl-payload-formation-ccw)
 rts_shadow_patch(${game}_object ObjectCreationList.cpp 1 ocl-payload-formation-cw)
 rts_shadow_patch(${game}_objectupdate ParticleUplinkCannonUpdate.cpp 1 uplink-swath-sin)
 rts_shadow_patch(${game}_objectupdate ParticleUplinkCannonUpdate.cpp 1 uplink-target-dist-zyx)
 rts_shadow_patch(${game}_objectupdate ParticleUplinkCannonUpdate.cpp 1 uplink-target-rotate)
 rts_shadow_patch(${game}_objectupdate PhysicsUpdate.cpp 1 physics-angles-unrounded)
 rts_shadow_patch(${game}_productionexit DefaultProductionExitUpdate.cpp 1 productionexit-create-rows)
 rts_shadow_patch(${game}_productionexit DefaultProductionExitUpdate.cpp 1 productionexit-position-rows)
 rts_shadow_patch(${game}_productionexit DefaultProductionExitUpdate.cpp 1 productionexit-rally-rows)
 rts_shadow_patch(${game}_productionexit QueueProductionExitUpdate.cpp 1 productionexit-create-rows)
 rts_shadow_patch(${game}_productionexit QueueProductionExitUpdate.cpp 1 productionexit-position-rows)
 rts_shadow_patch(${game}_productionexit QueueProductionExitUpdate.cpp 1 productionexit-rally-rows)
 rts_shadow_patch(${game}_productionexit SupplyCenterProductionExitUpdate.cpp 1 productionexit-create-rows)
 rts_shadow_patch(${game}_productionexit SupplyCenterProductionExitUpdate.cpp 1 productionexit-position-rows)
 rts_shadow_patch(${game}_productionexit SupplyCenterProductionExitUpdate.cpp 1 productionexit-rally-rows)
 rts_shadow_patch(${game}_productionexit SupplyCenterProductionExitUpdate.cpp 1 productionexit-supply-rally-rows)
 # Amounts and limits whose constant divisor VC6 multiplies by (healing, repair,
 # drains, shares): found from the health words of the Windows replays.
 rts_shadow_patch(${game}_objectbody ActiveBody.cpp 1 activebody-initial-recip)
 rts_shadow_patch(${game}_contain TransportContain.cpp 1 transport-regen-recip)
 rts_shadow_patch(${game}_contain MobNexusContain.cpp 1 mobnexus-regen-recip)
 rts_shadow_patch(${game}_objectbehavior PropagandaTowerBehavior.cpp 1 propaganda-heal-recip)
 rts_shadow_patch(${game}_objectbehavior RebuildHoleBehavior.cpp 1 rebuildhole-heal-recip)
 rts_shadow_patch(${game}_objectbehavior MinefieldBehavior.cpp 1 minefield-drain-recip)
 rts_shadow_patch(${game}_objectbehavior OverchargeBehavior.cpp 1 overcharge-drain-recip)
 rts_shadow_patch(${game}_objectupdate SlavedUpdate.cpp 1 slaved-repair-recip)
 rts_shadow_patch(${game}_objectupdate HelicopterSlowDeathUpdate.cpp 1 helicopterdeath-spin-up-recip)
 rts_shadow_patch(${game}_objectupdate HelicopterSlowDeathUpdate.cpp 1 helicopterdeath-spin-down-recip)
 rts_shadow_patch(${game}_objectbehavior ParkingPlaceBehavior.cpp 1 parking-heal-order)
 rts_shadow_patch(${game}_objectupdate BaseRenerateUpdate.cpp 1 baseregen-heal-recip)
 rts_shadow_patch(${game}_objectupdate FireOCLAfterWeaponCooldownUpdate.cpp 1 fireocl-lifetime-order)
 rts_shadow_patch(${game}_objectupdate ParticleUplinkCannonUpdate.cpp 1 uplink-drive-speed-recip)
 rts_shadow_patch(${game}_scriptengine ScriptConditions.cpp 1 scripts-power-percent-recip)
 rts_shadow_patch(${game}_scriptengine ScriptActions.cpp 1 scripts-partial-button-recip)
 rts_shadow_patch(${game}_ai AIStates.cpp 1 aistates-pursue-speed-recip)
 rts_shadow_patch(${game}_ai AISkirmishPlayer.cpp 1 aiskirmish-grid-x-third)
 rts_shadow_patch(${game}_ai AISkirmishPlayer.cpp 1 aiskirmish-grid-x-two-thirds)
 rts_shadow_patch(${game}_ai AISkirmishPlayer.cpp 1 aiskirmish-grid-y-third)
 rts_shadow_patch(${game}_ai AISkirmishPlayer.cpp 1 aiskirmish-grid-y-two-thirds)
 rts_shadow_patch(${game}_ai AIPlayer.cpp 2 aiplayer-superweapon-step-recip)
 if(game STREQUAL "zh")
  rts_shadow_patch(${game}_objectbehavior FlightDeckBehavior.cpp 1 flightdeck-heal-order)
  rts_shadow_patch(${game}_ai TurretAI.cpp 1 turret-pitch-zyx)
  rts_shadow_patch(${game}_objectbehavior FlightDeckBehavior.cpp 1 flightdeck-runway-zyx)
  rts_shadow_patch(${game}_objectbehavior ParkingPlaceBehavior.cpp 1 parking-runway-zyx)
  rts_shadow_patch(${game}_object Object.cpp 1 object-shockwave-lift-zyx)
  rts_shadow_patch(${game}_objectupdate EMPUpdate.cpp 1 emp-intended-dist-zyx)
  rts_shadow_patch(${game}_objectupdate SpectreGunshipDeploymentUpdate.cpp 1 spectre-deploy-dist-zyx)
  rts_shadow_patch(${game}_objectupdate SpectreGunshipUpdate.cpp 1 spectre-constraint-zyx)
  rts_shadow_patch(${game}_objectupdate SpectreGunshipUpdate.cpp 1 spectre-gattling-dist-zyx)
  rts_shadow_patch(${game}_objectupdate SpectreGunshipUpdate.cpp 1 spectre-gattling-dir-zyx)
  rts_shadow_patch(${game}_objectupdate AIUpdate.cpp 1 aiupdate-attackpath-y-last)
  rts_shadow_patch(${game}_aiupdate DeliverPayloadAIUpdate.cpp 1 deliverpayload-offmap-dot)
  rts_shadow_patch(${game}_scriptengine ScriptActions.cpp 2 boobytrap-place-rows)
 else()
  rts_shadow_patch(${game}_ai TurretAI.cpp 1 turret-pitch-zyx-generals)
  rts_shadow_patch(${game}_object Weapon.cpp 1 weapon-fire-dist-yzx)
 endif()
endforeach()
# Compares that meet a NaN in play (batch 51b). VC6 compares on the x87 and
# tests C0 or C3 of the status word alone (fnstsw ax; test ah,1 / 0x40 / 0x41,
# never C2), so an unordered compare reads as "less" and "equal" at once: an
# "a > b" compiled as "b < a" is TRUE for a NaN, where IEEE (and native code)
# says false. Each patch writes the comparison so that native code takes
# VC6's branch for a NaN too, and is the same for every other value
# (Tests/Native/tools/vc6_x87_audit.py --kinds nan lists such compares;
# docs/handoff.md, batch 51b, says which meet a NaN and why the rest cannot).
# The tracked-vehicle, wheeled, legged, climbing, other and hovering
# locomotors' force clamp: m_brakingFactor is 0/0 when a braking unit stands
# on its goal (slowDownDist = onPathDistToGoal = 0), so the braking force is
# NaN; VC6 clamps it to the force needed, native let the NaN through to the
# physics, which drops it (Zero Hour 00-03-45, Generals 15-00-59). And the
# lift's brake distance, of the same form. Batch 51c: the tracked and wheeled
# locomotors' braking, whose slowDownDist is 0/0 when a unit with Braking 0
# (none in the retail INIs; a mod's) stands still: VC6 starts the braking
# (treads), takes the floor of the distance (wheels), ends the braking at a
# distance and brakes by half near it; and every locomotor's "speedDelta !=
# 0" (C3: a NaN delta applies no force in VC6).
# testRotatedPointsAgainstRect's "point inside the rectangle": a sphere whose
# centre is just within its radius below or above a box or cylinder is cut
# to a circle of radius sqrt(r*r - d*d), and r*r - d*d can round below 0 (in
# both builds: the game runs the x87 at 24 bits, GameLogic.cpp _PC_24), so
# the radius is NaN. VC6 then counts the box's corners as inside the NaN
# circle and the two collide; native code said outside (Zero Hour 05-01-50,
# Generals CW_050307).
foreach(game zh generals)
 rts_shadow_patch(${game}_object Locomotor.cpp 6 locomotor-force-clamp-nan)
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-lift-brake-nan)
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-brake-start-nan)
 rts_shadow_patch(${game}_object Locomotor.cpp 2 locomotor-brake-stop-nan)
 rts_shadow_patch(${game}_object Locomotor.cpp 2 locomotor-brake-half-nan)
 rts_shadow_patch(${game}_object Locomotor.cpp 1 locomotor-wheels-slowdown-floor-nan)
 rts_shadow_patch(${game}_object Locomotor.cpp 5 locomotor-speed-delta-nan)
 rts_shadow_patch(${game}_object PartitionManager.cpp 1 partition-rect-points-nan)
endforeach()

# Include directories that reach a shadowed directory by a path: the shadow
# root before them ("WWLib/mempool.h" through WWVegas).
set(rts_shadow_dir_map "${rts_wwvegas}|${rts_shadow_root}/core")
list(APPEND rts_shadow_dir_map ${rts_shadow_device_dir_map})

# Writes TEXT to PATH unless PATH holds it already (no rebuild otherwise).
function(rts_shadow_write path text)
 if(EXISTS "${path}")
  file(READ "${path}" old)
  if(old STREQUAL text)
   return()
  endif()
 endif()
 file(WRITE "${path}" "${text}")
endfunction()

function(rts_shadow_count text needle out)
 set(n 0)
 string(LENGTH "${needle}" len)
 while(TRUE)
  string(FIND "${text}" "${needle}" at)
  if(at EQUAL -1)
   break()
  endif()
  math(EXPR n "${n} + 1")
  math(EXPR at "${at} + ${len}")
  string(SUBSTRING "${text}" ${at} -1 text)
 endwhile()
 set(${out} ${n} PARENT_SCOPE)
endfunction()

set(rts_shadow_source_map)
set(rts_shadow_list "")
foreach(id ${rts_shadow_ids})
 set(src "${rts_shadow_${id}_src}")
 set(dst "${rts_shadow_${id}_dst}")
 file(GLOB names RELATIVE "${src}" "${src}/*")
 set(files)
 foreach(name ${names})
  if(NOT IS_DIRECTORY "${src}/${name}" AND name MATCHES "\\.(h|hpp|inl|cpp|c)$")
   list(APPEND files "${name}")
   # Any change in the directory can change the closure: configure again.
   set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${src}/${name}")
  endif()
 endforeach()
 # Each file's quoted includes.
 foreach(f ${files})
  file(STRINGS "${src}/${f}" lines REGEX "^[ \t]*#[ \t]*include[ \t]*\"[^\"]+\"")
  set(rts_inc_${f})
  foreach(line IN LISTS lines)
   if(line MATCHES "^[ \t]*#[ \t]*include[ \t]*\"([^\"]+)\"")
    list(APPEND rts_inc_${f} "${CMAKE_MATCH_1}")
   endif()
  endforeach()
 endforeach()
 # The closure: the patched files, and every file including one by bare name.
 set(closure ${rts_shadow_${id}_seeds})
 list(REMOVE_DUPLICATES closure)
 set(changed TRUE)
 while(changed)
  set(changed FALSE)
  foreach(f ${files})
   if(NOT f IN_LIST closure)
    foreach(q ${rts_inc_${f}})
     if(q IN_LIST closure)
      list(APPEND closure "${f}")
      set(changed TRUE)
      break()
     endif()
    endforeach()
   endif()
  endforeach()
 endwhile()
 set(headers FALSE)
 foreach(f ${closure})
  if(NOT EXISTS "${src}/${f}")
   message(FATAL_ERROR "NativeShadow: ${src}/${f} does not exist")
  endif()
  file(READ "${src}/${f}" text)
  foreach(p ${rts_shadow_${id}_${f}_patches})
   string(REGEX MATCH "^([0-9]+):(.*)$" ignored "${p}")
   set(count ${CMAKE_MATCH_1})
   set(patch ${CMAKE_MATCH_2})
   file(READ "${rts_shadow_patches}/${patch}.old" old)
   file(READ "${rts_shadow_patches}/${patch}.new" new)
   set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${rts_shadow_patches}/${patch}.old" "${rts_shadow_patches}/${patch}.new")
   rts_shadow_count("${text}" "${old}" found)
   if(NOT found EQUAL count)
    message(FATAL_ERROR "NativeShadow: patches/${patch}.old occurs ${found} time(s) in ${src}/${f}, "
     "not ${count}: the engine file changed; look at the patch again (Core/Libraries/Source/NativeShadow)")
   endif()
   string(REPLACE "${old}" "${new}" text "${text}")
  endforeach()
  foreach(a ${rts_shadow_${id}_${f}_appends})
   file(READ "${rts_shadow_patches}/${a}.append" more)
   set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${rts_shadow_patches}/${a}.append")
   string(APPEND text "${more}")
  endforeach()
  # Includes of the directory's other files: the originals, by absolute path
  # (or a subfolder's file's shadow, when an earlier shadow directory made one:
  # GameLogic/AIPathfind.h's "Pathfinder/PathfindCell.h").
  foreach(q ${rts_inc_${f}})
   if(NOT q IN_LIST closure AND EXISTS "${src}/${q}" AND NOT IS_DIRECTORY "${src}/${q}")
    string(REPLACE "." "\\." pattern "${q}")
    set(to "${src}/${q}")
    if(DEFINED "rts_shadow_of_${to}")
     set(to "${rts_shadow_of_${to}}")
    endif()
    string(REGEX REPLACE "(#[ \t]*include[ \t]*)\"${pattern}\"" "\\1\"${to}\"" text "${text}")
   endif()
  endforeach()
  rts_shadow_write("${dst}/${f}" "${text}")
  set("rts_shadow_of_${src}/${f}" "${dst}/${f}")
  string(APPEND rts_shadow_list "${src}/${f}|${dst}/${f}|")
  if(rts_shadow_${id}_${f}_patches OR rts_shadow_${id}_${f}_appends)
   string(APPEND rts_shadow_list "patched\n")
  else()
   string(APPEND rts_shadow_list "copied\n")
  endif()
  if(f MATCHES "\\.(cpp|c)$")
   list(APPEND rts_shadow_source_map "${src}/${f}|${dst}/${f}")
  else()
   set(headers TRUE)
  endif()
 endforeach()
 # Bare names of the directory's shadowed headers: the shadow directory before it.
 if(headers)
  list(APPEND rts_shadow_dir_map "${src}|${dst}")
 endif()
 list(JOIN closure " " shown)
 message(STATUS "NativeShadow: ${id}: ${shown}")
endforeach()
# ORIGINAL|SHADOW|patched or copied, a line each: native_shadow_sources reads it.
rts_shadow_write("${rts_shadow_root}/shadows.txt" "${rts_shadow_list}")
# A unit that included an original keeps it in Ninja's dependency log, and a
# shadow that newly appears before it on the include path is no change Ninja
# sees: a definition naming the set of shadows changes every command line
# when the set changes, so everything is compiled again. (A patch's text
# changing changes the shadow file itself, which the dependency log has.)
string(SHA256 rts_shadow_set "${rts_shadow_list}")
string(SUBSTRING "${rts_shadow_set}" 0 16 rts_shadow_set)
add_compile_definitions(RTS_NATIVE_SHADOWS=0x${rts_shadow_set})
set_property(GLOBAL PROPERTY RTS_NATIVE_SHADOW_DIR_MAP "${rts_shadow_dir_map}")
set_property(GLOBAL PROPERTY RTS_NATIVE_SHADOW_SOURCE_MAP "${rts_shadow_source_map}")

function(rts_shadow_all_targets dir out)
 get_property(targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
 get_property(subdirs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
 foreach(sub ${subdirs})
  rts_shadow_all_targets("${sub}" more)
  list(APPEND targets ${more})
 endforeach()
 set(${out} ${targets} PARENT_SCOPE)
endfunction()

# Every target: shadow include directories before the originals, shadow
# sources instead of the originals.
function(rts_shadow_attach)
 get_property(dir_map GLOBAL PROPERTY RTS_NATIVE_SHADOW_DIR_MAP)
 get_property(source_map GLOBAL PROPERTY RTS_NATIVE_SHADOW_SOURCE_MAP)
 rts_shadow_all_targets("${PROJECT_SOURCE_DIR}" targets)
 foreach(target ${targets})
  get_target_property(type ${target} TYPE)
  get_target_property(base ${target} SOURCE_DIR)
  set(properties INTERFACE_INCLUDE_DIRECTORIES INTERFACE_SOURCES)
  if(NOT type STREQUAL "INTERFACE_LIBRARY")
   list(APPEND properties INCLUDE_DIRECTORIES SOURCES)
  endif()
  foreach(property ${properties})
   get_target_property(values ${target} ${property})
   if(NOT values)
    continue()
   endif()
   set(result)
   set(touched FALSE)
   foreach(value ${values})
    set(path "${value}")
    if(NOT value MATCHES "^\\$<" AND NOT IS_ABSOLUTE "${value}")
     set(path "${base}/${value}")
    endif()
    if(NOT value MATCHES "^\\$<")
     cmake_path(NORMAL_PATH path)
     string(REGEX REPLACE "/$" "" path "${path}")
    endif()
    if(property MATCHES "INCLUDE_DIRECTORIES")
     foreach(entry ${dir_map})
      string(REPLACE "|" ";" pair "${entry}")
      list(GET pair 0 original)
      list(GET pair 1 shadow)
      if(path STREQUAL original AND NOT shadow IN_LIST result)
       list(APPEND result "${shadow}")
       set(touched TRUE)
      endif()
     endforeach()
     list(APPEND result "${value}")
    else()
     set(replaced "${value}")
     foreach(entry ${source_map})
      string(REPLACE "|" ";" pair "${entry}")
      list(GET pair 0 original)
      list(GET pair 1 shadow)
      if(path STREQUAL original)
       set(replaced "${shadow}")
       set(touched TRUE)
      endif()
     endforeach()
     list(APPEND result "${replaced}")
    endif()
   endforeach()
   if(touched)
    set_property(TARGET ${target} PROPERTY ${property} "${result}")
   endif()
  endforeach()
 endforeach()
endfunction()
cmake_language(DEFER DIRECTORY "${PROJECT_SOURCE_DIR}" CALL rts_shadow_attach)
