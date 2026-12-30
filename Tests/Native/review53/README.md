# Review of batch 53: the libm probes

Written on the Mac (Apple M3 Pro, macOS 15.8.3, Apple clang 17.0.0) at 5b3fab24b. They
answer one question: do the system libm functions that the game logic calls
natively (double `sin`, `cos`, `atan2`, `__sincos_stret`; `tan` and `atan` are
measured too) give the same results on macOS, on Linux and in another libm.

Nothing here is built by CMake or run by ctest.

## On the Linux machine

    cd Tests/Native/review53
    cc -O2 -ffp-contract=off -pthread libm_probe.c -lm -o libm_probe
    ./libm_probe exhaustive 8 > exhaustive_linux.txt     # every finite float, sin cos tan atan: minutes
    ./libm_probe atan2 8      > atan2_linux.txt          # 4 distributions x 2^31 pairs: about an hour
    ./libm_probe sample       > sample_linux.txt
    python3 -I cr_check.py sample sample_linux.txt > misrounded_linux.txt
    tail -12 misrounded_linux.txt                        # per function: share not correctly rounded, largest error

    # The lines to compare: column 5 is the hash of the results as floats,
    # column 6 the hash of the doubles, per function, sign and binade.
    diff <(awk '$1=="E"{print $2,$3,$4,$5}' exhaustive_macos_arm64.txt) <(awk '$1=="E"{print $2,$3,$4,$5}' exhaustive_linux.txt)
    diff <(awk '$1=="A"{print $2,$3,$4}'    atan2_macos_arm64.txt)      <(awk '$1=="A"{print $2,$3,$4}'    atan2_linux.txt)
    gunzip -k sample_macos_arm64.txt.gz
    diff sample_macos_arm64.txt sample_linux.txt | grep -c '^<'      # doubles that differ, of 393,216

Empty float diffs: every call that the game rounds to a float before it is
used agrees between the two machines for those inputs. The double hashes are
expected to differ (they did between Apple's libm and fdlibm in 16% of atan2
calls); what follows from that is in the review report: only the sites that
use the double unrounded (VC6Expr.h, the `*Unrounded` helpers and the
`locomotor-*`, `physics-*` shadow patches) can see it.

glibc chooses its `sin`/`cos`/`atan2` variant by CPU (FMA or not): run the
probe on each kind of machine that is to play, or with
`GLIBC_TUNABLES=glibc.cpu.hwcaps=-FMA,-AVX2_Usable` for the other variant.

## Files

- `libm_probe.c`: modes `exhaustive`, `atan2`, `sample`, `stret` (macOS:
  `__sincos_stret` against `sin` and `cos`), `gm` (with `-DHAVE_GAMEMATH` and
  the tree's `_deps/gamemath-build/libgm.a`: GameMath's fdlibm against the
  system's).
- `cr_check.py`: exact fixed-point reference (300 fractional bits).
  `sample FILE` lists the doubles that are not correctly rounded; `hard FILE`
  gives, for the "H" lines of the other modes (doubles within 4 ulp of a float
  rounding boundary), how far the exact value is from that boundary.
- `*_macos_arm64.txt`: the Mac's results. `stret.txt`: 655,290 floats whose
  sine differs as a double between `sin` and `__sincos_stret`, none as a float.
- `libm_swap.c`, `libm_swap_run.c`, `swap_replays.sh`, `swap_one.sh` (macOS
  only): a dyld interposer that answers the engine's libm calls from another
  implementation (`RTS_LIBM_SWAP=identity|gm|stret|ulp-atan2|ulp-sin`), counts
  the calls whose double or float differs, and can shift a chosen range of
  atan2 calls by one ulp (`RTS_LIBM_SWAP_RANGE`, `RTS_LIBM_SWAP_TRACE`).
  `swap_replays.sh` plays the 16 Windows replays through it. The paths inside
  the two scripts are those of the review's worktree (`build/review53`).
- `scanf_probe.c`: `sscanf("%f")` bits per input line (INI::scanReal's path
  with libc++; libstdc++ builds use `std::from_chars`).

## What the Mac showed

| libm swapped in | calls (16 replays) | doubles that differ | floats that differ | replays equal to the VC6 pins |
|---|---|---|---|---|
| none (identity) | 863 M | 0 | 0 | 16 of 16 |
| GameMath (fdlibm) for sin, cos, atan2, sincos | 863 M | 59.8 M | 0 | 16 of 16 |
| `__sincos_stret` answered by `sin`/`cos` | 46 M | 97 k | 0 | 16 of 16 |
| every `sin` one ulp up | 373 M (with the sine of sincos) | 365 M | 0 | 16 of 16 |
| every `atan2` one ulp up | 196 M | 191 M | 0 | 15 of 16 |

The one failure: Generals `15-00-59_2v6_AKAKIY_umar_...rep`, first pinned
check to differ at frame 7210. One call alone causes it (number 1,264,169 of
7,077,892): `atan2(-615.014404 (c419c0ec), -1.18676758 (bf97e800))` in
`Locomotor::rotateObjAroundLocoPivot` (shadow patch `locomotor-pivot-turn`),
where the double is used unrounded. Apple's result there, bff929e2b84c3a00, is
the correctly rounded one.

## Results on a float rounding boundary, in real games

Every mode of `libm_swap.c` also logs the calls whose double result lies
within 2 ulp of the middle between two floats. In the 16 replays (863 M calls):
11 such calls, all in Zero Hour's; 2 of them exactly on the middle. Both are
`sin(9830.3984375f)` (46199998), from `Sin` in `StealthUpdate::update`, once in
`!Golden Replay #1.rep` and once in `15-07-24_2v2v2_...rep`. The exact sine is
0.352 double-ulp from that middle: a value rounded once to a float (x87 storing
its extended result) gives beb1fa5d, the correctly rounded double rounded again
gives beb1fa5e (round to even), which is what Apple's libm and the port give.
`RTS_LIBM_SWAP_TIE=1` returns such a sine one ulp nearer zero (the other
float): the golden replay still equals all 1766 pinned checks either way, so
this site does not reach the CRC there.

Build of the interposer (macOS):

    cc -O2 -ffp-contract=off -dynamiclib libm_swap.c BUILD/_deps/gamemath-build/libgm.a -o libm_swap.dylib
    cc -O2 libm_swap_run.c -o libm_swap_run

- `full_pass_macos_arm64.txt`: the one complete pass of the suite at 5b3fab24b
  (323 tests: 273 passed, 50 skipped, 0 failed) and the 16 replay lines.
- `mutants_macos_arm64.txt`: which tests failed when the fixes of batch 53
  were deliberately broken.
