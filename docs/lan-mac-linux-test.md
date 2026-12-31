# LAN test between a Mac and a Linux machine

Written in batch 53 (docs/handoff.md) as a plan, run on 2026-12-31: "The run"
below has what was done and seen; the plan after it is for a run by hand. Two
native clients on two real machines: macOS arm64 against Linux x86-64.

## The run (2026-12-31)

An M3 Pro Mac (macOS 15.8, 192.168.60.10 on en14, a ping of 0.4 ms) and an x86-64 Linux
machine (192.168.60.123), both with the engine of 98a0ad0ac (batch 53c's tip
at that time) at -O2, on one home network. No person played: each machine ran
one client in a hidden window without sound (`native_w3d_engine`, the W3D
client with the test driver), clicked through the game's own menus by
`Tests/Native/lan_real.py`, started on each side with nothing but its own
address. The two scripts know of each other only what the game shows (names,
chat lines, the game list, the slots).

    python3 -I Tests/Native/lan_real.py zh ENGINE SCRATCH linux|macos OWN_ADDRESS lobby,match-macos,match-linux,map-macos,map-linux

**Result: ten matches, all in sync.** "Compared" is the number of logic frames
both machines computed live; the CRC of every one was equal, 104,008 in all.

| Match | Host | Map | Compared | End |
|---|---|---|---|---|
| ZH, two players | Mac | Tournament Desert | 18,151 | Linux leaves by the menu, the Mac wins |
| ZH, two players | Linux | Winter Wolf | 18,048 | the Mac leaves, Linux wins |
| ZH, a computer ally each | Mac | Tournament Tundra | 16,054 | the Mac's player destroyed at 13,489; Linux plays on to 18,017 |
| ZH, a computer ally each | Linux | Lone Eagle | 18,123 | the Mac leaves at 10 minutes; Linux down to one building |
| ZH, the host's user map | Mac | sent | 1,633 | Linux leaves |
| ZH, the host's user map | Linux | sent | 1,617 | the Mac leaves |
| Generals, a computer ally each | Mac | Tournament Tundra | 14,901 | the Mac's player destroyed at 12,888; Linux plays on to 18,009 |
| Generals, a computer ally each | Linux | Lone Eagle | 12,226 | both players destroyed (9,434 and 11,078) |
| Generals, the host's user map | Mac | sent | 1,634 | Linux leaves |
| Generals, the host's user map | Linux | sent | 1,621 | the Mac leaves |

18,000 frames are 10 minutes. The first two matches have building only: the
scripted players spend all their money on sites they never finish and destroy
nothing. The four with computer allies (medium) have the fighting.

- **Lobby:** each saw the other in at most 11 seconds, mostly under one; chat
  with accents and Cyrillic arrived whole both ways, in the lobby and in the
  match.
- **The Mac's broadcasts arrive addressed to 255.255.255.255** (read from the
  packet's header, `lan_real.py listen`): macOS did not rewrite them to the
  network's own broadcast address, so Linux's receiver hears them.
- **The warning** is the host's line to everybody in the game and names the
  guest on both screens: "LinuxBox is running a different build (Linux); the
  game may go out of sync." when the Mac hosts, "MacBook ... (macOS) ..." when
  Linux does. No refusal.
- **The host's next game** (step 5): the guest left, the host closed its game
  and opened another at once, the guest was in that one (Linux hosting).
- **Map transfer:** the map (1 MB), its preview, `map.ini`, `map.str` and
  `readme.txt` arrived byte for byte, each way, in both games.
- **Recordings:** all 20 (each match from each side), played without a window
  on Linux and again on the Mac, have both machines' live CRCs at every frame
  played.
- **macOS blocked nothing.** The client was started from T3 Code, for which
  macOS had a local network decision stored already; another program may be
  asked for it (nobody was at the screen to see a dialog). Both firewalls were
  off. Both machines have a VPN (Tailscale) whose address is the lowest: the
  LAN address had to be chosen (`IPAddress` in Options.ini, as the Options
  menu writes it).
- **Slow stretches:** the first two matches fell to 8 to 25 frames a second for
  minutes. Not the port's network: the Linux machine was drawing in software
  with a load of up to 86 on 32 cores from other work, and the Mac had cores
  to spare. The match waits for the slower machine, as the original does; no
  disconnect screen came, nothing went out of sync.
- **A match the host leaves goes on** for the others (both "Linux plays on").

Not shown: a person's mouse and keyboard, sound, a visible window, Wi-Fi, a
lossy link, more than two machines, a Windows player, Direct Connect (not
needed: the broadcasts crossed).

The recordings and each side's CRC lists: branch `t3/lan-game-mac-recordings`
of the fork, `lan-recordings/`. `lan_real.py compare` and `replays` check them.

# The plan, for a run by hand

What it should show: the lobby's broadcasts cross between Darwin and Linux,
the two builds let each other in, a match stays in sync between arm64 and
x86-64 (the simulation's sin, cos, tan, atan2 and the like are the port's own
on both, not the system's, since batch 53b), and a map goes from one to the
other.

## Before

- **The same commit** on both machines (`git rev-parse HEAD`), batch 53b or
  later, and the same game data (Zero Hour 1.04 / Generals 1.08; the INI CRC must be equal, or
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
   system line that the guest "is running a different build (Linux)"
   ("(macOS)" when Linux hosts); "the game may go out of sync". Any refusal
   is a failure: note its words.
3. **Match.** A two-player map both have, both accept, start; build, fight a
   little, at least 10 minutes. Failures to note: "sync error"/mismatch
   screens, a disconnect screen, one side slower than the other.
4. **Leave** the match by the menu on one side; the other wins. Then, on
   **both** machines and before the next match, save the recording ("The
   replays" below): the next match overwrites it.
5. **Linux hosts**, steps 2 to 4 again (and save both recordings again).
   Between two matches once: the guest leaves the setup screen, the host closes
   its game and creates another at once, the guest joins that one. It enters the
   new game (a late answer about the old one is ignored; batch 53c).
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
but the lobby empty: `openBroadcastReceiver` and `nextArrival` in
NativeSocket.cpp. On macOS that is a socket on the wildcard address held to
its interface by `IP_BOUND_IF`, which drops what came over another interface
or was not a broadcast (`IP_RECVIF`, `IP_RECVDSTADDR`): only ever run on one
Mac's loopback, and on two networks through Linux's `IP_PKTINFO`
(`native_broadcast_receiver`). The lobby's "socket error" also means that no interface
has the chosen address any more (batch 53c).

Look at the destination of the Mac's packets in tcpdump: BSD kernels may send
to the network's own broadcast address (192.168.1.255) where the game asked
for 255.255.255.255. The Mac's receiver takes both, as WinSock does; Linux's
takes 255.255.255.255 only and would not hear the Mac then. On macOS 15.8 they
arrived at 255.255.255.255 ("The run").

## The replays

Each machine records each match in `SCRATCH/home/data/.../Replays`, always
under the same name (`00000000.rep`): the next match overwrites it. So after
**each** match, on **each** machine, before starting another:

    mkdir -p "$PWD/build/lan-reps"
    find "$PWD/build/lan-zh" -name 00000000.rep        # shows the one to copy
    cp THAT_FILE "$PWD/build/lan-reps/match1-mac.rep"  # match1-linux.rep on Linux; match2-... next

Then copy the files to the other machine too (scp), so that each has both
recordings of every match, and play **each recording on both** machines
without a window. The replay runs in a scratch directory and reads the
install only; every path must be absolute:

    sh Tests/Native/retail.sh zh "$PWD/build/macos-arm64-release/Tests/Native/native_headless_engine" "$PWD/build/lan-check" replay-file "$PWD/build/lan-reps/match1-mac.rep"
    echo "exit $?"

On Linux the same with `build/linux-amd64-play`. Generals: `generals` instead
of `zh`, and `native_headless_engine_generals`. The installs are Steam's
on Linux and `~/Games`' on the Mac; others: `RTS_RETAIL_ZH_DIR` and
`RTS_RETAIL_GENERALS_DIR`. Exit 77 means skipped (no install found, or no
bubblewrap on Linux), not passed.

A match on a map that is not part of the game (step 6) needs the map: give the
folder that holds the map's folder as the last arguments, `--maps
"$PWD/build/lan-zh/home/data/.../Maps"` (the one with `NAME/NAME.map` in it).

What the results say. A recording holds the checksums that arrived during the
match, but playback compares its own simulation with **one player's only**: the
recording's local player, the one on whose machine it was made (Recorder.cpp,
handleCRCMessage). It does so at the checkpoints the match had, one every 100
logic frames (about 3 seconds), and says so only for the first that differs.
What lies after the last checkpoint is not compared at all.
- `match1-mac.rep` passing on a machine: that machine's playback had the
  checksums the Mac computed live, at every checkpoint. It says nothing about
  the Linux player's live ones; `match1-linux.rep` does, in the same way.
- The recording of whoever left by the menu ends with exit 1 and "played N of M
  frames ... no CRC mismatch": its header counts the frames the client ran on
  after leaving, playback ends with the last command. That is a pass here.
- All four pass: at every checkpoint both machines had the same
  checksums live, and both playbacks have them too. Hence play both recordings
  on both machines: one recording, or each only where it was made, shows less.
- One fails: that playback parted from the live simulation of the machine the
  recording is from, at the frame it names or in the 100 frames before it.
  Which of the two is off, and why (floating point, a race, an uninitialised
  value, a damaged file), it does not say. A recording that fails on the
  machine it was made on points at something that is not repeatable there, or
  at the live match; one that fails on the other machine only, at a difference
  between the two. Note the frame of the first mismatch from each.
- A disconnect or a "sync error" in the live match while all four pass points
  at the network layer.

Keep for the record: both commits, all recordings, the clients' output, and
the time and words of anything unexpected.
