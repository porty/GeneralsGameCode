// rdiff: the original Generals INI::readLine (9be5485a4^, verbatim loop) against the merged readLine with
// batch 52b's hooks (nativeLineStart, nativeINIRetailLine's truncation, nativeINIRetailLineText from the source).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <vector>
#include <string>
typedef int Int; typedef bool Bool; typedef unsigned UnsignedInt;
#define TRUE true
#define FALSE false
enum { INI_MAX_CHARS_PER_LINE = 1028 };
#include "text_fn.inc"

static int vc6_isspace(char c) { unsigned char u = (unsigned char)c; return u < 128 && isspace(u); }

struct Old {
	const std::vector<char> &data; size_t pos = 0; Bool m_endOfFile = FALSE;
	char m_buffer[INI_MAX_CHARS_PER_LINE]; char guard[8] = {0};
	bool unterminated = false;
	Old(const std::vector<char> &d) : data(d) {}
	int read1(char *to) { if (pos >= data.size()) return 0; *to = data[pos++]; return 1; }
	std::string readLine() {
		Bool isComment = FALSE;
		unterminated = false;
		if (m_endOfFile) { m_buffer[0] = '\0'; }
		else {
			Int i = 0; Bool done = FALSE;
			while (!done) {
				m_endOfFile = (read1(m_buffer + i) == 0);
				if (m_endOfFile) { done = TRUE; m_buffer[i] = '\0'; }
				if (m_buffer[i] == '\n') done = TRUE;
				if (vc6_isspace(m_buffer[i])) m_buffer[i] = ' ';
				if (m_buffer[i] == ';') isComment = TRUE;
				if (isComment == TRUE) m_buffer[i] = '\0';
				if (done == TRUE && i + 1 < INI_MAX_CHARS_PER_LINE) m_buffer[i + 1] = '\0';
				if (++i == INI_MAX_CHARS_PER_LINE) done = TRUE;
			}
		}
		size_t n = strnlen(m_buffer, INI_MAX_CHARS_PER_LINE);
		if (n == INI_MAX_CHARS_PER_LINE) unterminated = true;	// strlen would run past the buffer in the original
		return std::string(m_buffer, n);
	}
};

struct New {
	const char *m_readBuffer; unsigned m_readBufferNext = 0, m_readBufferUsed; bool m_endOfFile = false;
	char m_buffer[INI_MAX_CHARS_PER_LINE + 1];
	New(const std::vector<char> &d) : m_readBuffer(d.data()), m_readBufferUsed(d.size()) {}
	std::string merged, retail;
	void readLine() {
		const unsigned nativeLineStart = m_readBufferNext;
		if (m_endOfFile) { *m_buffer = 0; }
		else {
			char *p = m_buffer;
			while (p != m_buffer + INI_MAX_CHARS_PER_LINE) {
				if (m_readBufferNext == m_readBufferUsed) { m_endOfFile = true; *p = 0; break; }
				*p = m_readBuffer[m_readBufferNext++];
				if (*p == '\n') { *p = 0; break; }
				if (*p == ';') { *p = 0; }
				else if (*p > 0 && *p < 32) { *p = ' '; }
				p++;
			}
			*p = 0;
		}
		merged.assign(m_buffer, strlen(m_buffer));
		// nativeINIRetailLine
		const char *raw = m_readBuffer + nativeLineStart; Int length = Int(m_readBufferNext - nativeLineStart);
		char line[INI_MAX_CHARS_PER_LINE + 2];
		if (length > Int(sizeof(line))) length = sizeof(line);
		const Int n = nativeINIRetailLineText(raw, length, line);
		retail.assign(line, n);
	}
};

static unsigned long long rng = 88172645463325252ull;
static unsigned rnd() { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return unsigned(rng >> 11); }

int main(int argc, char **argv) {
	long cases = argc > 1 ? atol(argv[1]) : 200000;
	bool high = argc > 2 && atoi(argv[2]);		// bytes above 127 too
	static const char special[] = { '\n', '\n', '\r', ';', '\t', '\v', '\f', 0, 0x1a, ' ', 'a', '=', 'Z', 0x1f, 0x01, 0x7f, '\n' };
	long diffs = 0, lines = 0, unterm = 0, longl = 0, eofdiff = 0, mergedsame = 0;
	for (long c = 0; c < cases; ++c) {
		std::vector<char> d;
		unsigned kind = rnd() % 8;
		size_t len = kind == 0 ? rnd() % 4 : kind < 5 ? rnd() % 200 : 900 + rnd() % 2400;
		for (size_t i = 0; i < len; ++i) {
			unsigned r = rnd() % 100;
			if (kind >= 5 && r < 97) d.push_back(r < 3 ? ';' : 'a' + rnd() % 26);		// long lines
			else if (r < 60) d.push_back(special[rnd() % sizeof(special)]);
			else if (high && r < 70) d.push_back(char(128 + rnd() % 128));
			else d.push_back(char(32 + rnd() % 95));
		}
		if (kind >= 5 && rnd() % 2) {	// a line of exactly 1026..1029 characters
			d.clear(); size_t n = 1025 + rnd() % 5; for (size_t i = 0; i < n; ++i) d.push_back('x'); if (rnd() % 2) d[rnd() % n] = ';';
			if (rnd() % 3) d.push_back('\n'); if (rnd() % 2) { d.push_back('y'); d.push_back('\n'); }
		}
		d.push_back(0); d.pop_back();	// (data() valid when empty)
		Old o(d); New n(d);
		for (int call = 0; ; ++call) {
			std::string a = o.readLine(); n.readLine(); ++lines;
			if (o.unterminated) { ++unterm; }
			else if (a != n.retail) {
				if (++diffs <= 10) { fprintf(stderr, "DIFF case %ld call %d len %zu: old %zu bytes, native %zu bytes\n", c, call, d.size(), a.size(), n.retail.size()); }
			}
			if (a == n.merged) ++mergedsame;
			if (o.pos != n.m_readBufferNext || o.m_endOfFile != n.m_endOfFile) { if (++eofdiff <= 10) fprintf(stderr, "POS case %ld call %d: old pos %zu eof %d, new pos %u eof %d\n", c, call, o.pos, o.m_endOfFile, n.m_readBufferNext, n.m_endOfFile); break; }
			if (o.m_endOfFile) break;
			if (call > 100000) { fprintf(stderr, "runaway\n"); return 2; }
		}
	}
	printf("cases %ld, readLine calls %ld: native-retail text differs from the original reader in %ld, position/EOF differs in %ld, original left unterminated (strlen past buffer) %ld; merged reader's text equals the original's in %ld calls\n", cases, lines, diffs, eofdiff, unterm, mergedsame);
	return diffs || eofdiff;
}
