// Review of batch 53: sscanf("%f") of each line of stdin (INI::scanReal's path with
// libc++; libstdc++ builds use std::from_chars<float>): the float's bits, or "-" when it does not parse.
#include <stdio.h>
#include <string.h>
int main(void)
{
	char line[512];
	while (fgets(line, sizeof line, stdin))
	{
		line[strcspn(line, "\n")] = 0;
		float v; unsigned u;
		if (sscanf(line, "%f", &v) != 1) { puts("-"); continue; }
		memcpy(&u, &v, 4);
		printf("%08x\n", u);
	}
	return 0;
}
