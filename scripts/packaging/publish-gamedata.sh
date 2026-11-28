#!/usr/bin/env bash
# Uploads the game data packages (package-gamedata.sh) next to the code
# packages, to an Artifact Keeper server on a private network only:
#
#   publish-gamedata.sh [--dry-run] [deb] [arch] [nuget]      default: all three
#
#   deb    build/packages/gamedata/*_all.deb         -> $AK_DEB_REPO, component "data"
#   arch   build/packages/gamedata/*-any.pkg.tar.zst -> $AK_ARCH_REPO: a pacman repository
#          when its format is pacman, else a static one in the generic repository under
#          arch-data/x86_64/ (its own [generalsgamecode-data] section)
#   nuget  build/packages/gamedata/*.nupkg           -> $AK_NUGET_REPO
#
# Repositories as publish.sh: AK_DEB_REPO=debstuff AK_NUGET_REPO=nugetstuff
#   AK_GENERIC_REPO=miscstuff AK_ARCH_REPO=$AK_GENERIC_REPO
#
# The game data is not redistributable. Before any upload the server must be
# private: every address its name resolves to, here and in public DNS
# (1.1.1.1, 8.8.8.8: a public record pointing at a LAN address is fine), is a
# private one (RFC 1918, loopback, link-local, CGNAT, IPv6 ULA). Otherwise
# nothing is uploaded.
. "$(dirname "$0")/lib.sh"

AK_NUGET_REPO=${AK_NUGET_REPO:-nugetstuff}
AK_DEB_REPO=${AK_DEB_REPO:-debstuff}
AK_GENERIC_REPO=${AK_GENERIC_REPO:-miscstuff}
AK_ARCH_REPO=${AK_ARCH_REPO:-$AK_GENERIC_REPO}
ARCH_DB=$PKG_NAME-data
data=$PKG_ROOT/build/packages/gamedata

dry=0
[ "${1:-}" = --dry-run ] && { dry=1; shift; }
[ $# -gt 0 ] || set -- deb arch nuget
run() { if [ $dry = 1 ]; then echo "would: $*"; else "$@"; fi; }

require_private_server() {
	local host=${ARTIFACT_KEEPER_URL#*://}; host=${host%%[:/]*}
	python3 - "$host" <<-'EOF' || exit 1
	import ipaddress, socket, subprocess, sys
	host = sys.argv[1]
	try:
	    addrs = {a[4][0] for a in socket.getaddrinfo(host, None)}
	except socket.gaierror as e:
	    sys.exit(f"{host}: does not resolve ({e})")
	cgnat = ipaddress.ip_network("100.64.0.0/10")
	import random, struct
	def is_private(a):
	    ip = ipaddress.ip_address(a.split("%")[0])
	    if ip.is_unspecified: return False
	    if ip.version == 4: return (ip.is_private or ip in cgnat) and not ip.is_global
	    return ip.is_private or ip.is_link_local
	def public_dns(ns, qtype):
	    # A minimal recursive DNS query over UDP: the A / AAAA addresses answered
	    # (CNAME chains followed by the resolver), or None without an answer.
	    qid = random.randrange(65536)
	    q = struct.pack(">HHHHHH", qid, 0x0100, 1, 0, 0, 0)
	    q += b"".join(bytes([len(l)]) + l.encode() for l in host.split(".")) + b"\0" + struct.pack(">HH", qtype, 1)
	    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.settimeout(4)
	    try:
	        s.sendto(q, (ns, 53)); r = s.recv(4096)
	    except OSError:
	        return None
	    finally:
	        s.close()
	    rid, flags, _, ancount = struct.unpack(">HHHH", r[:8])
	    if rid != qid or flags & 0x0200: return None      # not ours, or truncated
	    if flags & 0xF: return []                          # NXDOMAIN etc.: nothing public
	    def skip(i):
	        while r[i]:
	            if r[i] >= 192: return i + 2
	            i += r[i] + 1
	        return i + 1
	    i = skip(12) + 4
	    out = []
	    for _ in range(ancount):
	        i = skip(i)
	        t, _, _, rl = struct.unpack(">HHIH", r[i:i+10]); i += 10
	        if t == 1: out.append(socket.inet_ntoa(r[i:i+rl]))
	        elif t == 28: out.append(socket.inet_ntop(socket.AF_INET6, r[i:i+rl]))
	        i += rl
	    return out
	for a in sorted(addrs):
	    if not is_private(a):
	        sys.exit(f"{host} resolves to {a}, a public address: game data is not uploaded")
	checked = 0
	for ns in ("1.1.1.1", "8.8.8.8"):
	    for qtype in (1, 28):
	        found = public_dns(ns, qtype)
	        if found is None: continue
	        checked += 1
	        for a in found:
	            addrs.add(a)
	            if not is_private(a):
	                sys.exit(f"{host} is {a} in public DNS ({ns}), a public address: game data is not uploaded")
	if not checked:
	    sys.exit("public DNS unreachable: cannot check what the server's name resolves to there")
	print(f"==> {host}: private (here and in public DNS: {', '.join(sorted(addrs))})", file=sys.stderr)
	EOF
}

publish_deb() {
	local debs=("$data"/*_all.deb) d
	[ -e "${debs[0]}" ] || die "no $data/*_all.deb (run package-gamedata.sh)"
	[ "$(ak_repo_format "$AK_DEB_REPO")" = debian ] || die "$AK_DEB_REPO is no Debian repository"
	for d in "${debs[@]}"; do run ak_put_deb "$AK_DEB_REPO" data "$d"; done
}

publish_arch() {
	local pkgs=("$data"/*-any.pkg.tar.zst) p fmt db f
	[ -e "${pkgs[0]}" ] || die "no $data/*-any.pkg.tar.zst (run package-gamedata.sh)"
	fmt=$(ak_repo_format "$AK_ARCH_REPO")
	if [ "$fmt" = pacman ]; then
		for p in "${pkgs[@]}"; do run ak_put_pacman "$AK_ARCH_REPO" "$p"; done
		return
	fi
	[ "$fmt" = generic ] || die "$AK_ARCH_REPO is $fmt, expected pacman or generic"
	# A static repository of its own (the code package's database is not
	# touched); packages first, the databases naming them last.
	db=$PKG_ROOT/build/pkg-arch-data-repo
	rm -rf "$db"; mkdir -p "$db"
	for p in "${pkgs[@]}"; do ln -s "$p" "$db/${p##*/}"; done
	(cd "$db" && repo-add -q "$ARCH_DB.db.tar.gz" ./*.pkg.tar.zst)
	for p in "${pkgs[@]}"; do run ak_put_generic "$AK_ARCH_REPO" "arch-data/x86_64/${p##*/}" "$p"; done
	for f in "$ARCH_DB.db.tar.gz" "$ARCH_DB.files.tar.gz" "$ARCH_DB.db" "$ARCH_DB.files"; do
		run ak_put_generic "$AK_ARCH_REPO" "arch-data/x86_64/$f" "$(readlink -f "$db/$f")" replace
	done
}

publish_nuget() {
	local pkgs=("$data"/*.nupkg) p
	[ -e "${pkgs[0]}" ] || die "no $data/*.nupkg (run package-gamedata.sh)"
	[ "$(ak_repo_format "$AK_NUGET_REPO")" = nuget ] || die "$AK_NUGET_REPO is no NuGet repository"
	for p in "${pkgs[@]}"; do run ak_put_nuget "$AK_NUGET_REPO" "$p"; done
}

require_private_server
for target in "$@"; do
	case $target in
	deb|arch|nuget) log "publish game data: $target"; "publish_$target" ;;
	*) die "unknown target $target (deb, arch, nuget)" ;;
	esac
done

base=$ARTIFACT_KEEPER_URL
cat <<EOF

Install (beside the code packages; see publish.sh):
  Debian    add the "data" component:  deb [signed-by=...] $base/debian/$AK_DEB_REPO <codename> <codename> data
            sudo apt install generalsgamecode-data-zh generalsgamecode-data-generals
  Arch      [$ARCH_DB]
            SigLevel = Optional TrustAll
            Server = $base/api/v1/repositories/$AK_ARCH_REPO/download/arch-data/\$arch
            sudo pacman -Sy generalsgamecode-data-zh generalsgamecode-data-generals
  Windows   choco install generalsgamecode-data-zh generalsgamecode-data-generals --source=generalsgamecode
EOF
