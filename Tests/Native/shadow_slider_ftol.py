"""native_shadow_slider_ftol: the native shadow of GadgetVerticalSlider.cpp
(Core/Libraries/Source/NativeShadow, patches slider-ftol-*; batch 38b)
converts the slider's float positions to Int as VC6 and x86 do, on every
target, with no undefined behaviour.

    shadow_slider_ftol.py BUILD_DIR CXX WORK_DIR

GadgetVerticalSliderSystem converts (maxVal - pos) * numTicks and the like to
Int in six places; an empty list box's slider has numTicks 0 / 0 = NaN (the
options menu's combo boxes), and a NaN or out-of-range float converted to
Int is undefined in C++: VC6's __ftol and x86's cvttss2si give INT_MIN, GCC
on arm64 0 (or a saturated value). The shadow converts through nativeFtol.

Checked: the original has the six conversions, the shadow none (each
through nativeFtol); nativeFtol, taken from the generated shadow
(BUILD_DIR/native_shadow, named by shadows.txt) and compiled by CXX with
-fsanitize=float-cast-overflow (fatal), answers INT_MIN for NaN, the
infinities and values out of range and truncates the others toward zero,
without a sanitizer report; the original's conversion of a NaN is reported
(else this test could not see it). Exit 0 when all hold, 1 otherwise.
"""
import os
import re
import subprocess
import sys

build, cxx, work = sys.argv[1], sys.argv[2], sys.argv[3]
failures = 0


def check(ok, what):
    global failures
    print('%s %s' % ('ok  ' if ok else 'FAIL', what))
    if not ok:
        failures += 1


original = shadow = None
with open(os.path.join(build, 'native_shadow', 'shadows.txt')) as f:
    for line in f:
        parts = line.rstrip('\n').split('|')
        if len(parts) == 3 and parts[0].endswith('/GUI/Gadget/GadgetVerticalSlider.cpp'):
            original, shadow = parts[0], parts[1]
check(original is not None and os.path.isfile(shadow), 'GadgetVerticalSlider.cpp has a native shadow (shadows.txt)')
if original is None or not os.path.isfile(shadow):
    sys.exit(1)
with open(original) as f:
    original_text = f.read()
with open(shadow) as f:
    shadow_text = f.read()
conversions = re.compile(r'\(Int\)\s*\([^;]*numTicks')
check(len(conversions.findall(original_text)) == 6, 'the original converts the ticks to Int six times (%d)' % len(conversions.findall(original_text)))
check(len(conversions.findall(shadow_text)) == 0 and shadow_text.count('nativeFtol(') == 7,
      'the shadow converts none directly, each through nativeFtol (%d direct, %d nativeFtol)' % (len(conversions.findall(shadow_text)),
                                                                                      shadow_text.count('nativeFtol(')))
check(original_text.count('\n') == shadow_text.count('\n'), 'the shadow keeps every line where it is')
helper = re.search(r'^static inline Int nativeFtol\(Real value\) \{.*?\}', shadow_text, re.M)
check(helper is not None, 'the shadow defines nativeFtol')
if helper is None:
    sys.exit(1)

program = '''#include <cstdio>
#include <cstdlib>
#include <cmath>
typedef int Int;
typedef float Real;
%s
__attribute__((noinline)) Int convert(Real value) { return %s; }
int main(int argc, char **argv)
{
	for (int i = 1; i < argc; ++i)
		std::printf("%%s %%d\\n", argv[i], convert(std::strtof(argv[i], nullptr)));
	return 0;
}
'''
values = ['nan', 'inf', '-inf', '3e9', '-3e9', '2147483648', '-2147483648', '2147483520', '-2147483520', '1.5', '-1.5', '0', '-0.75', '499.9']
want = {'nan': -2147483648, 'inf': -2147483648, '-inf': -2147483648, '3e9': -2147483648, '-3e9': -2147483648, '2147483648': -2147483648,
        '-2147483648': -2147483648, '2147483520': 2147483520, '-2147483520': -2147483520, '1.5': 1, '-1.5': -1, '0': 0, '-0.75': 0,
        '499.9': 499}
os.makedirs(work, exist_ok=True)
for name, defs, expr, must_pass in (('nativeFtol (the shadow)', helper.group(0), 'nativeFtol(value)', True),
                                    ('(Int) (the original)', '', '(Int)(value)', False)):
    src = os.path.join(work, 'slider_%s.cpp' % ('shadow' if must_pass else 'original'))
    exe = src[:-4]
    with open(src, 'w') as f:
        f.write(program % (defs, expr))
    built = subprocess.run([cxx, '-std=c++17', '-O0', '-fsanitize=float-cast-overflow', '-fno-sanitize-recover=all', src, '-o', exe],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
    check(built.returncode == 0, '%s compiles with -fsanitize=float-cast-overflow%s' % (name, '' if built.returncode == 0 else ':\n' + built.stdout))
    if built.returncode != 0:
        continue
    run = subprocess.run([exe] + (values if must_pass else ['nan']), stdout=subprocess.PIPE, stderr=subprocess.PIPE, universal_newlines=True,
                         env=dict(os.environ, UBSAN_OPTIONS='print_stacktrace=0:halt_on_error=1'))
    reported = run.returncode != 0 or 'runtime error' in run.stderr
    if must_pass:
        got = dict(l.split(' ') for l in run.stdout.split('\n') if l)
        bad = [(v, got.get(v), want[v]) for v in values if got.get(v) != str(want[v])]
        check(not reported, '%s: no undefined conversion%s' % (name, '' if not reported else ': ' + run.stderr.strip()))
        check(not bad, '%s: INT_MIN for NaN, the infinities and out of range, truncation otherwise (VC6 __ftol, x86 cvttss2si); differing: %s'
              % (name, bad))
    else:
        check(reported and 'is outside the range of representable values' in run.stderr,
              '%s: the undefined conversion of a NaN is reported (the check can fail)' % name)
sys.exit(1 if failures else 0)
