#!/bin/sh
# No object of the simulation calls the C library's sine, cosine, arc tangent
# or any other function whose last bits differ between C libraries (batch 53b:
# glibc's and Apple's libm part in 2% of the sines, and a match between them
# must not). The logic has its own (Lib/VC6Trig.h, Lib/VC6CrtMath.h); what
# IEEE-754 fixes (sqrt, floor, fmod, ldexp...) is left to the C library.
#
#   no_host_trig.sh ALLOWED EXECUTABLE LIBRARY...
#
# LIBRARY: the static libraries the simulation is linked from. EXECUTABLE: a
# program linked from them (native_headless_engine): the functions it imports
# are those of the allowed objects, so nothing came in another way ("-": not
# checked).
# ALLOWED: the list of objects that may call them ("OBJECT  why", OBJECT the
# source's name): the client's, whose results the logic never reads. An
# object of the list that no library calls them from fails too: the list, or
# this script's reading of nm, is out of date; but not an "OBJECT?", which calls
# them in some builds only (under RTS_DEBUG, or where no optimizer folds them).
# Skipped (77) without nm. NM names it (a cross build's: CMAKE_NM).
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
imports() { # FILE-OF-NM-LINES: "OBJECT FUNCTION" of each undefined symbol that is one of them
	awk -v names="^(${names})[fl]?$" '
		NF >= 2 && $(NF - 1) == "U" {
			f = $NF; sub(/@.*/, "", f)
			g = f; sub(/^_+/, "", g); sub(/_stret$/, "", g); sub(/_finite$/, "", g); sub(/^ZGV[A-Za-z0-9]*_/, "", g)
			if (g !~ names) next
			o = $1; sub(/:$/, "", o); sub(/\]$/, "", o); sub(/:$/, "", o); sub(/^.*[:\/\[]/, "", o); sub(/\.o(bj)?$/, "", o)
			print o, f
		}' "$1" | sort -u
}
work=$(mktemp -d "${TMPDIR:-/tmp}/no_host_trig.XXXXXX") || exit 2	# (named: Apple's mktemp -d alone does not look at TMPDIR)
trap 'rm -rf "$work"' EXIT
sed 's/#.*//' "$allowed" | awk 'NF { print $1 }' | sort -u > "$work/listed"
sed 's/?$//' "$work/listed" > "$work/allowed"
grep -v '?$' "$work/listed" > "$work/expected"
[ -s "$work/allowed" ] || fail "no object in $allowed"
: > "$work/calls"
for library in "$@"; do
	"$nm" -A "$library" > "$work/nm" 2> "$work/error" || fail "nm could not read $library: $(head -n 1 "$work/error")"
	grep -q ' T ' "$work/nm" || fail "$library: no function in it"
	# (Apple's nm -A prints "LIBRARY:OBJECT: ", GNU's "LIBRARY:OBJECT:": both end up in the first word.)
	imports "$work/nm" >> "$work/calls"
done
awk 'NR == FNR { ok[$1] = 1; next } !($1 in ok)' "$work/allowed" "$work/calls" > "$work/bad"
[ ! -s "$work/bad" ] || { sed 's/^/no_host_trig: /' "$work/bad"; fail "$(wc -l < "$work/bad" | tr -d ' ') call(s) of the C library's functions outside $allowed"; }
awk 'NR == FNR { used[$1] = 1; next } !($1 in used)' "$work/calls" "$work/expected" > "$work/stale"
[ ! -s "$work/stale" ] || fail "listed in $allowed, and calls none of them: $(tr '\n' ' ' < "$work/stale")"
if [ "$exe" != - ]; then
"$nm" -u "$exe" 2> /dev/null | awk 'NF { print "x U", $NF }' > "$work/nm"
[ -s "$work/nm" ] || fail "nm finds no import in $exe"
imports "$work/nm" | awk '{ print $2 }' | sort -u > "$work/linked"
awk '{ print $2 }' "$work/calls" | sort -u > "$work/called"
awk 'NR == FNR { ok[$1] = 1; next } !($1 in ok)' "$work/called" "$work/linked" > "$work/bad"
[ ! -s "$work/bad" ] || fail "$exe imports what no library named here calls: $(tr '\n' ' ' < "$work/bad")"
fi
echo "no_host_trig: $# libraries; the C library's functions only in:"
awk '{ f[$1] = f[$1] " " $2 } END { for (o in f) print "  " o ":" f[o] }' "$work/calls" | sort
