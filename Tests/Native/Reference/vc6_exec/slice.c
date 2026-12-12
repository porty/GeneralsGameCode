/* Runs a piece of a 32-bit function's machine code (the VC6 build's, cut out of
   its .obj by vc6_exec.py) on this CPU's x87 at the precision the game sets (24
   bits, round to nearest: control word 0x007f), with memory and registers of
   the caller's choice, and prints memory and the x87 stack afterwards.

     slice IMAGE < runs

   IMAGE is mapped at 0x10000000 (code, then the constants it refers to; its
   relocations are already applied), an arena of zeros at 0x20000000. One run
   per line, in hex:

     START END EAX ECX EDX EBX ESP EBP ESI EDI | ADDR=VALUE ... | ADDR ...

   The memory words are written, then START is jumped to; END gets an int3 for
   the run. One line comes out per run: the words asked for, then eax, " st" and
   the x87 stack's values rounded to float, top first; "fault SIGNAL EIP" when the
   code did something else. Linux, built with -m32. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <ucontext.h>

#define CODE ((unsigned char *)0x10000000)
#define ARENA ((unsigned char *)0x20000000)
#define CODE_SIZE 0x100000
#define ARENA_SIZE 0x100000

static sigjmp_buf s_back;
static volatile int s_signal;
static volatile uint32_t s_eip, s_eax;
static struct _libc_fpstate s_fp;
static uint32_t s_regs[8], s_start;

static void stopped(int sig, siginfo_t *info, void *context)
{
	ucontext_t *u = (ucontext_t *)context;
	(void)info;
	s_signal = sig;
	s_eip = (uint32_t)u->uc_mcontext.gregs[REG_EIP];
	s_eax = (uint32_t)u->uc_mcontext.gregs[REG_EAX];
	s_fp = *u->uc_mcontext.fpregs;
	siglongjmp(s_back, 1);
}

static void go(void)
{
	static const unsigned short cw = 0x007f;
	__asm__ volatile(
		"fninit\n\tfldcw %0\n\t"
		"movl %1, %%esp\n\t"	/* the registers, as popa and a jump take them */
		"popal\n\t"
		"movl s_esp_slot, %%esp\n\t"
		"jmp *s_start_slot\n\t"
		: : "m"(cw), "r"(s_regs));
}
uint32_t s_esp_slot, s_start_slot;

static double st(int i)	/* the saved x87 register st(i), rounded to float as a 24-bit store */
{
	long double v;
	memcpy(&v, &s_fp._st[i], 10);
	return (float)v;
}

int main(int argc, char **argv)
{
	static char stack[65536], line[65536];
	if (argc != 2)
		return 2;
	if (mmap(CODE, CODE_SIZE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != CODE
		|| mmap(ARENA, ARENA_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != ARENA)
	{
		perror("mmap");
		return 2;
	}
	FILE *f = fopen(argv[1], "rb");
	if (!f || fread(CODE, 1, CODE_SIZE, f) == 0)
	{
		perror(argv[1]);
		return 2;
	}
	fclose(f);
	stack_t ss = { .ss_sp = stack, .ss_size = sizeof(stack) };
	sigaltstack(&ss, NULL);
	struct sigaction sa;
	memset(&sa, 0, sizeof(sa));
	sa.sa_sigaction = stopped;
	sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
	const int sigs[] = { SIGTRAP, SIGSEGV, SIGILL, SIGBUS, SIGFPE };
	for (unsigned i = 0; i < sizeof(sigs) / sizeof(sigs[0]); ++i)
		sigaction(sigs[i], &sa, NULL);
	while (fgets(line, sizeof(line), stdin))
	{
		char *p = line;
		uint32_t v[10];
		for (int i = 0; i < 10; ++i)
			v[i] = (uint32_t)strtoul(p, &p, 16);
		memset(ARENA, 0, ARENA_SIZE);
		p = strchr(p, '|') + 1;
		for (;;)
		{
			char *q;
			const uint32_t addr = (uint32_t)strtoul(p, &q, 16);
			if (q == p || *q != '=')
				break;
			*(volatile uint32_t *)addr = (uint32_t)strtoul(q + 1, &p, 16);
		}
		unsigned char *end = (unsigned char *)v[1];
		const unsigned char old = *end;
		*end = 0xcc;
		/* popa's order: edi esi ebp (esp) ebx edx ecx eax */
		s_regs[0] = v[9]; s_regs[1] = v[8]; s_regs[2] = v[7]; s_regs[3] = 0;
		s_regs[4] = v[5]; s_regs[5] = v[4]; s_regs[6] = v[3]; s_regs[7] = v[2];
		s_esp_slot = v[6];
		s_start_slot = s_start = v[0];
		if (sigsetjmp(s_back, 1) == 0)
			go();
		*end = old;
		if (s_signal != SIGTRAP || s_eip != v[1] + 1)
		{
			printf("fault %d %08x\n", s_signal, s_eip);
			continue;
		}
		p = strchr(p, '|') + 1;
		for (;;)
		{
			char *q;
			const uint32_t addr = (uint32_t)strtoul(p, &q, 16);
			if (q == p)
				break;
			printf("%08x ", *(volatile uint32_t *)addr);
			p = q;
		}
		printf("%08x st", s_eax);
		const int top = (s_fp.sw >> 11) & 7, depth = (8 - top) & 7;
		for (int i = 0; i < depth; ++i)
		{
			const float s = (float)st(i);
			uint32_t b;
			memcpy(&b, &s, 4);
			printf(" %08x", b);
		}
		printf("\n");
		fflush(stdout);
	}
	return 0;
}
