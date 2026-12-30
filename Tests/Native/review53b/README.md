# Review of batch 53b (Fable): probes

Scratch probes of the independent review of `077d91248..47fcffad4`. Nothing here is built by CMake or run by ctest.
The findings are in the review's report and in the memory note `batch53b-review-method-fable.md`.

## VC6Trig.h against the x87

`x87cmp.cpp` (x86-64 only; inline `fsin`/`fcos`/`fptan`/`fpatan`):

    g++ -O2 -ffp-contract=off -ICore/Libraries/Source/Lib/Include x87cmp.cpp -o x87cmp -lpthread
    ./x87cmp floats 16          # every float, 100 s on 16 threads
    ./x87cmp atan 2000000000 16
    ./x87cmp doubles 800000000 16
    ./x87cmp mul24 2000000000 16

`omc.cpp`: `(float)(1.0 - fcos(t))` against the x87 at 24-bit precision control, by binade of the angle, and a
trial that subtracts the cosine's unevaluated sum. `one.cpp`: one argument, both sides. `nan.c`: the sign of a
generated NaN (x86-64 `ffc00000`, arm64 `7fc00000`). Outputs of the runs on a Ryzen 9 9950X3D are in `results/`.

`double_overload_sweep.py BUILD_TREE SCRATCH JOBS`: marks WWMath's double trig overloads deprecated in a copy of the
generated shadow tree and parses every engine unit; 0 call sites pass a double (1770 units).

## std::sort and equal elements

`sort_ties.cpp` prints the order `std::sort` leaves for 182 inputs of pairs compared by `second` only (PartitionSolver's
comparator); `sort_port.cpp` hashes 6005 inputs through `std::sort` and through `stlport_sort.h`, a portable copy of
STLport 4.5.3's `sort` (what VC6 builds use). Both compile with VC6.

| library | `sort_port` std::sort | `rts_stlport::sort` |
| --- | --- | --- |
| libstdc++ 16 (GCC 16, Clang 23), libstdc++ 15 (arm64) | 4a205f5c | 72e14d3c |
| libc++ 20.1 (Unreal's toolchain), libc++ 22.1 (emscripten) | 10352540 | 72e14d3c |
| STLport 4.5.3, VC6 SP6 /O2 and /Od | 72e14d3c | 72e14d3c |

`results/libstdcxx16.txt`, `libcxx20.txt` (= 22.1) and `stlport453_vc6.txt`: `sort_ties` on each; equal up to 16
elements, different pairwise on all 98 inputs of 17 or more. Apple's libc++ was not run.

`map_team_scan.py INSTALL...` and `map_script_reach.py`: where retail data reaches the sort with 17 or more
elements (teams that start full; `TEAM_LOAD_TRANSPORTS`). Read-only over the installs.

## Mutants

`smut.sh NAME FILE OLD NEW TEST_REGEX` (scripts) and `cmut.sh NAME FILE OLD NEW TARGET... -- COMMAND...` (sources):
one in-place mutant each, restored with `git checkout`. They expect `build/r53b-rel` and `build/r53b-runs/env.sh`.
