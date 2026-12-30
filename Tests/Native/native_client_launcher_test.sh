#!/bin/sh
# The launcher's sandbox and setup rules (Tests/Native/tools/native_client.sh;
# batch 38b, the review of batch 38), with a stand-in client: a shell script
# in place of generalszh-native that reports what it sees and tries writes.
#
#   native_client_launcher_test.sh LAUNCHER WORK
#
# Checked: under bwrap a write outside the scratch directory fails (EROFS),
# into the install too, and a client exiting on that failure makes the
# launcher exit non-zero; paths with spaces reach the client intact (its
# working directory, HOME, its arguments); a scratch directory inside the
# install (also through a link) is refused with nothing created; a scratch
# folder that is a symbolic link out of it is refused, nothing written where
# it points; an output path from the environment (RTS_CRC_DUMP_PREFIX) is
# refused before the client runs, other inherited RTS_* variables are left
# out; without the sandbox (--no-sandbox, or no usable bwrap) a partly
# writable install is refused before the client runs and a read-only one
# runs; --font-dir's relative directories made absolute (batch 41b), and
# warned about as the client's own search sees them (batch 41c,
# RTS_LAUNCHER_TEST_FONT_PROBE and RTS_LAUNCHER_TEST_FONTS). The bwrap cases
# are skipped without a working bwrap (77 if nothing ran).
set -u
launcher=$1 work=$2
fail=0 ran=0
check() {
	if [ "$1" = ok ]; then echo "launcher_test: ok   $2"; else echo "launcher_test: FAIL $2"; fail=1; fi
}
if [ -d "$work" ]; then chmod -R u+w "$work" 2> /dev/null; rm -rf "$work"; fi
mkdir -p "$work" || exit 2
work=$(cd "$work" && pwd -P)

# The stand-in client.
build="$work/build tree"
mkdir -p "$build/Tests/Native"
cat > "$build/Tests/Native/generalszh-native" << 'EOF'
#!/bin/sh
# A stand-in for the native client: STANDIN_MODE report (default) writes
# $HOME/report.txt; write-outside exits 5 when its write to $STANDIN_OUTSIDE
# fails (a client stopping on an I/O error).
r=$HOME/report.txt
mode=${STANDIN_MODE:-report}
if [ "$mode" = write-outside ]; then
	{ echo y > "$STANDIN_OUTSIDE/y"; } 2> "$HOME/err.txt" || exit 5
	exit 0
fi
{
	echo "cwd=$(pwd)"
	echo "home=$HOME"
	echo "tmpdir=$TMPDIR"
	for a in "$@"; do echo "arg=$a"; done
	env | grep '^RTS_' | sed 's/^/env=/'
	echo "wayland=${WAYLAND_DISPLAY:-unset}"
	if { echo x > "$STANDIN_OUTSIDE/x"; } 2> "$HOME/e1"; then echo "outside=written"; else echo "outside=$(cat "$HOME/e1")"; fi
	if { echo x > "$PWD/Data/new"; } 2> "$HOME/e2"; then echo "install=written"; else echo "install=$(cat "$HOME/e2")"; fi
	if { echo x > "$HOME/data/mine"; } 2> "$HOME/e3"; then echo "scratch=written"; else echo "scratch=$(cat "$HOME/e3")"; fi
} > "$r"
touch "$STANDIN_MARK" 2> /dev/null
exit 0
EOF
chmod +x "$build/Tests/Native/generalszh-native"
install="$work/the install"
mkdir -p "$install/Data/INI"
echo data > "$install/Data/INI/GameData.ini"
outside="$work/outside dir"
mkdir -p "$outside"
mark="$work/marks"
mkdir -p "$mark"
export STANDIN_OUTSIDE="$outside"

launch() {
	# launch NAME [VAR=VALUE...] -- [launcher options]: the launcher's
	# status in $status, its output in $work/NAME.log
	name=$1; shift
	(
		while [ $# -gt 0 ] && [ "$1" != -- ]; do export "$1"; shift; done
		shift
		export STANDIN_MARK="$mark/$name"
		exec sh "$launcher" --hidden "$@"
	) > "$work/$name.log" 2>&1
	status=$?
}
nothing_in() {
	[ -z "$(find "$1" -mindepth 1 2> /dev/null | head -n 1)" ]
}

bwrap_ok=0
if command -v bwrap > /dev/null 2>&1 && bwrap --ro-bind / / -- true > /dev/null 2>&1; then bwrap_ok=1; fi
# macOS (batch 53): the launcher's sandbox is sandbox-exec's, which refuses
# with EPERM; not inside another one (this test itself run in macos_sandbox.sh).
mac=0 denied='Read-only file system'
if [ "$(uname)" = Darwin ]; then
	mac=1 denied='Operation not permitted'
	[ -z "${RTS_MACOS_SANDBOX:-}" ] && /usr/bin/sandbox-exec -p '(version 1)(allow default)' /usr/bin/true > /dev/null 2>&1 && bwrap_ok=1
fi

if [ $bwrap_ok -eq 1 ]; then
	ran=1
	# 1. The sandbox: paths with spaces, writes outside the scratch directory refused.
	launch spaces -- --install "$install" --scratch "$work/scratch one" "$build" -- -extra "an argument with spaces"
	rep="$work/scratch one/home/report.txt"
	[ $status -eq 0 ] && [ -f "$rep" ] && r=ok || r=no; check $r "the client ran in the sandbox (status $status)"
	grep -qx "cwd=$install" "$rep" 2> /dev/null && grep -qx "home=$work/scratch one/home" "$rep" && grep -qx "tmpdir=$work/scratch one/home/tmp" "$rep" \
		&& r=ok || r=no; check $r "paths with spaces: the client's working directory is the install, HOME and TMPDIR in the scratch directory"
	args=$(grep '^arg=' "$rep" 2> /dev/null | tr '\n' '|')
	[ "$args" = "arg=-win|arg=-setCwd|arg=$install|arg=-extra|arg=an argument with spaces|" ] && r=ok || r=no
	check $r "the client's arguments intact (-win -setCwd INSTALL and the game options): $args"
	grep -q "^outside=.*$denied" "$rep" 2> /dev/null && [ ! -e "$outside/x" ] && r=ok || r=no
	check $r "a write outside the scratch directory fails (EROFS): $(grep '^outside=' "$rep" 2> /dev/null)"
	grep -q "^install=.*$denied" "$rep" 2> /dev/null && [ ! -e "$install/Data/new" ] && r=ok || r=no
	check $r "a write into the install fails (EROFS)"
	grep -qx 'scratch=written' "$rep" 2> /dev/null && r=ok || r=no; check $r "a write into the scratch user data works"
	grep -q 'the install is unchanged' "$work/spaces.log" && r=ok || r=no; check $r "the launcher found the install unchanged"

	# 2. A client stopping on the refused write: the launcher exits non-zero.
	launch outside STANDIN_MODE=write-outside -- --install "$install" --scratch "$work/scratch two" "$build"
	[ $status -eq 5 ] && [ ! -e "$outside/y" ] && grep -q "$denied" "$work/scratch two/home/err.txt" 2> /dev/null && r=ok || r=no
	check $r "a client whose write outside the scratch directory fails (EROFS) and exits 5: the launcher exits 5 (status $status)"

	# 3. Inherited RTS_* variables left out; an output path refused.
	launch inherited RTS_TEST_INHERITED=1 -- --install "$install" --scratch "$work/scratch three" "$build"
	rep="$work/scratch three/home/report.txt"
	[ $status -eq 0 ] && ! grep -q 'RTS_TEST_INHERITED' "$rep" && grep -qx 'env=RTS_NATIVE_HIDDEN_WINDOW=1' "$rep" && r=ok || r=no
	check $r "an inherited RTS_* variable is left out of the client's environment (the launcher's own kept)"
	launch dump "RTS_CRC_DUMP_PREFIX=$outside/dump" -- --install "$install" --scratch "$work/scratch four" "$build"
	[ $status -eq 2 ] && [ ! -e "$mark/dump" ] && nothing_in "$outside" && grep -q 'RTS_CRC_DUMP_PREFIX' "$work/dump.log" && r=ok || r=no
	check $r "RTS_CRC_DUMP_PREFIX from the environment is refused before the client runs (status $status)"

	# 4. A scratch folder that is a link out of the scratch directory.
	mkdir -p "$work/scratch five"
	ln -s "$outside" "$work/scratch five/home"
	launch link -- --install "$install" --scratch "$work/scratch five" "$build"
	[ $status -eq 2 ] && [ ! -e "$mark/link" ] && nothing_in "$outside" && r=ok || r=no
	check $r "scratch/home a link out of the scratch directory: refused, nothing made where it points (status $status)"
	mkdir -p "$work/scratch six/home"
	ln -s "$outside" "$work/scratch six/home/data"
	launch deeplink -- --install "$install" --scratch "$work/scratch six" "$build"
	[ $status -eq 2 ] && [ ! -e "$mark/deeplink" ] && nothing_in "$outside" && r=ok || r=no
	check $r "scratch/home/data a link out of it: refused, nothing made where it points (status $status)"
	find "$outside" -mindepth 1 2> /dev/null | sed 's/^/launcher_test: found outside: /'

	# 5. The compositor's socket (a window shown: no window is made by the
	# stand-in): a name found in XDG_RUNTIME_DIR passed as an absolute path;
	# a name found nowhere not passed on (ctest gives each test its own
	# XDG_RUNTIME_DIR: batch 38b's display runs fell back to X11 so).
	if [ $mac -eq 0 ]; then
	sock="$work/rt"
	mkdir -p "$sock"
	# (bound from inside its folder: a socket's name is at most 108 bytes)
	if (cd "$sock" && python3 -I -c 'import socket; socket.socket(socket.AF_UNIX).bind("wl-test")') 2> /dev/null; then
		(
			export XDG_RUNTIME_DIR="$sock" WAYLAND_DISPLAY=wl-test STANDIN_MARK="$mark/wl"
			unset DISPLAY
			exec sh "$launcher" --install "$install" --scratch "$work/scratch eleven" "$build"
		) > "$work/wl.log" 2>&1
		status=$?
		grep -qx "wayland=$sock/wl-test" "$work/scratch eleven/home/report.txt" 2> /dev/null && [ $status -eq 0 ] && r=ok || r=no
		check $r "a Wayland socket in XDG_RUNTIME_DIR reaches the client as an absolute path (status $status)"
		(
			export XDG_RUNTIME_DIR="$sock" WAYLAND_DISPLAY=wl-missing DISPLAY=:99 STANDIN_MARK="$mark/wl2"
			exec sh "$launcher" --install "$install" --scratch "$work/scratch twelve" "$build"
		) > "$work/wl2.log" 2>&1
		status=$?
		grep -qx "wayland=unset" "$work/scratch twelve/home/report.txt" 2> /dev/null && [ $status -eq 0 ] && r=ok || r=no
		check $r "a Wayland name found nowhere is not passed on (X11 then) (status $status)"
	else
		check no "a Unix socket could be made for the Wayland cases"
	fi
	fi

	# 6. --font-dir relative to the current directory (batch 41b, the review:
	# the client runs in the install, so it named the install's directories):
	# made absolute before the client starts (what is warned about: 7).
	mkdir -p "$work/fonts here/sub" "$work/no fonts"
	echo x > "$work/fonts here/sub/Arial.TTF"
	(
		cd "$work" || exit 2
		export STANDIN_MARK="$mark/fontdir"
		exec sh "$launcher" --hidden --font-dir "fonts here:no fonts" --install "$install" --scratch "$work/scratch thirteen" "$build"
	) > "$work/fontdir.log" 2>&1
	status=$?
	rep="$work/scratch thirteen/home/report.txt"
	[ $status -eq 0 ] && grep -qx "env=RTS_NATIVE_FONT_DIR=$work/fonts here:$work/no fonts" "$rep" 2> /dev/null && r=ok || r=no
	check $r "--font-dir's relative directories reach the client absolute: $(grep '^env=RTS_NATIVE_FONT_DIR' "$rep" 2> /dev/null)"
	# 4b. Full screen (batch 43): --fullscreen gives -fullscreen instead of
	# -win, --exclusive that and RTS_NATIVE_FULLSCREEN=exclusive (an
	# inherited one is left out like any RTS_* variable).
	launch full RTS_NATIVE_FULLSCREEN=exclusive -- --install "$install" --scratch "$work/scratch fourteen" --fullscreen "$build"
	rep="$work/scratch fourteen/home/report.txt"
	args=$(grep '^arg=' "$rep" 2> /dev/null | tr '\n' '|')
	[ $status -eq 0 ] && [ "$args" = "arg=-fullscreen|arg=-setCwd|arg=$install|" ] && ! grep -q '^env=RTS_NATIVE_FULLSCREEN' "$rep" && r=ok || r=no
	check $r "--fullscreen: -fullscreen in place of -win, no RTS_NATIVE_FULLSCREEN (the inherited one left out): $args"
	launch exclusive -- --install "$install" --scratch "$work/scratch fifteen" --exclusive "$build"
	rep="$work/scratch fifteen/home/report.txt"
	args=$(grep '^arg=' "$rep" 2> /dev/null | tr '\n' '|')
	[ $status -eq 0 ] && [ "$args" = "arg=-fullscreen|arg=-setCwd|arg=$install|" ] && grep -qx 'env=RTS_NATIVE_FULLSCREEN=exclusive' "$rep" && r=ok || r=no
	check $r "--exclusive: -fullscreen and RTS_NATIVE_FULLSCREEN=exclusive: $args"
fi

# 7. What --font-dir is warned about (batch 41c, the review of 41b: the
# script's own find followed no links, went into hidden directories and took
# any .ttf, while the client's search does the opposite): the client's own
# search answers (BUILD_DIR's native_font_probe; the test's environment names
# the build's and the Liberation directory). Fonts in a linked subdirectory
# or under a name the search knows (in any case, two levels down): no
# warning; a font only in a hidden directory, a .ttf under another name, an
# empty directory: warned about; the face the whole list gives printed. (No
# bwrap: the launcher refuses the writable install afterwards, exit 2; the
# check comes first.)
probe=${RTS_LAUNCHER_TEST_FONT_PROBE:-} fonts=${RTS_LAUNCHER_TEST_FONTS:-}
if [ -x "$probe" ] && [ -f "$fonts/LiberationSans-Regular.ttf" ]; then
	ran=1
	ln -s "$probe" "$build/Tests/Native/native_font_probe"
	f="$work/font dirs"
	mkdir -p "$f/real/sub" "$f/linked" "$f/hidden/.cache" "$f/named" "$f/plain/a/b" "$f/empty"
	cp "$fonts/LiberationSans-Regular.ttf" "$f/real/sub/LiberationSans-Regular.ttf"
	ln -s "$f/real/sub" "$f/linked/sub"
	cp "$fonts/LiberationSans-Regular.ttf" "$f/hidden/.cache/LiberationSans-Regular.ttf"
	cp "$fonts/LiberationSans-Regular.ttf" "$f/named/MyFont.ttf"
	cp "$fonts/LiberationSans-Regular.ttf" "$f/plain/a/b/LIBERATIONSANS-REGULAR.TTF"
	launch fontcheck RTS_NATIVE_CLIENT_BWRAP=/nonexistent/bwrap -- --font-dir "$f/linked:$f/hidden:$f/named:$f/plain:$f/empty" --install "$install" \
		--scratch "$work/scratch sixteen" "$build"
	log="$work/fontcheck.log"
	for d in linked plain; do
		! grep -q "warning: --font-dir $f/$d " "$log" && r=ok || r=no
		check $r "--font-dir: $d (a font the client loads) is not warned about"
	done
	for d in hidden named empty; do
		grep -q "warning: --font-dir $f/$d .* holds no font the client uses" "$log" && r=ok || r=no
		check $r "--font-dir: $d (no font the client loads) is warned about"
	done
	grep -qx "native_client.sh: --font-dir: Arial 400: $f/linked/sub/LiberationSans-Regular.ttf" "$log" && r=ok || r=no
	check $r "--font-dir: the face the client's search gives Arial is printed: $(grep 'font-dir: Arial 400' "$log")"
	launch fontnone RTS_NATIVE_CLIENT_BWRAP=/nonexistent/bwrap -- --font-dir "$f/named" --install "$install" --scratch "$work/scratch seventeen" "$build"
	grep -q "warning: --font-dir gives Arial no file: the client's text in the bitmap font" "$work/fontnone.log" && r=ok || r=no
	check $r "--font-dir with no font the client loads: the bitmap font warned about"
else
	echo "launcher_test: (no native_font_probe or Liberation directory in the environment: the --font-dir warning cases not run)"
fi

# 5. A scratch directory inside the install: refused, nothing created (also
# through a link to the install).
ran=1
before=$(find "$install" | sort)
launch inside -- --install "$install" --scratch "$install/should-not-exist" "$build"
[ $status -eq 2 ] && [ ! -e "$install/should-not-exist" ] && [ "$(find "$install" | sort)" = "$before" ] && r=ok || r=no
check $r "a scratch directory inside the install is refused, nothing created (status $status)"
ln -s "$install" "$work/link to install"
launch inside2 -- --install "$install" --scratch "$work/link to install/sub/dir" "$build"
[ $status -eq 2 ] && [ ! -e "$install/sub" ] && [ "$(find "$install" | sort)" = "$before" ] && r=ok || r=no
check $r "a scratch directory inside the install through a link is refused, nothing created (status $status)"
launch contains -- --install "$install" --scratch "$work" "$build"
[ $status -eq 2 ] && [ ! -e "$work/home" ] && r=ok || r=no
check $r "a scratch directory holding the install is refused (status $status)"

# 6. Without the sandbox: a partly writable install refused before the
# client runs; a read-only one runs.
ro="$work/read-only install"
mkdir -p "$ro/Data/INI"
echo data > "$ro/Data/INI/GameData.ini"
chmod -R a-w "$ro"
chmod u+w "$ro/Data/INI/GameData.ini"
launch partly -- --no-sandbox --install "$ro" --scratch "$work/scratch seven" "$build"
[ $status -eq 2 ] && [ ! -e "$mark/partly" ] && grep -q 'GameData.ini' "$work/partly.log" && r=ok || r=no
check $r "--no-sandbox with one writable file in the install: refused before the client runs (status $status)"
launch nobwrap_partly RTS_NATIVE_CLIENT_BWRAP=/nonexistent/bwrap -- --install "$ro" --scratch "$work/scratch eight" "$build"
[ $status -eq 2 ] && [ ! -e "$mark/nobwrap_partly" ] && r=ok || r=no
check $r "no usable bwrap and a writable file in the install: refused before the client runs (status $status)"
chmod a-w "$ro/Data/INI/GameData.ini"
if [ -z "$(find "$ro" -writable -print 2> /dev/null | head -n 1)" ]; then
	launch readonly -- --no-sandbox --install "$ro" --scratch "$work/scratch nine" "$build"
	[ $status -eq 0 ] && [ -e "$mark/readonly" ] && r=ok || r=no
	check $r "--no-sandbox with an install not writable by this user: the client runs (status $status)"
	launch nobwrap RTS_NATIVE_CLIENT_BWRAP=/nonexistent/bwrap -- --install "$ro" --scratch "$work/scratch ten" "$build"
	[ $status -eq 0 ] && [ -e "$mark/nobwrap" ] && r=ok || r=no
	check $r "no usable bwrap, an install not writable by this user: the client runs unsandboxed (status $status)"
else
	echo "launcher_test: (this user can write a read-only file: root; the read-only cases are skipped)"
fi
chmod -R u+w "$ro"

[ $bwrap_ok -eq 1 ] || echo "launcher_test: no working bwrap: the sandbox cases were skipped"
if [ $fail -ne 0 ]; then
	for f in "$work"/*.log; do echo "--- $f"; cat "$f"; done
	exit 1
fi
[ $ran -eq 1 ] || exit 77
echo "launcher_test: PASS"
exit 0
