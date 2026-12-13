/* k32stk.c — 32-bit __mod_init descriptor-call stack-frame integrity probe.
 *
 * The naked 32-bit __mod_init wrapper saves and restores r3-r5 and its own
 * LR around the C implementation. Those saves MUST land inside the frame the
 * wrapper allocates: a wrapper that allocates 32 bytes but stores the LR at
 * 40(1) writes 8 bytes ABOVE the caller's stack pointer (caller's r1 + 8),
 * into the caller's frame -- a latent ABI violation (observed runs happened
 * to tolerate it; the M5 task-6 fix review measured it).
 *
 * This probe plants a sentinel at the exact slot such a wrapper would hit,
 * calls the descriptor, and requires the sentinel back unchanged:
 *   - 32-byte frame + stw 0,40(1): the LR store lands on the sentinel (the
 *     slot reads back as a code address) -> exit 1;
 *   - a frame that contains the LR slot (48 bytes) or an in-frame LR offset:
 *     the store stays inside the callee's frame -> sentinel survives -> 0.
 *
 * Build/run (host): see tests/aixemu/progs/exec32.sh's build/run pattern.
 */
#include <stdio.h>

extern char __mod_init[];

#define SENTINEL 0x12345678

int main(void)
{
	unsigned got;

	/* The asm block owns its stack: it pushes a 64-byte frame, plants the
	 * sentinel at 8(1) -- the slot a wrapper that allocates 32 bytes and
	 * stores the LR at 40(1) writes (caller's r1 + 8) -- calls the
	 * descriptor with r3/r4/r5 zeroed, reads the slot back into a register
	 * (never a memory operand: r1 is displaced while the block runs), and
	 * pops the frame. The call reproduces the AIX 32-bit descriptor form
	 * clang emits for an external function pointer (%[fn] is the
	 * descriptor: target at +0, the callee's TOC at +4, which must be in
	 * r2 for the callee's own globals); r2 is saved and restored across
	 * the call. Every hardcoded register is in the clobber set, so the
	 * compiler never allocates one for an operand. */
	__asm__ volatile(
		"stwu 1,-64(1)\n"
		"stw 2,16(1)\n"
		"lis 10,0x1234\n"
		"ori 10,10,0x5678\n"
		"stw 10,8(1)\n"
		"lwz 9,0(%[fn])\n"
		"lwz 2,4(%[fn])\n"
		"li 3,0\n"
		"li 4,0\n"
		"li 5,0\n"
		"mtctr 9\n"
		"bctrl\n"
		"lwz 11,8(1)\n"
		"mr %[got],11\n"
		"lwz 2,16(1)\n"
		"addi 1,1,64\n"
		: [got] "=r"(got)
		: [fn] "r"(__mod_init)
		: "ctr", "lr", "cc", "r0", "r3", "r4", "r5", "r9", "r10", "r11",
		  "memory");

	printf("k32stk: slot=%x want=%x\n", got, (unsigned)SENTINEL);
	if (got != SENTINEL)
		return 1;
	puts("k32stk: done");
	return 0;
}
