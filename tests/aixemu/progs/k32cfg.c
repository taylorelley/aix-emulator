/* M5 (32-bit) survey probe: kernel data a 32-bit program can read --
 * _system_configuration and _system_TB_config, imported from /unix.
 *
 * Runs UNCHANGED as 32-bit or 64-bit; the two runs on the same AIX VM are
 * the comparison (M5 survey, area 2). Bounded, deterministic, no hangs.
 *
 * Interface facts measured (AIX 7.2 TL4 SP2 VM, IBM libc):
 *  - Both symbols are /unix data imports (class UA) in 32-bit too: a 32-bit
 *    program links with -bI:k32cfg.imp and the loader resolves them (IBM ld
 *    warns "Duplicate symbol" because libc.a(shr.o) imports the same names;
 *    harmless).
 *  - The _system_configuration words 0..31 are IDENTICAL from 32-bit and
 *    64-bit processes on the same VM (rtc_type@+96=2, Xint@+116=0x7d,
 *    Xfrac@+120=0x40 in both) -- the kernel data block is width-independent.
 *  - _system_TB_config is importable from 32-bit; read here as 32-bit words
 *    (the 64-bit M4 ksysinfo read it as unsigned long -- element-width
 *    interpretation is an M5 design question, not measured here).
 *
 * Build (32-bit, host open toolchain; VM link with IBM ld):
 *   clang --target=powerpc-ibm-aix -O1 -c tests/aixemu/progs/k32cfg.c \
 *       --sysroot=build/aixkit/sysroot -o k32cfg.o
 *   # VM:  ld k32cfg.o /usr/lib/crt0.o -o k32cfg -lc \
 *   #         -bI:tests/aixemu/progs/k32cfg.imp -blibpath:/usr/lib:/lib
 * Build (64-bit comparison, kit):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/k32cfg.c \
 *       -Wl,-bI:tests/aixemu/progs/k32cfg.imp -o k32cfg64
 * Run: ./k32cfg (VM). Expected: "k32cfg: done" and exit 0. */
#include <stdio.h>

extern char _system_configuration[];
extern unsigned int _system_TB_config[];

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);

	/* C1: _system_configuration words 0..31, read as 32-bit ints */
	const int *cfg = (const int *)_system_configuration;
	printf("OBS C1 _system_configuration words 0..31 (offset: value):\n");
	for (int i = 0; i < 32; i++)
		printf("OBS C1   +%d (0x%x): %x\n", 4 * i, 4 * i, cfg[i]);
	printf("OBS C1   known fields: rtc_type@+96=%d Xint@+116=%d Xfrac@+120=%d\n",
	       cfg[96 / 4], cfg[116 / 4], cfg[120 / 4]);

	/* C2: _system_TB_config, first four 32-bit words */
	printf("OBS C2 _system_TB_config words 0..3: %x %x %x %x\n",
	       _system_TB_config[0], _system_TB_config[1],
	       _system_TB_config[2], _system_TB_config[3]);

	printf("k32cfg: done\n");
	return 0;
}