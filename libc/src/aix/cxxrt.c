/* aixlibc: the C++ runtime hooks __run_initial_ctors / __run_final_dtors
 * (missing-exports plan, Task 1 / wave 2a).
 *
 * Who imports them (measured on the importing binaries' loader sections):
 * fsck64 and logredo64 (the JFS2 tools) from libc.a(shr_64.o) — the hook
 * descriptors sit in their startup pointer tables next to atexit,
 * __crt0v and __pth_init; neither binary defines a __rtinit table of its
 * own. (IBM's libc++.a does NOT import them — checked member by member;
 * its missing-export usage is __xstrftime/__get_lc_charmap_ptr.)
 *
 * What IBM's libc does with them (measured from the disassembly of
 * libc.a(shr_64.o), interface facts only — no IBM code reproduced):
 * __run_initial_ctors(ctx) takes one argument, takes the module-init
 * lock and walks a loader-maintained module registry (entry count at
 * +16, a 104-byte-entry array at +88; each entry has a gate word at +96
 * and the ctx stored at +40), running the init of every registered
 * module. __run_final_dtors() takes no argument and only sets a
 * "finalized" flag in that registry; the internal (unexported)
 * __run_final_dtorsx walks the entries in reverse and terminates them.
 *
 * This branch has no loader (M2's mini-loader is not merged), so there
 * is no module registry: the hooks here ignore any caller argument and
 * instead run the exec-loaded program's OWN static ctor/dtor tables —
 * the __rtinit entries that -bcdtors/-binitfini links record in the
 * program image. *(assumed)*: that is the behaviour the JFS2 tools need
 * (they have no tables, so the hooks are no-ops for them) and the
 * behaviour a C++ runtime linked against this libc gets; a VM probe can
 * tighten it.
 *
 * __rtinit layout (measured 2026-12-09 from the aixkit toolchain's link
 * output with tools/xcoffdump.py; matches the public binutils 2.47
 * XCOFF64 generator, coff64-rs6000.c xcoff64_generate_rtinit, field for
 * field). All fields 32-bit big-endian, offsets from the table:
 *   +0x00, +0x04  0 (reserved)
 *   +0x08         offset of the init entry (0: none)
 *   +0x0C         offset of the fini entry (0: none)
 *   +0x10         entry size, 0x10 (always written — the scan signature)
 *   entry         {u64 function-descriptor address — relocated at load
 *                  (R_POS 64); u32 name offset; u32 flags}
 * The table is recorded as a LOCAL data symbol __rtinit in the program
 * image's loader section (not exported).
 *
 * Calling an entry: an AIX 64-bit function pointer IS a function
 * descriptor {entry, TOC, env}; an indirect call through the descriptor
 * address loads entry/TOC itself (measured in the kit clang's codegen;
 * the M2 mini-loader's run_rtinit calls entries the same way).
 *
 * Discovery: the program image's symbol table is not in the guest's
 * address space, so __rtinit cannot be resolved by name at run time.
 * The hooks instead scan the exec-loaded program's data segment —
 * [0x110000000, the break): 0x110000000 is the XCOFF executable data
 * base (format convention *(assumed)* — measured on aixkit- and
 * IBM-linked programs), and under aixemu that range is exactly the
 * program's data segment plus heap (the data mapping ends where the
 * break starts; the break is read with the kernel's sbrk — the libc
 * <unistd.h> sbrk is declared only under _GNU_SOURCE, and an implicit
 * declaration would truncate the 64-bit break to int; observed
 * 2026-12-09). A candidate must carry the +0x10 signature, sane entry
 * offsets, and descriptor addresses inside the same range, so
 * unrelated data does not match. The first match wins; a program
 * without a table (the IBM-linked fsck64/logredo64, ls, ksh93, make —
 * measured: no __rtinit) finds nothing and both hooks are no-ops.
 *
 * Loader integration *(assumed)*: when the M2 mini-loader merges, it
 * can register each loaded module's table (or share this scan) so
 * dlopen'd modules' ctors run too; verified at merge time. The
 * aixemu-ctors branch runs the exec program's table host-side around
 * main; the two mechanisms do not overlap in practice (the host-side
 * one acts on programs that carry tables — which never call the hooks —
 * and the hooks act on IBM programs — which carry no table).
 *
 * The hooks are NOT idempotent: the scan keeps no per-table state, so a
 * second __run_initial_ctors call re-runs the init entry (and likewise
 * for the fini entry). IBM's registry walk guards re-entry per module,
 * and IBM's __run_final_dtors only sets a "finalized" flag — a
 * documented *(assumed)* divergence; callers in practice invoke each
 * hook once, at startup/shutdown.
 */
#include <stdint.h>
#include "kernel.h"

/* XCOFF executable data-segment base (format convention; see header). */
#define XCOFF_DATA_BASE ((uintptr_t)0x110000000UL)

static uint32_t be32(const void *p)
{
	const unsigned char *b = p;
	return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) |
	       ((uint32_t)b[2] << 8) | b[3];
}

static uint64_t be64(const void *p)
{
	return ((uint64_t)be32(p) << 32) | be32((const char *)p + 4);
}

/* The scan window: [XCOFF_DATA_BASE, the break) — the program's data
 * segment plus heap (see header). 0 when the window is not sane. */
static uintptr_t scan_end(void)
{
	uintptr_t end = (uintptr_t)__k_sbrk(0);
	if (end == (uintptr_t)-1)
		return 0;   /* sbrk failure: empty window — the no-table no-op */
	return end > XCOFF_DATA_BASE ? end : 0;
}

/* An entry offset must sit after the 0x18-byte header, be 8-aligned and
 * small, and its descriptor (when present) must be a live address in the
 * window — the false-positive guards of the scan. */
static int entry_ok(const unsigned char *t, uintptr_t end, uint32_t off)
{
	if (!off || off < 0x18 || (off & 7) || off > 0x1000)
		return 0;
	if ((uintptr_t)t + off + 8 > end)
		return 0;
	uint64_t desc = be64(t + off);
	return desc && !(desc & 7) && desc >= XCOFF_DATA_BASE && desc < end;
}

/* Find the program's __rtinit table by scanning its data segment. */
static const unsigned char *find_rtinit(void)
{
	uintptr_t end = scan_end();
	if (!end)
		return 0;
	for (uintptr_t p = XCOFF_DATA_BASE; p + 0x18 <= end; p += 8) {
		if (be32(p + 0x10) != 0x10) /* the entry-size field: signature */
			continue;
		uint32_t ioff = be32(p + 0x08);
		uint32_t foff = be32(p + 0x0C);
		if (!ioff && !foff)
			continue;
		if (ioff && !entry_ok((const unsigned char *)p, end, ioff))
			continue;
		if (foff && !entry_ok((const unsigned char *)p, end, foff))
			continue;
		return (const unsigned char *)p;
	}
	return 0;
}

/* Run one entry (off_field 0x08: init, 0x0C: fini) through its function
 * descriptor. A missing table or entry is not an error — most programs
 * have none. */
static void run_entry(const unsigned char *t, uint32_t off_field)
{
	uint32_t off = be32(t + off_field);
	if (!off || off > 0x1000)
		return;
	uint64_t desc = be64(t + off);
	if (!desc)
		return;
	((void (*)(void))(uintptr_t)desc)();
}

/* Run the exec-loaded program's static constructors. Any caller argument
 * (IBM's libc takes one context argument; see header) is ignored. */
void __run_initial_ctors(void)
{
	const unsigned char *t = find_rtinit();
	if (t)
		run_entry(t, 0x08);
}

/* Run the exec-loaded program's static destructors. */
void __run_final_dtors(void)
{
	const unsigned char *t = find_rtinit();
	if (t)
		run_entry(t, 0x0C);
}
