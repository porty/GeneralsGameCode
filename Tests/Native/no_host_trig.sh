#!/bin/sh
# No object of the simulation calls the C library's sine, cosine, arc tangent
# or any other function whose last bits differ between C libraries (batch 53b:
# glibc's and Apple's libm part in 2% of the sines, and a match between them
# must not). The logic has its own (Lib/VC6Trig.h, Lib/VC6CrtMath.h); what
# IEEE-754 fixes (sqrt, floor, fmod, ldexp...) is left to the C library.
#
#   no_host_trig.sh ALLOWED EXECUTABLE LIBRARY...
#
# LIBRARY: the static libraries (or objects) the simulation is linked from.
# EXECUTABLE: a program linked from them (native_headless_engine): the functions
# it imports are those of the allowed objects, so nothing came in another way
# ("-": not checked).
# ALLOWED: the list of objects that may call them ("OBJECT  FUNCTION[,...]
# why", OBJECT the source's name, FUNCTION without its f or l), and which (batch
# 53c): the client's, whose results the logic never reads; several lists with
# commas between them. An object of the list that no library calls them from
# fails too: the list, or this script's reading of nm, is out of date; but not an
# "OBJECT?", which calls them in some builds only (under RTS_DEBUG, or where no
# optimizer folds them). So does nm output in which no call is found at all.
# Skipped (77) without nm. NM names it (a cross build's: CMAKE_NM).
# no_host_trig_test.sh: the checks themselves, on what GNU's and Apple's nm print.
set -u
[ $# -ge 3 ] || { echo "usage: no_host_trig.sh ALLOWED EXECUTABLE LIBRARY..."; exit 2; }
allowed=$1 exe=$2
shift 2
nm=${NM:-nm}
command -v "$nm" > /dev/null 2>&1 || { echo "no_host_trig: no nm ($nm); skipped"; exit 77; }
fail() { echo "no_host_trig: FAIL: $*"; exit 1; }
# Every C99 and POSIX function that is not correctly rounded or exact, in its
# f and l forms; glibc's __NAME_finite; Apple's pairs (__sincos_stret,
# __sincosf_stret), __exp10 and __sinpi's kind; the vector forms (_ZGV..._sin).
# Mach-O puts an underscore before every C name.
names='acos|acosh|asin|asinh|atan|atanh|atan2|cbrt|cos|cosh|erf|erfc|exp|exp2|exp10|expm1|hypot|j0|j1|jn|lgamma|lgamma_r|log|log10|log1p|log2|pow|pow10|sin|sincos|sinh|tan|tanh|tgamma|gamma|y0|y1|yn|cospi|sinpi|sincospi|tanpi'
# imports FILE-OF-NM-LINES: "OBJECT FUNCTION NAME" of each undefined symbol that is one of them, NAME as the
# library calls it and FUNCTION the list's: without f or l, sincos as both of its functions, exp2 and exp10
# as pow (compilers turn pow(2, x) into the one).
imports() {
	awk -v names="$names" '
		BEGIN { n = split(names, a, "|"); for (i = 1; i <= n; ++i) known[a[i]] = 1 }
		NF >= 2 && $(NF - 1) == "U" {
			f = $NF; sub(/@.*/, "", f); sub(/^_+/, "", f)
			g = f; sub(/_stret$/, "", g); sub(/_finite$/, "", g); sub(/^ZGV[A-Za-z0-9]*_/, "", g)
			if (!(g in known)) {
				if (g !~ /[fl]$/) next
				g = substr(g, 1, length(g) - 1)
				if (!(g in known)) next
			}
			o = $1; sub(/:$/, "", o); sub(/\]$/, "", o); sub(/:$/, "", o); sub(/^.*[:\/\[]/, "", o); sub(/\.o(bj)?$/, "", o)
			if (g ~ /^(exp2|exp10|pow10)$/) g = "pow"
			if (g ~ /^sincos/) { print o, "sin" substr(g, 7), f; g = "cos" substr(g, 7) }
			print o, g, f
		}' "$1" | sort -u
}
work=$(mktemp -d "${TMPDIR:-/tmp}/no_host_trig.XXXXXX") || exit 2
trap 'rm -rf "$work"' EXIT
# "OBJECT FUNCTION" of each function of each line; "OBJECT -" too, for the object itself unless it is an "OBJECT?".
printf '%s\n' "$allowed" | tr ',' '\n' | while IFS= read -r list; do
	[ -r "$list" ] || { echo "$list unreadable -"; continue; }
	sed 's/#.*//' "$list"
done | awk -v names="$names" '
	BEGIN { n = split(names, a, "|"); for (i = 1; i <= n; ++i) known[a[i]] = 1 }
	NF {
		o = $1
		if (!sub(/\?$/, "", o)) print o, "-"
		n = split($2, f, ",")
		if (n == 0) print "?", $1
		for (i = 1; i <= n; ++i) print (f[i] in known) ? o " " f[i] : "? " $1 " " f[i]
	}' | sort -u > "$work/allowed"
[ -s "$work/allowed" ] || fail "no object in $allowed"
! grep '^?' "$work/allowed" > "$work/bad" || fail "in $allowed, no function of the C library's: $(sed 's/^? //' "$work/bad" | tr '\n' ';')"
: > "$work/calls"
for library in "$@"; do
	"$nm" -A "$library" > "$work/nm" 2> "$work/error" || fail "nm could not read $library: $(head -n 1 "$work/error")"
	grep -q ' T ' "$work/nm" || fail "$library: no function in it"
	# (Apple's nm -A prints "LIBRARY:OBJECT: ", GNU's "LIBRARY:OBJECT:": both end up in the first word.)
	imports "$work/nm" >> "$work/calls"
done
[ -s "$work/calls" ] || fail "no call of them found in $# libraries, not one of the listed objects' (nm's output not understood?)"
# (Which file a line is from: by its name, not NR == FNR, which an empty first file breaks.)
awk -v list="$work/allowed" 'FILENAME == list { ok[$1 " " $2] = 1; next } !(($1 " " $2) in ok) { print $1, $3 }' "$work/allowed" "$work/calls" | sort -u > "$work/bad"
[ ! -s "$work/bad" ] || { sed 's/^/no_host_trig: /' "$work/bad"; fail "$(wc -l < "$work/bad" | tr -d ' ') call(s) of the C library's functions outside $allowed"; }
awk -v calls="$work/calls" 'FILENAME == calls { used[$1] = 1; next } $2 == "-" && !($1 in used) { print $1 }' "$work/calls" "$work/allowed" > "$work/stale"
[ ! -s "$work/stale" ] || fail "listed in $allowed, and calls none of them: $(tr '\n' ' ' < "$work/stale")"
if [ "$exe" != - ]; then
	"$nm" -u "$exe" 2> /dev/null | awk 'NF { print "x U", $NF }' > "$work/nm"
	[ -s "$work/nm" ] || fail "nm finds no import in $exe"
	imports "$work/nm" > "$work/linked"
	[ -s "$work/linked" ] || fail "$exe imports none of them, though its libraries call them (nm's output not understood?)"
	awk -v calls="$work/calls" 'FILENAME == calls { ok[$2] = 1; next } !($2 in ok) { print $3 }' "$work/calls" "$work/linked" | sort -u > "$work/bad"
	[ ! -s "$work/bad" ] || fail "$exe imports what no library named here calls: $(tr '\n' ' ' < "$work/bad")"
fi
echo "no_host_trig: $# libraries; the C library's functions only in:"
awk '!(($1 " " $3) in seen) { seen[$1 " " $3] = 1; f[$1] = f[$1] " " $3 } END { for (o in f) print "  " o ":" f[o] }' "$work/calls" | sort
