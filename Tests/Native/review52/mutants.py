"""mutants.py NAME...|list : scratch engines with one change each (slink.py), run through lan_test's builds scenario.
A mutant is (file key, old text, new text); the files are NativeLANBuild.cpp and the generated shadows."""
import os, subprocess, sys
W = '/home/shorty/.t3/worktrees/GeneralsGameCode/t3-81dcb0e9-5da98558cf23f6dc'
TREE = W + '/build/f52-rel'
SRC = {'nlb': W + '/Core/GameEngine/Source/GameNetwork/NativeLANBuild.cpp',
       'lan': TREE + '/native_shadow/core/GameEngineNetwork/LANAPI.cpp',
       'han': TREE + '/native_shadow/core/GameEngineNetwork/LANAPIhandlers.cpp'}
OBJ = {'nlb': '__/__/__/Core/GameEngine/Source/GameNetwork/NativeLANBuild.cpp.o',
       'lan': '__/__/__/native_shadow/core/GameEngineNetwork/LANAPI.cpp.o',
       'han': '__/__/__/native_shadow/core/GameEngineNetwork/LANAPIhandlers.cpp.o'}
GAMES = {'zh': ('native_w3d_engine', 'GeneralsMD/Code/GameEngine/CMakeFiles/z_gameengine.dir/'),
         'generals': ('native_w3d_engine_generals', 'Generals/Code/GameEngine/CMakeFiles/g_gameengine.dir/')}
M = {
 # ---- the host's rule
 'ini-off':      ('nlb', 'if (msg->GameToJoin.iniCRC != TheGlobalData->m_iniCRC)', 'if (false)'),
 'same-off':     ('nlb', 'if (exe == TheGlobalData->m_exeCRC)\n\t\treturn TRUE;', 'if (false)\n\t\treturn TRUE;'),
 'marker-unread':('nlb', '\tMarker marker;\n\tif (readMarker(msg, marker))\n\t{\n\t\t// Another native', '\tMarker marker;\n\tif (false && readMarker(msg, marker))\n\t{\n\t\t// Another native'),
 'marker-any':   ('nlb', 'if (marker.windowsCRC != nativeLANWindowsExeCRC(NATIVE_LAN_WINDOWS_CD))\n\t\t{', 'if (false)\n\t\t{'),
 'unknown-in':   ('nlb', '\tif (build < 0)\n\t{\n\t\tDEBUG_LOG(("nativeLANJoinAccepted - refused: an unknown', '\tif (build < 0)\n\t\treturn TRUE;\n\tif (build < 0)\n\t{\n\t\tDEBUG_LOG(("nativeLANJoinAccepted - refused: an unknown'),
 'win-nowarn':   ('nlb', '\twarnLater(senderIP, build);\n\treturn TRUE;', '\treturn TRUE;'),
 'nat-nowarn':   ('nlb', '\t\twarnLater(senderIP, NATIVE_BUILD + marker.platform);\n', ''),
 'only-cd':      ('nlb', 'for (Int build = 0; build < NATIVE_LAN_WINDOWS_COUNT; ++build)\n\t{\n\t\tif (exe != 0', 'for (Int build = 0; build < 1; ++build)\n\t{\n\t\tif (exe != 0'),
 'exe-zero':     ('nlb', 'if (exe != 0 && exe == nativeLANWindowsExeCRC(build))', 'if (exe == nativeLANWindowsExeCRC(build))'),
 # ---- the CRC values
 'swap-steam-ea-zh':  ('nlb', '{ 0x3b6fb2cfu, 0xf6a4221bu, 0xc4181eb9u }', '{ 0x3b6fb2cfu, 0xc4181eb9u, 0xf6a4221bu }'),
 'swap-steam-ea-gen': ('nlb', '{ 0x93d1eab4u, 0x8d6e4dd7u, 0xb07fbd50u }', '{ 0x93d1eab4u, 0xb07fbd50u, 0x8d6e4dd7u }'),
 'steam-wrong-zh':    ('nlb', '{ 0x3b6fb2cfu, 0xf6a4221bu, 0xc4181eb9u }', '{ 0x3b6fb2cfu, 0x11111111u, 0x22222222u }'),
 'steam-wrong-gen':   ('nlb', '{ 0x93d1eab4u, 0x8d6e4dd7u, 0xb07fbd50u }', '{ 0x93d1eab4u, 0x11111111u, 0x22222222u }'),
 'cd-wrong-zh':       ('nlb', '{ 0x3b6fb2cfu, 0xf6a4221bu', '{ 0x3b6fb2ceu, 0xf6a4221bu'),
 'cd-wrong-gen':      ('nlb', '{ 0x93d1eab4u, 0x8d6e4dd7u', '{ 0x93d1eab5u, 0x8d6e4dd7u'),
 'version-zh':        ('nlb', 'const UnsignedInt WINDOWS_VERSION = 1 << 16 | 4;', 'const UnsignedInt WINDOWS_VERSION = 1 << 16 | 5;'),
 'version-gen':       ('nlb', 'const UnsignedInt WINDOWS_VERSION = 1 << 16 | 7;', 'const UnsignedInt WINDOWS_VERSION = 1 << 16 | 8;'),
 'no-skirmish-scb':   ('nlb', '\t\t\tcrc = addFileCRC(crc, "Data\\\\Scripts\\\\SkirmishScripts.scb");\n', ''),
 'no-multi-scb':      ('nlb', '\t\t\tcrc = addFileCRC(crc, "Data\\\\Scripts\\\\MultiplayerScripts.scb");\n', ''),
 'scb-order':         ('nlb', '\t\t\tcrc = addFileCRC(crc, "Data\\\\Scripts\\\\SkirmishScripts.scb");\n\t\t\tcrc = addFileCRC(crc, "Data\\\\Scripts\\\\MultiplayerScripts.scb");\n',
                              '\t\t\tcrc = addFileCRC(crc, "Data\\\\Scripts\\\\MultiplayerScripts.scb");\n\t\t\tcrc = addFileCRC(crc, "Data\\\\Scripts\\\\SkirmishScripts.scb");\n'),
 # ---- the marker
 'check-off':    ('nlb', ' || getWord(at + 16) != addCRC(0, at, 16))', ')'),
 'magic-off':    ('nlb', 'if (memcmp(at, MARKER_MAGIC, sizeof(MARKER_MAGIC)) != 0 || at[6]', 'if (at[6]'),
 'version-off':  ('nlb', ' || at[6] != MARKER_VERSION', ''),
 'marker-at':    ('nlb', 'offsetof(LANMessage, GameInfo.options) + 360;', 'offsetof(LANMessage, GameInfo.options) + 356;'),
 'mark-own-exe': ('nlb', 'putWord(at + 8, nativeLANWindowsExeCRC(NATIVE_LAN_WINDOWS_CD));', 'putWord(at + 8, TheGlobalData->m_exeCRC);'),
 'mark-platform':('nlb', 'at[7] = OUR_PLATFORM;', 'at[7] = PLATFORM_MACOS;'),
 'request-unmarked': ('lan', 'msg.GameToJoin.iniCRC = TheGlobalData->m_iniCRC; nativeLANMark(&msg);', 'msg.GameToJoin.iniCRC = TheGlobalData->m_iniCRC;'),
 'reply-unmarked':   ('han', 'nativeLANMark(&reply); sendMessage(&reply, responseIP);', 'sendMessage(&reply, responseIP);'),
 'retry-unmarked':   ('nlb', '\tnativeLANMark(&s_request);\n', ''),
 # ---- the guest's retry
 'retry-off':        ('han', 'if (m_pendingAction == ACT_JOIN && nativeLANJoinRetry(msg, senderIP))', 'if (false && nativeLANJoinRetry(msg, senderIP))'),
 'retry-from-steam': ('nlb', '\ts_nextWindowsBuild = 0;\n}', '\ts_nextWindowsBuild = 1;\n}'),
 'retry-endless':    ('nlb', '\tif (s_nextWindowsBuild >= NATIVE_LAN_WINDOWS_COUNT)\n\t{\n\t\ts_requested = FALSE;\n\t\treturn FALSE;\n\t}\n', ''),
 'retry-any-reason': ('nlb', 'deny->GameNotJoined.reason != LANAPIInterface::RET_CRC_MISMATCH\n\t\t|| ', ''),
 'retry-any-sender': ('nlb', '\t\t|| senderIP != s_request.GameToJoin.gameIP || readMarker(deny, marker))', '\t\t|| readMarker(deny, marker))'),
 'retry-native-too': ('nlb', '\t\t|| senderIP != s_request.GameToJoin.gameIP || readMarker(deny, marker))', '\t\t|| senderIP != s_request.GameToJoin.gameIP)'),
 'retry-no-expiry':  ('han', ' m_expiration = timeGetTime() + m_actionTimeout; } else if (m_pendingAction == ACT_JOIN)', ' } else if (m_pendingAction == ACT_JOIN)'),
 'retry-same-crc':   ('nlb', '\ts_request.GameToJoin.exeCRC = nativeLANWindowsExeCRC(build);\n', ''),
 'request-not-kept': ('lan', 'm_pendingAction = ACT_JOIN; nativeLANJoinRequested(&msg, ip);', 'm_pendingAction = ACT_JOIN;'),
 # ---- the guest's own line, the warnings
 'joined-silent':    ('han', 'OnGameJoin(RET_OK, m_currentGame); nativeLANJoined(msg, m_localIP);', 'OnGameJoin(RET_OK, m_currentGame);'),
 'joined-always':    ('nlb', '\tif (readMarker(accept, marker))\n\t\treturn;', '\tif (false && readMarker(accept, marker))\n\t\treturn;'),
 'delay-0':          ('nlb', 'const UnsignedInt WARNING_DELAY_MS = 2000;', 'const UnsignedInt WARNING_DELAY_MS = 0;'),
 'delay-20s':        ('nlb', 'const UnsignedInt WARNING_DELAY_MS = 2000;', 'const UnsignedInt WARNING_DELAY_MS = 20000;'),
 'update-off':       ('lan', '\tnativeLANBuildUpdate(this); // Time out old actions', '\t// Time out old actions'),
 'no-progress-drop': ('nlb', 'if (game == nullptr || game->isGameInProgress())', 'if (game == nullptr)'),
 'not-human':        ('nlb', 'if (game->getLANSlot(slot)->isHuman() && game->getIP(slot) == warning.ip)', 'if (game->getIP(slot) == warning.ip)'),
 'warn-local-only':  ('nlb', '\t\t\t\tlan->RequestChat(text, LANAPIInterface::LANCHAT_SYSTEM);', '\t\t\t\tlan->OnChat(lan->GetMyName(), 0, text, LANAPIInterface::LANCHAT_SYSTEM);'),
 'warn-normal-chat': ('nlb', '\t\t\t\tlan->RequestChat(text, LANAPIInterface::LANCHAT_SYSTEM);', '\t\t\t\tlan->RequestChat(text, LANAPIInterface::LANCHAT_NORMAL);'),
 'names-swapped':    ('nlb', 'L"Windows, Steam"', 'L"Windows, EA app."'),
 'zh-no-check':      ('han', '#if 1 // native shadow (batch 52)', '#if !RTS_ZEROHOUR // native shadow (batch 52)'),
}
def build(name, game):
    key, old, new = M[name]
    s = open(SRC[key]).read()
    assert s.count(old) == 1, (name, s.count(old))
    out = W + '/build/f52-runs/mut/%s-%s' % (name, game)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    src = out + '.cpp'
    open(src, 'w').write(s.replace(old, new))
    target, objdir = GAMES[game]
    r = subprocess.run([sys.executable, '-I', W + '/build/f52-runs/scripts/slink.py', TREE, target, out, objdir + OBJ[key] + '=' + src], capture_output=True, text=True)
    if r.returncode != 0:
        print(name, game, 'BUILD FAILED', (r.stdout + r.stderr)[-600:])
        return None
    return out
if __name__ == '__main__':
    if sys.argv[1] == 'list':
        print(' '.join(M)); sys.exit(0)
    game = sys.argv[1]
    for name in sys.argv[2:]:
        print(name, game, build(name, game), flush=True)
