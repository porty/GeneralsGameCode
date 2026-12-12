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
ASan/UBSan pass with fatal diagnostics and unpadded inputs. The original
19-byte constant input produced a heap-buffer-overflow at pinned Lz.cpp:121
in _updateTable (called from compress:247): rolling hash maintenance reads
LZMATCH bytes ahead even when a match reaches the input boundary.

cmake/lzhl-bounds.patch is applied on every configure to a build-local copy
of the pinned dependency; failure stops configuration. Fetched sources remain
unchanged. Both short rolling updates and the skip-hash path now check the
remaining distance before reading, treating absent bytes as zero. The short
path uses a fixed LZMATCH+1 stack tail only at the boundary; there is no
input-sized copy or public API allocation cost. Table entries for incomplete
windows persist across calls, so simply skipping updates could change future
blocks. Zero-tail semantics preserve all 21 independently generated fixtures;
legacy callers whose accessible tail contained nonzero data may see different
compressed bytes, while the decoding format remains unchanged. The portable
rotate also casts to unsigned 32-bit before shifting to avoid signed-shift UB.

The harness retains the fixture streams and adds three persistent streams
with exact new[] allocations for lengths 0..32 and 67 blocks above 64 KiB.
Every block is decompressed and compared. Fixture files and checksums are
unchanged. MinGW static compilation and Wine execution pass against these
fixtures; native fatal ASan/UBSan passes. The 11 existing native foundation
tests and eight allocator sanitizer tests also pass (at most two jobs).
Original ASan reproduction: remove the +16 input padding from the prior
harness and run the standalone sanitizer build; the first nonempty constant
block fails immediately after its 19-byte allocation.

NoxCompress uses persistent compressor state across blocks and consumes
remaining-size outputs from decompression. It rejects empty inputs and its
decompression wrapper returns TRUE even after decoder failure. These wrapper
issues remain outside this width change. CompressionManager integration is
not runtime validated.
Unicode serialization, network services, simulation determinism, retail
replay compatibility and actual VC6 execution remain outstanding.

Nox decompression now propagates decoder rejection and rejects negative lengths.
Memory outSize is capacity on entry and completed-block output on return (zero
for invalid arguments or failure in the first block). The failing block may have
modified the destination: pinned Huff.cpp returns before updating its remaining
counts on failure, so its partial output cannot be measured by this API. Callers
must discard output on FALSE. Complete short streams return TRUE with their
actual size; CompressionManager already returns this updated size. Blocks decode
with persistent state. Once the output is full, remaining input is ignored as
padding, as the original decoder did (it ignored everything after that point).
The remainder is decoded block by block into a BLOCKSIZE scratch buffer: empty
blocks are skipped, the first input that does not decode ends the check as
padding, and any block that produces data is rejected as an overrun, also when
empty blocks come before it. Padding cannot mask truncation: a cut block still fails. The
pinned Huff.cpp is patched to fail, rather than shift a negative value, when
input ends inside a long displacement.
Zero capacity can decode an empty encoded block with nonnull buffers; empty input
is rejected. Files additionally require exact header size, check reads and reject
short headers before allocation, and do not open output until decoding succeeds.
A header-only zero-size file remains compatible with CompressFile.

The standalone nox_decompression target compiles the production Nox source and
uses the real bounded library; sanitizer diagnostics are fatal and tests time out.
The codec has no checksum: arbitrary bit corruption can still produce accepted
but incorrect plaintext. Structural rejection is not an integrity guarantee.

Native builds also apply `cmake/lzhl-native-tables.patch` (batch 50): the
decoder's Huffman tables come from the compressed stream, and the pinned source
checked them with assertions only. A damaged stream's table is refused now, as
any other bad stream is. Windows builds keep the source with the first patch
alone. `native_compression_bounds` (Tests/Native) runs all the engine's
decoders over cut and changed streams.

Configuration copies the pinned sources and applies `cmake/lzhl-bounds.patch` with
Git, or with POSIX `patch` when Git is unavailable. Without network or Git, set
`LZHL_SOURCE_DIR` to an existing checkout of the pinned commit; without either
patch tool, set `LZHL_PATCHED_SOURCE_DIR` to sources that already carry the patch
(and, for a native build, the second one).
