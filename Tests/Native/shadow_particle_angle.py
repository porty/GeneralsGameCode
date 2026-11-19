"""native_shadow_particle_angle: the native shadow of W3DParticleSys.cpp's
point-sprite angle (Core/Libraries/Source/NativeShadow, patch
w3dparticlesys-angle; batch 37b) converts a particle's angle to uint8 as VC6
and x86 do, on every target, with no undefined behaviour.

    shadow_particle_angle.py BUILD_DIR CXX WORK_DIR

W3DParticleSystemManager::doParticles stores

    (uint8)(p->getAngle() * 255.0f / (2.0f * PI))

A negative float converted to an unsigned type is undefined in C++; x86
compilers convert through a signed integer and keep its low byte (VC6's
__ftol, GCC and Clang on x86-64: angle -pi gives 129), GCC on arm64 gives 0.
The shadow converts through Int first, which is defined for every angle a
particle has (|angle * 255 / 2pi| < 2^31) and is the x86 value.

The expression is taken from the generated shadow (BUILD_DIR/native_shadow,
named by shadows.txt) and from the original, each compiled by CXX into a
program with -fsanitize=float-cast-overflow (fatal) and run over negative,
zero, positive and wrapping angles: the shadow's must answer the x86 value
(the float expression in single precision, truncated toward zero to a 64-bit
integer, its low byte: VC6's __ftol) for every angle without a sanitizer
report; the original's must be reported (else this test could not see the
undefined conversion). Exit 0 when both hold, 1 otherwise.
"""
import os
import re
import struct
import subprocess
import sys

build, cxx, work = sys.argv[1], sys.argv[2], sys.argv[3]
root = os.path.realpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
failures = 0


def check(ok, what):
    global failures
    print('%s %s' % ('ok  ' if ok else 'FAIL', what))
    if not ok:
        failures += 1


def f32(x):
    return struct.unpack('<f', struct.pack('<f', x))[0]


original = shadow = None
with open(os.path.join(build, 'native_shadow', 'shadows.txt')) as f:
    for line in f:
        parts = line.rstrip('\n').split('|')
        if len(parts) == 3 and parts[0].endswith('/W3DDevice/GameClient/W3DParticleSys.cpp'):
            original, shadow = parts[0], parts[1]
check(original is not None and os.path.isfile(shadow), 'W3DParticleSys.cpp has a native shadow (shadows.txt)')
if original is None or not os.path.isfile(shadow):
    sys.exit(1)

# PI as the engine defines it (BaseMacros.h).
with open(os.path.join(root, 'Core/Libraries/Source/Lib/Include/Precompiled/BaseMacros.h')) as f:
    pi_text = re.search(r'^#define PI\s+([0-9.]+f)\s*$', f.read(), re.M).group(1)
pi = f32(float(pi_text[:-1]))


def expression(path):
    with open(path) as f:
        found = re.findall(r'angleArray\[pointCount\]\s*=\s*(.*?);', f.read())
    return found


# Angles in radians: negative ones (undefined directly), zero, positive ones,
# whole turns and beyond (the byte wraps).
angles = [-3.14159265359, -6.28318530718, -0.1, -0.001, -1.5, -9.42477796077, -100.0, -4000.5, 0.0, 0.001, 1.0,
          3.14159265359, 6.2, 6.28318530718, 9.42477796077, 100.0, 4000.5]


def expected(angle):
    a = f32(angle)
    x = f32(f32(a * f32(255.0)) / f32(2.0 * pi))
    return int(x) & 0xff  # int() truncates toward zero: __ftol's value, its low byte


program = '''#include <cstdio>
#include <cstdlib>
typedef unsigned char uint8;
typedef int Int;
#define PI %s
struct Particle
{
	float angle;
	float getAngle() const { return angle; }
};
__attribute__((noinline)) uint8 angleOf(const Particle *p) { return %s; }
int main(int argc, char **argv)
{
	for (int i = 1; i < argc; ++i)
	{
		Particle p = { std::strtof(argv[i], nullptr) };
		std::printf("%%s %%u\\n", argv[i], unsigned(angleOf(&p)));
	}
	return 0;
}
'''

os.makedirs(work, exist_ok=True)
args = ['%.9g' % f32(a) for a in angles]
want = ['%s %u' % (s, expected(a)) for s, a in zip(args, angles)]
for name, path, must_pass in (('the shadow', shadow, True), ('the original', original, False)):
    found = expression(path)
    check(len(found) == 1, '%s has the one angle conversion: %s' % (name, found))
    if len(found) != 1:
        continue
    src = os.path.join(work, 'angle_%s.cpp' % ('shadow' if must_pass else 'original'))
    exe = src[:-4]
    with open(src, 'w') as f:
        f.write(program % (pi_text, found[0]))
    built = subprocess.run([cxx, '-std=c++17', '-O0', '-fsanitize=float-cast-overflow', '-fno-sanitize-recover=all', src, '-o', exe],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
    check(built.returncode == 0, '%s compiles with -fsanitize=float-cast-overflow%s' % (name, '' if built.returncode == 0 else ':\n' + built.stdout))
    if built.returncode != 0:
        continue
    run = subprocess.run([exe] + args, stdout=subprocess.PIPE, stderr=subprocess.PIPE, universal_newlines=True,
                         env=dict(os.environ, UBSAN_OPTIONS='print_stacktrace=0:halt_on_error=1'))
    got = run.stdout.split('\n')[:-1]
    reported = run.returncode != 0 or 'runtime error' in run.stderr
    if must_pass:
        check(not reported, '%s: no undefined conversion for any angle%s' % (name, '' if not reported else ': ' + run.stderr.strip()))
        bad = [(g, w) for g, w in zip(got, want) if g != w]
        check(len(got) == len(want) and not bad,
              '%s: every angle gives the x86 / VC6 byte (%d angles; differing, got and wanted: %s)' % (name, len(want), bad))
        print('     ' + ', '.join(got))
    else:
        check(reported and 'is outside the range of representable values' in run.stderr,
              '%s: the undefined conversion of a negative angle is reported (the check can fail)' % name)
sys.exit(1 if failures else 0)
