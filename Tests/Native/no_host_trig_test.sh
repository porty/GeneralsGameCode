#!/bin/sh
# no_host_trig.sh's own checks (batch 53c), on what GNU's nm and Apple's print:
# a stand-in nm shows files of such lines, on any system. Per format: the listed
# calls pass, whatever form of a function the library calls; and these fail:
#   - a call from an object that is not listed;
#   - another function of a listed object;
#   - a listed object that calls none (but not an "OBJECT?");
#   - an executable that imports a function no library calls;
#   - an executable, and libraries, in which none of them is found at all;
#   - a list without functions, or with one that is not the C library's.
#   no_host_trig_test.sh SCRATCH
set -u
here=$(cd "$(dirname "$0")" && pwd -P)
mkdir -p "$1" || exit 2
t=$(mktemp -d "$1/no_host_trig_test.XXXXXX") || exit 2
t=$(cd "$t" && pwd -P) || exit 2
fail=0
printf '%s\n' '#!/bin/sh' 'for f; do :; done' 'cat "$f"' > "$t/nm"
chmod +x "$t/nm"
printf '%s\n' '# a comment' 'Draw.cpp   atan2,cos,sin  what is drawn' 'Window.cpp pow            windows # pow only' 'Debug.cpp? sin            in some builds' > "$t/allowed"
# GNU: "LIBRARY:OBJECT:VALUE TYPE NAME"; Apple: "LIBRARY:OBJECT: VALUE TYPE NAME" and an underscore before every name.
gnu() {	# gnu LIBRARY OBJECT TYPE NAME...
	l=$1 o=$2 k=$3; shift 3
	for f; do if [ "$k" = U ]; then echo "$l:$o:                 U $f"; else echo "$l:$o:0000000000000000 $k $f"; fi; done
}
apple() {
	l=$1 o=$2 k=$3; shift 3
	for f; do if [ "$k" = U ]; then echo "$l:$o:                  U _$f"; else echo "$l:$o: 0000000000000000 $k _$f"; fi; done
}
expect() {	# expect NAME PASSES|PATTERN-OF-THE-FAILURE [ALLOWED]
	out=$(NM="$t/nm" sh "$here/no_host_trig.sh" "${3:-$t/allowed}" "$t/exe" "$t/a.a" "$t/b.a" 2>&1)
	rc=$?
	case $2 in
	passes) [ $rc -eq 0 ] ;;
	*) [ $rc -eq 1 ] && printf '%s\n' "$out" | tr '\n' ' ' | grep -qE "$2" ;;
	esac && { echo "no_host_trig_test: $format: $1: ok"; return; }
	echo "no_host_trig_test: FAIL: $format: $1: exit $rc: $out"
	fail=1
}
for format in gnu apple; do
	if [ $format = gnu ]; then sincos=sincosf cosine=cosf exe='                 U '
	else sincos=_sincosf_stret cosine=cosf exe=_; fi
	sincos_name=${sincos#_}
	good() {
		{ $format /x/a.a Draw.cpp.o T drawIt; $format /x/a.a Draw.cpp.o U $sincos atan2f memcpy sqrt; } > "$t/a.a"
		{ $format /x/b.a Logic.cpp.o T think; $format /x/b.a Logic.cpp.o U floor fmod sinister; $format /x/b.a Window.cpp.o T slide
			$format /x/b.a Window.cpp.o U exp2f; } > "$t/b.a"
		printf "$exe%s\n" $sincos atan2f powf memcpy > "$t/exe"
	}
	good; expect "the listed calls" passes
	good; $format /x/b.a Logic.cpp.o U $cosine >> "$t/b.a"
	expect "an object that is not listed" "Logic.cpp $cosine .*FAIL: 1 call"
	good; $format /x/b.a Window.cpp.o U tan >> "$t/b.a"
	expect "another function of a listed object" "Window.cpp tan .*FAIL: 1 call"
	good; $format /x/b.a Debug.cpp.o U sin >> "$t/b.a"
	expect "an object listed for some builds" passes
	good; sed '/exp2f/d' "$t/b.a" > "$t/c"; mv "$t/c" "$t/b.a"
	expect "a listed object that calls none" "FAIL: listed in .* and calls none of them: Window.cpp"
	good; printf "$exe%s\n" lgamma >> "$t/exe"
	expect "an executable's import from elsewhere" "FAIL: .*/exe imports what no library named here calls: lgamma"
	good; printf "$exe%s\n" memcpy > "$t/exe"
	expect "an executable with none" "FAIL: .*/exe imports none of them"
	good; : > "$t/exe"
	expect "an executable without imports" "FAIL: nm finds no import"
	good; for l in a b; do sed '/ U /d' "$t/$l.a" > "$t/c"; mv "$t/c" "$t/$l.a"; done
	expect "libraries with none" "FAIL: no call of them found in 2 libraries"
	good; : > "$t/b.a"
	expect "an empty library" "FAIL: .*/b.a: no function in it"
	good; printf 'Draw.cpp what is drawn\n' > "$t/old"
	expect "a list without functions" "FAIL: in .*/old, no function of the C library's: Draw.cpp what" "$t/old"
	good; printf 'Window.cpp pow windows\n' > "$t/two"
	printf 'Draw.cpp atan2,cos drawn\nWindow.cpp pow windows\n' > "$t/half"
	expect "sine and cosine in one call, one listed" "Draw.cpp $sincos_name .*FAIL: 1 call" "$t/half"
	good; printf 'Draw.cpp atan2,cos,sin drawn\n' > "$t/one"
	expect "two lists" passes "$t/one,$t/two"
	expect "one of two lists missing" "FAIL: in .*no function of the C library's: .*/none" "$t/one,$t/none"
done
[ $fail -eq 0 ] && { rm -rf "$t"; echo "no_host_trig_test: ok"; }
exit $fail
