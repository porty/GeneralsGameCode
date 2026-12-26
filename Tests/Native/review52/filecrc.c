#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
int main(int argc, char **argv) {
	uint32_t crc = (uint32_t)strtoul(argv[1], 0, 0);
	for (int a = 2; a < argc; ++a) {
		if (argv[a][0] == '@') { uint32_t v = (uint32_t)strtoul(argv[a] + 1, 0, 0); unsigned char b[4] = { v, v >> 8, v >> 16, v >> 24 };
			for (int i = 0; i < 4; ++i) crc = (crc << 1) + b[i] + (crc >> 31); printf("  +word %08X -> %08X\n", v, crc); continue; }
		FILE *f = fopen(argv[a], "rb"); if (!f) { printf("  no %s\n", argv[a]); continue; }
		int c; long n = 0; while ((c = getc(f)) != EOF) { crc = (crc << 1) + (unsigned char)c + (crc >> 31); ++n; }
		fclose(f); printf("  +%s (%ld bytes) -> %08X\n", argv[a], n, crc);
	}
	printf("%08X\n", crc); return 0;
}
