/* aixemu 32-bit loader-relocation regression test.
 *
 * Companion to xcoff32-parse.c (which pins the 32-bit PARSE path). This one
 * pins the 32-bit RELOCATION path: it builds a minimal XCOFF32 module whose
 * loader relocations are entirely loader-appliable types (R_POS / R_NEG /
 * R_REF -- the set the survey measured real 32-bit images as carrying; the
 * parse fixture's R_TOC/R_RBR_26 are link-time *section* relocs that never
 * reach the loader and that relocate() deliberately rejects), runs the real
 * loader's parse() -> map_module() -> relocate() over it, and asserts each
 * relocation was applied to the mapped image with the right sign, width and
 * symndx convention.
 *
 * Why map_module (not a hand-made mapping): it is the real load path -- it
 * mmaps .text/.data, copies their contents, and sets tdelta/ddelta -- so the
 * relocations are applied exactly as a loaded guest's would be. The mapped
 * addresses are random, but every check is expressed in terms of the module's
 * own tdelta/ddelta (read back after the map), so the expected values are
 * deterministic.
 *
 * Coverage (the 32-bit relocate() application logic):
 *   R_POS  32-bit  symndx=1 (data delta)   -> *(u32)  += ddelta
 *   R_NEG  32-bit  symndx=1 (data delta)   -> *(u32)  += -ddelta
 *   R_REF  (any)   symndx=1                -> skipped (no field updated)
 *   R_POS  32-bit  symndx=0 (text delta)   -> *(u32)  += tdelta
 *   R_POS  16-bit  symndx=1 (data delta)   -> *(u16)  += ddelta
 *   R_POS  32-bit  symndx=3 (a .data export symbol) -> *(u32) += sdelta(.data)
 *
 * Built as a freestanding powerpc64-linux program and run under qemu-ppc64 by
 * xcoff32-reloc.sh (the same target/runtime as the loader itself). It links
 * the real aixemu/rt.c; kernel_resolve and trace are stubbed (relocate() does
 * not resolve imports here -- no reloc references an L_IMPORT symbol).
 *
 * RED: against a parser/relocator that mis-applies a 32-bit loader relocation
 *      (wrong sign, wrong width, or applying R_REF), a check below fails.
 * GREEN: with the correct 32-bit relocate(), every check passes.
 */
#include "sys.h"
#include "xcoff.c" /* unity build: relocate(), map_module(), sdelta(), struct module */

/* ---- stubs for xcoff.c references this test does not exercise ---- */
u64 kernel_resolve(const char *name, int cls, u64 value)
{
	(void)name;
	(void)cls;
	(void)value;
	return 0;
}
int trace;

/* ---- the hand-built XCOFF32 fixture ----
 *
 * File layout (all on-disk fields big-endian):
 *
 *   0    filehdr (20 B):  magic 0x01DF, nscns 4, opthdr 72, f_flags 0
 *   20   optional header (72 B)
 *   92   4 x Scnhdr (40 B): .text .data .bss .loader
 *   252  .text contents (0x100 B, zero)
 *   508  .data contents (0x100 B, zero)
 *   764  .loader section (132 B):
 *           +0   loader header (32 B = 8 x be32)
 *           +32  symbol table (1 x 24 B)          (symoff = 32)
 *           +56  relocation table (6 x 12 B)      (symoff + 24*nsyms)
 *           +128 import string table (3 B: "" "" "")  (impoff)
 *           +131 string table (1 B: "")               (stoff)
 */
#define FX_FILEHDR 0
#define FX_OPThdr  20
#define FX_SCN     92
#define FX_TEXT    252
#define FX_DATA    508
#define FX_LOADER  764
#define FX_SIZE    896

#define LDR_SYMS  32  /* symoff */
#define LDR_RELOC 56  /* symoff + 24*1 */
#define LDR_IMP   128
#define LDR_STR   131

/* Text/data section vaddrs (data-segment style, as AIX lays them out). */
#define TEXT_VADDR 0x10000000UL
#define DATA_VADDR 0x20000000UL

static u8 fx[FX_SIZE];

/* Relocation table: one source, encoded into the fixture and checked back.
 * rtype = (rsize << 8) | type; relocate() decodes type = rtype & 0xff and
 * bits = ((rtype >> 8) & 0x1f) + 1. All six target .data (secnum 2). */
struct fxrel {
	u32 vaddr, symndx;
	u16 rtype, rsecnm;
};
static const struct fxrel rl[6] = {
	{ DATA_VADDR + 0x00, 1, 0x1f00, 2 }, /* R_POS  32-bit, data delta */
	{ DATA_VADDR + 0x04, 1, 0x1f01, 2 }, /* R_NEG  32-bit, data delta */
	{ DATA_VADDR + 0x08, 1, 0x000f, 2 }, /* R_REF  (skip)             */
	{ DATA_VADDR + 0x0c, 0, 0x1f00, 2 }, /* R_POS  32-bit, text delta */
	{ DATA_VADDR + 0x10, 1, 0x0f00, 2 }, /* R_POS  16-bit, data delta */
	{ DATA_VADDR + 0x14, 3, 0x1f00, 2 }, /* R_POS  32-bit, sym 0 (.data export) */
};

static void pu16(int off, u32 v) { fx[off] = (u8)(v >> 8); fx[off + 1] = (u8)v; }
static void pu32(int off, u32 v)
{
	fx[off] = (u8)(v >> 24);
	fx[off + 1] = (u8)(v >> 16);
	fx[off + 2] = (u8)(v >> 8);
	fx[off + 3] = (u8)v;
}
/* fixed 8-byte NUL-padded name field (section names, inline symbol names) */
static void pname(int off, const char *s)
{
	int i = 0;
	for (; i < 8 && s[i]; i++)
		fx[off + i] = (u8)s[i];
	for (; i < 8; i++)
		fx[off + i] = 0;
}
/* NUL-terminated string (string table / import string table) */
static void pstr(int off, const char *s)
{
	int i = 0;
	while (s[i]) {
		fx[off + i] = (u8)s[i];
		i++;
	}
	fx[off + i] = 0;
}
/* one 40-byte Scnhdr */
static void pscn(int off, const char *name, u32 vaddr, u32 size, u32 scnptr, u32 flags)
{
	pname(off, name);
	pu32(off + 8, 0);       /* s_paddr */
	pu32(off + 12, vaddr);  /* s_vaddr */
	pu32(off + 16, size);   /* s_size */
	pu32(off + 20, scnptr); /* s_scnptr */
	pu32(off + 24, 0);      /* s_relptr */
	pu32(off + 28, 0);      /* s_lnnoptr */
	pu16(off + 32, 0);      /* s_nreloc */
	pu16(off + 34, 0);      /* s_nlnno */
	pu32(off + 36, flags);  /* s_flags */
}

static void build_fixture(void)
{
	for (int i = 0; i < FX_SIZE; i++)
		fx[i] = 0;
	int L = FX_LOADER;

	/* filehdr */
	pu16(FX_FILEHDR + 0, 0x01DF);   /* f_magic */
	pu16(FX_FILEHDR + 2, 4);        /* f_nscns */
	pu32(FX_FILEHDR + 4, 0);        /* f_timdat */
	pu32(FX_FILEHDR + 8, 0);        /* f_symptr */
	pu32(FX_FILEHDR + 12, 0);       /* f_nsyms */
	pu16(FX_FILEHDR + 16, 72);      /* f_opthdr */
	pu16(FX_FILEHDR + 18, 0);       /* f_flags: no entry point needed here */

	/* section headers (parse identifies them by flags, not name) */
	pscn(FX_SCN + 0 * 40, ".text",   TEXT_VADDR, 0x100, FX_TEXT,   STYP_TEXT);
	pscn(FX_SCN + 1 * 40, ".data",   DATA_VADDR, 0x100, FX_DATA,   STYP_DATA);
	pscn(FX_SCN + 2 * 40, ".bss",    DATA_VADDR + 0x100, 0x10, 0,  STYP_BSS);
	pscn(FX_SCN + 3 * 40, ".loader", DATA_VADDR + 0x110, 132, FX_LOADER, STYP_LOADER);

	/* .loader header (8 x be32) */
	pu32(L + 0, 1);        /* l_version */
	pu32(L + 4, 1);        /* l_nsyms */
	pu32(L + 8, 6);        /* l_nreloc */
	pu32(L + 12, 3);       /* l_istlen */
	pu32(L + 16, 1);       /* l_nimpid */
	pu32(L + 20, LDR_IMP); /* l_impoff */
	pu32(L + 24, 1);       /* l_stlen */
	pu32(L + 28, LDR_STR); /* l_stoff */

	/* symbol table (24 B) at symoff=32: one .data export (a non-import
	 * symbol, so relocate() takes the sdelta(scnum) path, not resolve()). */
	pname(L + LDR_SYMS + 0, "dsym");
	pu32(L + LDR_SYMS + 8, 0);     /* n_value */
	pu16(L + LDR_SYMS + 12, 2);    /* n_scnum (.data) */
	fx[L + LDR_SYMS + 14] = L_EXPORT; /* n_smtype: L_EXPORT (not L_IMPORT) */
	fx[L + LDR_SYMS + 15] = 0x06;     /* n_sclas: GL */
	pu32(L + LDR_SYMS + 16, 0);   /* n_ifile */

	/* relocation table (12 B each) */
	for (int i = 0; i < 6; i++) {
		pu32(L + LDR_RELOC + i * 12 + 0, rl[i].vaddr);
		pu32(L + LDR_RELOC + i * 12 + 4, rl[i].symndx);
		pu16(L + LDR_RELOC + i * 12 + 8, rl[i].rtype);
		pu16(L + LDR_RELOC + i * 12 + 10, rl[i].rsecnm);
	}

	/* import string table: one import, all-empty path/base/member (3 NULs) */
	fx[L + LDR_IMP] = 0;
	fx[L + LDR_IMP + 1] = 0;
	fx[L + LDR_IMP + 2] = 0;

	/* string table: a single empty string */
	pstr(L + LDR_STR, "");
}

/* ---- checks ---- */
static int fails;

static void chk_u(int ok, const char *what, u64 got, u64 want)
{
	if (!ok) {
		fails++;
		eprintf("FAIL %s: got 0x%lx want 0x%lx\n", what, got, want);
	}
}

int xcoff32_reloc_main(void)
{
	build_fixture();

	struct module m;
	memset(&m, 0, sizeof m);
	m.spec = "fixture32-reloc";
	m.img = fx;
	m.size = FX_SIZE;

	parse(&m);       /* reads the fixture (sections, syms, reloc table) */
	map_module(&m, 0); /* the real load path: mmap .text/.data, set deltas */
	relocate(&m);    /* apply the loader relocations to the mapped image */

	/* The mapped .data base: data_vaddr + ddelta (what relocate() targets
	 * for a .data section reloc: where = vaddr + sdelta(.data) = vaddr +
	 * ddelta). Every reloc here has secnum 2 (.data). */
	u8 *d = (u8 *)(DATA_VADDR + m.ddelta);

	/* R_POS 32-bit, symndx=1 (data delta): *(u32) += ddelta */
	chk_u(*(u32 *)(d + 0x00) == (u32)m.ddelta, "R_POS 32 data-delta", *(u32 *)(d + 0x00),
		(u32)m.ddelta);
	/* R_NEG 32-bit, symndx=1: *(u32) += -ddelta */
	chk_u(*(u32 *)(d + 0x04) == (u32)(0 - m.ddelta), "R_NEG 32 data-delta", *(u32 *)(d + 0x04),
		(u32)(0 - m.ddelta));
	/* R_REF: skipped -- the field is untouched (stays 0) */
	chk_u(*(u32 *)(d + 0x08) == 0, "R_REF skipped", *(u32 *)(d + 0x08), 0);
	/* R_POS 32-bit, symndx=0 (text delta): *(u32) += tdelta */
	chk_u(*(u32 *)(d + 0x0c) == (u32)m.tdelta, "R_POS 32 text-delta", *(u32 *)(d + 0x0c),
		(u32)m.tdelta);
	/* R_POS 16-bit, symndx=1: *(u16) += ddelta */
	chk_u(*(u16 *)(d + 0x10) == (u16)m.ddelta, "R_POS 16 data-delta", *(u16 *)(d + 0x10),
		(u16)m.ddelta);
	/* ...and the 16-bit width must NOT overrun: the two bytes after the
	 * 16-bit field (d+0x12..0x13) stay untouched. A 16->32 misapplication
	 * would write ddelta's high half here and fail this check. */
	chk_u(*(u16 *)(d + 0x12) == 0, "R_POS 16 width (no overrun)", *(u16 *)(d + 0x12), 0);
	/* R_POS 32-bit, symndx=3 (symbol 0, a .data export): += sdelta(.data) =
	 * ddelta (the symbol path, not the delta path) */
	chk_u(*(u32 *)(d + 0x14) == (u32)m.ddelta, "R_POS 32 sym(.data export)", *(u32 *)(d + 0x14),
		(u32)m.ddelta);

	if (fails) {
		eprintf("xcoff32-reloc: %d check(s) failed\n", fails);
		return 1;
	}
	eprintf("xcoff32-reloc: PASS (all checks)\n");
	return 0;
}
