# LAN test between a Mac and a Linux machine (plan, not run yet)

Written in batch 53 (docs/handoff.md). Two native clients on two real
machines: macOS arm64 against Linux x86-64. Nothing here has been run over a
real network. Nobody has seen native clients play over anything but network
namespaces of one Linux machine (batch 49).

What it should show: the lobby's broadcasts cross between Darwin and Linux,
the two builds let each other in, a match stays in sync although one uses
Apple's libm on arm64 and the other glibc on x86-64, and a map goes from one
to the other.

## Before

- **The same commit** on both machines (`git rev-parse HEAD`), and the same
  game data (Zero Hour 1.04 / Generals 1.08; the INI CRC must be equal, or
  the host refuses the join).
- Both on one network segment (same subnet, no guest Wi-Fi with client
  isolation), VPNs off: the lobby broadcasts to 255.255.255.255, which
  follows the machine's default route.
- **Ports:** UDP 8086 (lobby) and UDP 8088 (the match; map transfers too).
- **Linux firewall:** let UDP 8086 and 8088 in from the local network, for
  the test only. (`sudo ufw status` or `sudo firewall-cmd --list-all` shows
  whether there is one; needs the owner.)
- **Mac firewall:** System Settings > Network > Firewall. If on, macOS asks
  whether `generalszh-native` may accept incoming connections: Allow.
- **Mac, local network privacy** (macOS 15): start the client from
  Terminal.app or over SSH, not from an agent's or another app's shell: such
  an app needs its own permission, and without it the broadcasts fail or
  vanish without a message.

## The addresses

    ipconfig getifaddr en0          # Mac: Wi-Fi; another enN for a dock's Ethernet
    ip -4 -br addr show scope global    # Linux

    ping -c 3 OTHER_ADDRESS         # from each machine

Below: MAC_IP and LINUX_IP.

## Build

Mac (Homebrew: cmake ninja pkgconf sdl3 openal-soft mpg123 ffmpeg):

    cmake --preset macos-arm64-release
    cmake --build build/macos-arm64-release --target native_client_zh native_client_generals native_headless_engine native_headless_engine_generals -j8

Linux:

    cmake --preset linux-amd64-play
    cmake --build build/linux-amd64-play --target native_client_zh native_client_generals native_headless_engine native_headless_engine_generals -j8

## Start

A new scratch directory per run (Options.ini, replays and maps land there);
the installs are only read. The sandboxes of both launchers leave the network
open. `-nologo` skips the intro.

Mac (Terminal.app, in the checkout; the default installs are ~/Games'):

    sh Tests/Native/tools/native_client.sh --audio openal --scratch "$PWD/build/lan-zh" build/macos-arm64-release -- -nologo -xres 1280 -yres 960

Linux (in the checkout; the default installs are Steam's, else `--install DIR`):

    sh Tests/Native/tools/native_client.sh --audio openal --scratch "$PWD/build/lan-zh" build/linux-amd64-play -- -nologo -xres 1280 -yres 960

Generals: `--generals` as the first option and `build/lan-gen` as the scratch
directory. Quit through the menu (or `kill` the client's own PID, never by
name).

On each, once: Options > the LAN address list ("IP"): choose MAC_IP /
LINUX_IP, accept. (Without a choice the lowest address is used, which may be
a VPN's or a bridge's.) Then Multiplayer > Network, a name of at most 12
characters.

## Steps

1. **Lobby.** Both in the LAN lobby: each sees the other's name within
   seconds. Send a chat line each way.
2. **Join, Mac hosts.** Mac: Create Game. Linux: the game shows in the list;
   join. Expected: the setup screen on both and, about two seconds later, a
   system line that the other "is running a different build (Linux)"
   ("(macOS)" when Linux hosts); "the game may go out of sync". Any refusal
   is a failure: note its words.
3. **Match.** A two-player map both have, both accept, start; build, fight a
   little, at least 10 minutes. Failures to note: "sync error"/mismatch
   screens, a disconnect screen, one side slower than the other.
4. **Leave** the match by the menu on one side; the other wins.
5. **Linux hosts**, steps 2 to 4 again.
6. **Map transfer.** Put a user map in the host's
   `SCRATCH/home/data/.../Maps/NAME/NAME.map` (the folder beside
   `Options.ini`), host it, let the other join and start: it is sent before
   the load (compressed with RefPack; this is what the byte order bug of
   batch 53 would have broken). Once with each side as host.
7. The same for Generals.

If a lobby stays empty: Direct Connect (LAN lobby) with the other's address
tells a broadcast problem from a blocked port. Watch the ports (needs
root; the owner's to run):

    sudo tcpdump -ni en0 'udp port 8086 or udp port 8088'      # Mac
    sudo tcpdump -ni any 'udp port 8086 or udp port 8088'      # Linux

Broadcasts leaving but not arriving: the access point or a firewall. Arriving
but the lobby empty: `openBroadcastReceiver` in NativeSocket.cpp (on macOS:
`IP_BOUND_IF` and a socket on the wildcard address, only ever run on
loopback).

## After: the replays

Each machine records the match: the newest `.rep` in
`SCRATCH/home/data/.../Replays`. It holds both players' CRCs. Copy both
(rename them), and play each on **both** machines without a window:

    mkdir -p build/lan-check
    build/macos-arm64-release/Tests/Native/native_headless_engine --data INSTALL --root build/lan-check --replay FILE.rep     # native_headless_engine_generals for Generals

On Linux the same from its tree. All four must pass their CRC checks: a
mismatch in the live game that no replay shows is a network fault, one that
the Mac's and the Linux machine's playback show differently is a
floating-point one.

Keep for the record: both commits, both replays, the clients' output, and the
time and words of anything unexpected.
