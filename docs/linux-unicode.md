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

The standalone CMake project extracts all four production method definitions
at configure time, compiling them as C++98 against narrow transport and string
substitutes for both character widths. It checks a hand-derived Windows byte
fixture, save/load reserialization, DeepCRC input bytes, base payload length,
empty through 256-unit limits, truncated input, raw surrogates and embedded null
load behavior. The fixture follows the original Windows memory layout; it is
not output captured from the unchanged Windows executable. MinGW and Wine are
available here but a Windows fixture generator has not yet been run.

Evidence: GCC 14 C++98 builds and both CTest cases pass. This does not establish
VC6 compiler compatibility, actual file transport exception behavior, the
DeepCRC hash algorithm, or full PreRTS/UnicodeString integration. The vector
helper uses C++98 constructs, but VC6 remains untested. Full engine boundary
validation remains outstanding. The dedicated CI shell entry point is ready
for parent workflow integration; shared linux-amd64 documentation and workflows
were deliberately left untouched during concurrent work.
