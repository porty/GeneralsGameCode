# Packaging and publishing to Artifact Keeper

Scripts that build installable packages of the game executables for each
platform and upload them to an Artifact Keeper server. The game data is never
packaged: every package runs over a retail install the user already has.

| Platform | Script | Package | Repository (default key) |
|---|---|---|---|
| Windows | `package-windows.sh` | Chocolatey `.nupkg` + `.zip` | NuGet (`nugetstuff`), generic (`miscstuff`) |
| Debian / Ubuntu | `package-deb.sh` | `.deb` per release, built in that release's container | Debian (`debstuff`) |
| Arch Linux | `package-arch.sh` | `.pkg.tar.zst` | pacman, or a static pacman repo in generic (`miscstuff`) |
| macOS | none yet | none | none (the macOS presets build only the foundation tests) |

Version: `0.1.<commits on HEAD>` for every format (`PKG_VERSION` overrides);
the commit is written into each package's description. The scripts refuse a
checkout whose tracked files differ from HEAD (`PKG_ALLOW_DIRTY=1` overrides).
Output goes to `build/packages/` (`PKG_OUT`).

## Build

```sh
scripts/packaging/package-arch.sh                       # Arch host: makepkg
scripts/packaging/package-deb.sh                        # docker: debian:trixie ubuntu:26.04
scripts/packaging/package-deb.sh debian:trixie          # ... or the images named
scripts/packaging/package-windows.sh --vc6              # VC6 under Wine in docker (scripts/docker-build.sh)
scripts/packaging/package-windows.sh --from-dir DIR     # generalszh.exe / generalsv.exe from a CI artifact
scripts/packaging/package-windows.sh --from-zip generals-weekly-*.zip generalszh-weekly-*.zip
```

`build-linux.sh` is the shared Linux step: it configures the
`linux-amd64-play` preset (FFmpeg movies required), builds
`native_client_zh` and `native_client_generals`, and stages
`/usr/lib/generalsgamecode/` (stripped clients), `/usr/bin/` launchers and
desktop entries. In the Debian containers SDL3 3.4 (`SDL3_TAG`, default
`release-3.4.18`) is built and bundled next to the clients when the release's
own SDL3 is older; the clients find it through `RUNPATH=$ORIGIN`.

Windows: the distributable builds are VC6 / MSVC ones: `--vc6` builds both
games here with the release compiler (VC6 under Wine, `scripts/docker-build.sh`;
the first run builds its image), or take CI's (`reusable-build-toolchain.yml`
artifacts).
`--mingw` cross-builds here, but that build imports `d3dx8d.dll`, which
Windows does not ship, so use it only to test the packaging.

## Publish

```sh
export ARTIFACT_KEEPER_TOKEN_FILE=/path/to/key     # or ARTIFACT_KEEPER_TOKEN
scripts/packaging/publish.sh --dry-run             # what would be uploaded
scripts/packaging/publish.sh                       # windows debian arch
scripts/packaging/publish.sh arch                  # one platform
```

Repository keys: `AK_NUGET_REPO`, `AK_DEB_REPO`, `AK_GENERIC_REPO`,
`AK_ARCH_REPO` (server: `ARTIFACT_KEEPER_URL`). Uploaded artifacts are
immutable, so a version already published is refused. Commit to get a new one.
The static Arch databases (`arch*/x86_64/*.{db,files}*`) are the exception:
they are replaced on every publish. On Artifact Keeper 1.12.3 that needs
`versioning_enabled` on the generic repository (set on `miscstuff`): without
it a path, even deleted, can never be written again. A rerun skips files
already uploaded with the same content.

Arch: the server has a native pacman format (`/pacman/<repo>/`, databases
built by the server) that the web UI does not offer yet. An admin can create
one through the API, then `AK_ARCH_REPO=<key> publish.sh arch` uses it:

```sh
curl -X POST -H "Authorization: Bearer $ADMIN_KEY" -H 'Content-Type: application/json' \
  https://artifactkeeper.7x.io/api/v1/repositories \
  -d '{"key":"archstuff","name":"Arch stuff","format":"pacman","repo_type":"local","is_public":true}'
```

## Install (users)

Windows (Chocolatey). The package copies `generalszh.exe` / `generalsv.exe` into
the installs found in the registry or Steam's default library, and adds Start
menu shortcuts:

```powershell
choco source add -n=generalsgamecode -s="https://artifactkeeper.7x.io/nuget/nugetstuff/v3/index.json"
choco install generalsgamecode --source=generalsgamecode
choco install generalsgamecode --source=generalsgamecode --params "'/ZHDir:D:\Games\Zero Hour /GeneralsDir:D:\Games\Generals'"
```

Debian / Ubuntu (`<codename>`: `trixie`, `resolute`, ...). The repository is
signed with Artifact Keeper's key:

```sh
sudo apt install ca-certificates curl gpg
curl -fsSL https://artifactkeeper.7x.io/debian/debstuff/gpg-key.asc |
  sudo gpg --dearmor -o /usr/share/keyrings/generalsgamecode.gpg
echo "deb [signed-by=/usr/share/keyrings/generalsgamecode.gpg] https://artifactkeeper.7x.io/debian/debstuff <codename> <codename>" |
  sudo tee /etc/apt/sources.list.d/generalsgamecode.list
sudo apt update && sudo apt install generalsgamecode
```

Arch (static repository in the generic repo):

```ini
[generalsgamecode]
SigLevel = Optional TrustAll
Server = https://artifactkeeper.7x.io/api/v1/repositories/miscstuff/download/arch/$arch
```

Then `generalszh-native` / `generals-native`. The first run needs
`--install "/path/to/the/game"` unless the game is in Steam's default library.

The Arch repository (static, in the generic repo) is not signed, hence
`SigLevel = Optional TrustAll`. The Debian repository is signed by the server.

## Game data (private server only)

`package-gamedata.sh` packages your own retail installs (Steam's default
library, or `RTS_RETAIL_ZH_DIR` / `RTS_RETAIL_GENERALS_DIR`) as
`generalsgamecode-data-zh` (1.04) and `generalsgamecode-data-generals` (1.08):
a `.deb` (Architecture: all), an Arch package (any) and a portable Chocolatey
package each, in `build/packages/gamedata/` (ignored by git). Linux installs
them in `/usr/share/generalsgamecode/data/<game>`, and Windows in the
package's lib folder. The launchers and the Chocolatey install script look
there first.

`publish-gamedata.sh` uploads them beside the code packages: the Debian
component `data`, a pacman section `[generalsgamecode-data]` under
`arch-data/` in the generic repository, and the NuGet feed. The data is not
redistributable, so before any upload the script checks that the server is
on a private network: every address its name resolves to, locally and in
public DNS, must be private (RFC 1918, loopback, link-local, CGNAT, IPv6 ULA).
A public record pointing at a LAN address is accepted. Otherwise nothing is
uploaded. Never point it at a server reachable from the internet.

```sh
scripts/packaging/package-gamedata.sh
ARTIFACT_KEEPER_TOKEN_FILE=... scripts/packaging/publish-gamedata.sh [--dry-run]
```

Install:

```sh
# Debian / Ubuntu: add the data component to the line above
deb [signed-by=/usr/share/keyrings/generalsgamecode.gpg] https://artifactkeeper.7x.io/debian/debstuff <codename> <codename> data
sudo apt install generalsgamecode-data-zh generalsgamecode-data-generals
```

```ini
# Arch: /etc/pacman.conf
[generalsgamecode-data]
SigLevel = Optional TrustAll
Server = https://artifactkeeper.7x.io/api/v1/repositories/miscstuff/download/arch-data/$arch
```

```powershell
# Windows: the data first, then the code package copies its executables into it
choco install generalsgamecode-data-zh generalsgamecode-data-generals --source=generalsgamecode
choco install generalsgamecode --source=generalsgamecode --force
```

Raise `PKG_DATA_REVISION` to upload a changed install again.
