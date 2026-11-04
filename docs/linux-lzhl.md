# LZHL width compatibility experiment

Dependency revision: dfd96e2ca64adaddb35dd4ebadd6add7d5586783.
The private forced include makes signed/unsigned internal words 32 bits with
VC6-compatible compile-time checks. No consumer compile definitions change.
This restores 32-bit rotate/hash multiplication and Huffman bit buffers;
LZPOS arithmetic is unsigned 32-bit and ring indexing masks to 16 bits.
This test does not exercise position rollover at 4 GiB.

Fixtures were generated on Linux using i686-w64-mingw32-g++ -static,
Tests/LZHL/compat.cpp and unchanged pinned Lz.cpp, Huff.cpp, Lzhl.cpp,
then executed with Wine using the fixture directory and a third `generate`
argument. The generator uses unsigned 32-bit LCG state 0x12345678,
multiplier 1664525 and increment 1013904223, emitting the high byte.
Three persistent streams use constant, modulo-251 and pseudorandom content;
each submits sizes 0,19,8192,65535,65536,65537,196731 in order.
SHA256 sums are recorded in Tests/LZHL/fixtures.sha256.
Native output equals all 21 Windows fixture byte sequences, and native
reference decompression equals generated plaintext. Windows execution also
checks plaintext. This is MinGW/Wine evidence, not VC6/retail validation.

Configure Tests/LZHL standalone with LZHL_SANITIZERS=ON and run CTest.
ASan/UBSan passed with explicitly padded input. IMPORTANT: the unmodified
compressor reads beyond the logical input during hash table updates. Initial
unpadded ASan testing detected this; the harness supplies 16 zero bytes to
bound that legacy behavior. This is an unresolved production safety defect,
not a claim that arbitrary input buffers are safe. Fixtures were initially
generated with one padding byte; output remains identical with 16 bytes.

NoxCompress uses persistent compressor state across blocks and consumes
remaining-size outputs from decompression. It rejects empty inputs and its
decompression wrapper returns TRUE even after decoder failure. These wrapper
issues remain outside this width change. CompressionManager integration is
not runtime validated. Existing native/allocator regressions were not rerun.
Unicode serialization, network services, simulation determinism, retail
replay compatibility and actual VC6 execution remain outstanding.
