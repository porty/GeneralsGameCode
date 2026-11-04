# Legacy Unicode transfer boundary

The Windows wire representation is UTF-16 little endian. Save and DeepCRC
prefix the payload with one byte counting UTF-16 units (maximum 255).
Base Xfer has no prefix. Supplementary wchar32 values expand to two units;
raw surrogate units remain representable on both character widths. Loading
combines adjacent surrogate pairs on wchar32. Embedded null units are accepted:
load consumes the entire payload, then UnicodeString::set truncates at the
first null, as on Windows. Values beyond U+10FFFF cannot be encoded.

Run from the repository root:

```
Tests/Unicode/ci/run.sh
```

The standalone harness extracts all four production methods and uses string and
transport substitutes, not actual UnicodeString integration. Release and
ASan/UBSan CTest runs have 20 second per-test limits and assertions enabled.
CI invokes the script with at most two build jobs.

Run `Tests/Unicode/ci/reference.sh` to regenerate the Windows evidence from
`git show a45e163d0` method bodies, compiled unchanged with static MinGW i686
C++98 and real 16-bit wchar_t, executed under Wine with a 60 second limit.
`Tests/Unicode/windows-reference.txt` records eight cases, each with save,
DeepCRC input, base payload, and loaded-then-saved output: empty, ASCII, BMP,
surrogate pair, separated raw surrogates, embedded null, 254 and 255 units.
The comparator checks native16/native32 against the reference and explicitly
checks the sole observed discrepancy: legacy signed Byte suppresses DeepCRC
payload at 254/255 units; patched code includes it. This intentionally changes
CRC input at that boundary and is not evidence of retail CRC compatibility.
Save/load bytes match. Embedded null truncation matches Windows.

Oversized save/CRC inputs are rejected by patched code, as in the reference
for UTF16 lengths above 255; wchar32 supplementary characters count as two
units. Invalid wchar32 values above U+10FFFF are rejected, with no equivalent
Windows wchar16 input. Truncated transport throws in the substitute; actual
engine transport exception behavior remains unverified.

Actual UnicodeString integration, engine file transport, the DeepCRC hash,
VC6 compilation, full engine compilation and retail compatibility remain
unverified. UnicodeString depends on engine allocation and PreRTS facilities;
these captures deliberately isolate method behavior and do not claim that
integration coverage.
