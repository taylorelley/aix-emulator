/* aixemu 32-bit XCOFF parse-path unit test.
 *
 * Builds a minimal XCOFF32 module by hand (every field encoded at the offsets
 * the M5 survey measured -- see .superagent/32bit-survey-report.md Area 3 and
 * the project's own tools/xcoffdump.py, the cross-check oracle), runs the real
 * loader parser (aixemu/xcoff.c, included here so the static parse() and struct
 * module are reachable) over it, and asserts the parser reads every measured
 * delta back correctly:
 *
 *   magic 0x01DF; 20-B filehdr; 40-B Scnhdr (vaddr/size/scnptr be32, flags);
 *   32-B loader header (8 x be32, symoff=32, no rldoff -- relocs sit after the
 *   symtab); 24-B sym entries with inline-or-strtab-offset names; 12-B loader
 *   relocs carrying the measured R_POS/R_NEG/R_REF/R_TOC/R_RBR_26 type set; and
 *   the 32-bit entry point (optional-header entry[4]).
 *
 * Built as a freestanding powerpc64-linux program and run under qemu-ppc64 by
 * xcoff32-parse.sh (the same target/runtime as the loader itself). It links the
 * real aixemu/rt.c for die/eprintf/xalloc/string helpers; kernel_resolve and
 * trace are stubbed here (parse() never calls them, but the rest of xcoff.c
 * references them).
 *
 * RED: against the 64-bit-only parser, parse() rejects magic 0x01DF and dies
 *      ("not a 64-bit XCOFF module") -- the test fails with exit 127.
 * GREEN: with the 32-bit parse path, parse() succeeds and every check passes.
 */
#include "sys.h"
#include "xcoff.c" /* unity build: the parser under test (static parse(), struct module) */

/* ---- stubs for xcoff.c references that parse() does not exercise ---- */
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
 *   0    filehdr (20 B):  magic 0x01DF, nscns 4, opthdr 72, f_flags E1
 *   20   optional header (72 B): entry[4] @ +16 = 0x20000110
 *   92   4 x Scnhdr (40 B): .text .data .bss .loader
 *   252  .text contents (0x40 B)
 *   316  .data contents (0x20 B)
 *   348  .loader section (230 B):
 *           +0   loader header (32 B = 8 x be32)
 *           +32  symbol table (4 x 24 B)          (symoff = 32)
 *           +128 relocation table (5 x 12 B)      (symoff + 24*nsyms)
 *           +188 import string table (18 B)       (impoff)
 *           +206 string table (24 B)              (stoff)
 */
#define FX_FILEHDR 0
#define FX_OPThdr  20
#define FX_SCN     92
#define FX_TEXT    252
#define FX_DATA    316
#define FX_LOADER  348
#define FX_SIZE    578

#define LDR_SYMS  32  /* symoff */
#define LDR_RELOC 128 /* symoff + 24*4 */
#define LDR_IMP   188
#define LDR_STR   206

static u8 fx[FX_SIZE];

/* Relocation table: encoded into the fixture and checked back (one source).
 * rtype = (rsize << 8) | type; the parser decodes type = rtype & 0xff and
 * bits = ((rtype >> 8) & 0x1f) + 1. The five entries cover the measured 32-bit
 * loader/section type set named in the survey: R_POS, R_NEG, R_REF, R_TOC,
 * R_RBR_26 (R_REF is the non-relocating reference; R_TOC/R_RBR_26 are the
 * 16-/26-bit forms). */
struct fxrel {
	u32 vaddr, symndx;
	u16 rtype, rsecnm;
};
static const struct fxrel rl[5] = {
	{ 0x20000100, 3, 0x1f00, 1 }, /* R_POS    (0x00), 32-bit, sym 3, .data */
	{ 0x20000104, 0, 0x1f01, 1 }, /* R_NEG    (0x01), 32-bit, absolute    */
	{ 0x20000108, 4, 0x000f, 1 }, /* R_REF    (0x0f), noop,    sym 4      */
	{ 0x2000010c, 5, 0x0f03, 1 }, /* R_TOC    (0x03), 16-bit, sym 5      */
	{ 0x10000100, 6, 0x191a, 0 }, /* R_RBR_26 (0x1a), 26-bit, sym 6, .text */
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
	pu16(FX_FILEHDR + 18, 0x0002);  /* f_flags: E1 (entry point present) */

	/* optional header: entry[4] at +16 */
	pu32(FX_OPThdr + 16, 0x20000110);

	/* section headers */
	pscn(FX_SCN + 0 * 40, ".text",   0x10000100, 0x40, FX_TEXT,   0x0020);
	pscn(FX_SCN + 1 * 40, ".data",   0x20000100, 0x20, FX_DATA,   0x0040);
	pscn(FX_SCN + 2 * 40, ".bss",    0x20000120, 0x10, 0,         0x0080);
	pscn(FX_SCN + 3 * 40, ".loader", 0x20000130, 230,  FX_LOADER, 0x1000);

	/* .loader header (8 x be32) */
	pu32(L + 0, 1);       /* l_version */
	pu32(L + 4, 4);       /* l_nsyms */
	pu32(L + 8, 5);       /* l_nreloc */
	pu32(L + 12, 18);     /* l_istlen */
	pu32(L + 16, 2);      /* l_nimpid */
	pu32(L + 20, LDR_IMP);/* l_impoff */
	pu32(L + 24, 24);     /* l_stlen */
	pu32(L + 28, LDR_STR);/* l_stoff */

	/* symbol table (24 B each) at symoff=32 */
	/* sym0: inline name "func_a", an export */
	pname(L + LDR_SYMS + 0 * 24 + 0, "func_a");
	pu32(L + LDR_SYMS + 0 * 24 + 8, 0x10);  /* n_value */
	pu16(L + LDR_SYMS + 0 * 24 + 12, 1);    /* n_scnum (.text) */
	fx[L + LDR_SYMS + 0 * 24 + 14] = 0x10;  /* n_smtype: L_EXPORT */
	fx[L + LDR_SYMS + 0 * 24 + 15] = 0x06;  /* n_sclas: GL */
	pu32(L + LDR_SYMS + 0 * 24 + 16, 0);    /* n_ifile */
	/* sym1: strtab-offset name (first 4 bytes zero), an import from //unix */
	pu32(L + LDR_SYMS + 1 * 24 + 0, 0);     /* zero marker -> offset form */
	pu32(L + LDR_SYMS + 1 * 24 + 4, 0);     /* strtab offset 0 */
	pu32(L + LDR_SYMS + 1 * 24 + 8, 0x20);  /* n_value */
	pu16(L + LDR_SYMS + 1 * 24 + 12, 1);    /* n_scnum */
	fx[L + LDR_SYMS + 1 * 24 + 14] = 0x40;  /* n_smtype: L_IMPORT */
	fx[L + LDR_SYMS + 1 * 24 + 15] = 0x04;  /* n_sclas: UA */
	pu32(L + LDR_SYMS + 1 * 24 + 16, 1);    /* n_ifile: id 1 */
	/* sym2: inline name "__start", the entry symbol */
	pname(L + LDR_SYMS + 2 * 24 + 0, "__start");
	pu32(L + LDR_SYMS + 2 * 24 + 8, 0x30);  /* n_value */
	pu16(L + LDR_SYMS + 2 * 24 + 12, 1);    /* n_scnum */
	fx[L + LDR_SYMS + 2 * 24 + 14] = 0x20;  /* n_smtype: L_ENTRY */
	fx[L + LDR_SYMS + 2 * 24 + 15] = 0x06;  /* n_sclas: GL */
	pu32(L + LDR_SYMS + 2 * 24 + 16, 0);    /* n_ifile */
	/* sym3: an EXACTLY-8-character inline name. XCOFF32 symbol names are an
	 * 8-byte field; a name of 8 or fewer characters is NUL-padded and the
	 * parser can point at it in place, but an exactly-8-char name fills the
	 * field with no NUL, so the parser must copy it out NUL-terminated
	 * (xcoff.c's `if (s[7])` branch). This is the case real modules hit --
	 * shr.o's loader symbols are 8-char csect names -- so the fixture covers
	 * it explicitly (the shorter "func_a"/"__start" take the in-place path).
	 * n_value's high byte is deliberately non-zero (0x12): the byte right
	 * after the 8-char name field. If the parser pointed at the name in place
	 * instead of copying it out, the "name" would run past 8 chars into
	 * n_value and the sym3.name check below would fail -- so this fixture
	 * genuinely pins the copy-out branch, not just its taken-path. */
	pname(L + LDR_SYMS + 3 * 24 + 0, "sym_8chr");
	pu32(L + LDR_SYMS + 3 * 24 + 8, 0x12345678); /* n_value (high byte non-zero) */
	pu16(L + LDR_SYMS + 3 * 24 + 12, 1);    /* n_scnum (.text) */
	fx[L + LDR_SYMS + 3 * 24 + 14] = 0x10;  /* n_smtype: L_EXPORT */
	fx[L + LDR_SYMS + 3 * 24 + 15] = 0x06;  /* n_sclas: GL */
	pu32(L + LDR_SYMS + 3 * 24 + 16, 0);    /* n_ifile */

	/* relocation table (12 B each) */
	for (int i = 0; i < 5; i++) {
		pu32(L + LDR_RELOC + i * 12 + 0, rl[i].vaddr);
		pu32(L + LDR_RELOC + i * 12 + 4, rl[i].symndx);
		pu16(L + LDR_RELOC + i * 12 + 8, rl[i].rtype);
		pu16(L + LDR_RELOC + i * 12 + 10, rl[i].rsecnm);
	}

	/* import string table: id0 = LIBPATH "/usr/lib", id1 = //unix */
	int p = L + LDR_IMP;
	pstr(p, "/usr/lib"); p += 9; /* path  */
	fx[p++] = 0;                 /* base "" */
	fx[p++] = 0;                 /* member "" */
	fx[p++] = 0;                 /* id1 path "" */
	pstr(p, "unix"); p += 5;     /* base "unix" */
	fx[p++] = 0;                 /* member "" */

	/* string table: sym1's long name (> 8 chars, so the offset form is used) */
	pstr(L + LDR_STR, "a_very_long_symbol_name");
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
static void chk_s(int ok, const char *what, const char *got, const char *want)
{
	if (!ok) {
		fails++;
		eprintf("FAIL %s: got '%s' want '%s'\n", what, got, want);
	}
}

int xcoff32_test_main(void)
{
	build_fixture();

	struct module m;
	memset(&m, 0, sizeof m);
	m.spec = "fixture32";
	m.img = fx;
	m.size = FX_SIZE;

	parse(&m); /* dies here under the 64-bit-only parser (RED) */

	/* sections */
	chk_u(m.nscns == 4, "nscns", m.nscns, 4);
	chk_u(m.text_vaddr == 0x10000100, "text_vaddr", m.text_vaddr, 0x10000100);
	chk_u(m.text_size == 0x40, "text_size", m.text_size, 0x40);
	chk_u(m.text_off == FX_TEXT, "text_off", m.text_off, FX_TEXT);
	chk_u(m.data_vaddr == 0x20000100, "data_vaddr", m.data_vaddr, 0x20000100);
	chk_u(m.data_size == 0x20, "data_size", m.data_size, 0x20);
	chk_u(m.data_off == FX_DATA, "data_off", m.data_off, FX_DATA);
	chk_u(m.bss_end == 0x20000130, "bss_end", m.bss_end, 0x20000130);

	/* 32-bit entry point (optional-header entry[4]) */
	chk_u(m.entry_desc == 0x20000110, "entry_desc", m.entry_desc, 0x20000110);

	/* loader-header counts */
	chk_u(m.nsyms == 4, "nsyms", m.nsyms, 4);
	chk_u(m.nreloc == 5, "nreloc", m.nreloc, 5);
	chk_u(m.nimp == 2, "nimp", m.nimp, 2);

	/* import string table (32-bit impoff = be32 @ +20) */
	chk_s(!strcmp(m.imp_path[0], "/usr/lib"), "imp_path[0]", m.imp_path[0], "/usr/lib");
	chk_s(!strcmp(m.imp_base[0], ""), "imp_base[0]", m.imp_base[0], "");
	chk_s(!strcmp(m.imp_path[1], ""), "imp_path[1]", m.imp_path[1], "");
	chk_s(!strcmp(m.imp_base[1], "unix"), "imp_base[1]", m.imp_base[1], "unix");
	chk_s(!strcmp(m.imp_mem[1], ""), "imp_mem[1]", m.imp_mem[1], "");

	/* symbols: inline name, strtab-offset name, entry symbol */
	chk_s(!strcmp(m.syms[0].name, "func_a"), "sym0.name", m.syms[0].name, "func_a");
	chk_u(m.syms[0].value == 0x10, "sym0.value", m.syms[0].value, 0x10);
	chk_u(m.syms[0].scnum == 1, "sym0.scnum", m.syms[0].scnum, 1);
	chk_u(m.syms[0].type == 0x10, "sym0.type (L_EXPORT)", m.syms[0].type, 0x10);
	chk_u(m.syms[0].cls == 0x06, "sym0.cls", m.syms[0].cls, 0x06);

	chk_s(!strcmp(m.syms[1].name, "a_very_long_symbol_name"), "sym1.name", m.syms[1].name,
		"a_very_long_symbol_name");
	chk_u(m.syms[1].value == 0x20, "sym1.value", m.syms[1].value, 0x20);
	chk_u(m.syms[1].type == 0x40, "sym1.type (L_IMPORT)", m.syms[1].type, 0x40);
	chk_u(m.syms[1].cls == 0x04, "sym1.cls", m.syms[1].cls, 0x04);
	chk_u(m.syms[1].ifile == 1, "sym1.ifile", m.syms[1].ifile, 1);

	chk_s(!strcmp(m.syms[2].name, "__start"), "sym2.name", m.syms[2].name, "__start");
	chk_u(m.syms[2].type == 0x20, "sym2.type (L_ENTRY)", m.syms[2].type, 0x20);

	/* sym3: the exactly-8-char inline name -- the xcoff.c `if (s[7])` copy-out
	 * branch (an 8-char name has no NUL in its field).shr.o's real loader
	 * symbols take this path. */
	chk_s(!strcmp(m.syms[3].name, "sym_8chr"), "sym3.name (8-char inline)", m.syms[3].name,
		"sym_8chr");
	chk_u(m.syms[3].value == 0x12345678, "sym3.value", m.syms[3].value, 0x12345678);
	chk_u(m.syms[3].type == 0x10, "sym3.type (L_EXPORT)", m.syms[3].type, 0x10);

	/* relocations: 12-B ldrel at symoff + 24*nsyms; the parser must place m.rel
	 * there and decode vaddr/symndx/rtype/rsecnm from each 12-byte entry. */
	for (int i = 0; i < 5; i++) {
		u8 *r = m.rel + 12 * i;
		chk_u(be32(r) == rl[i].vaddr, "reloc vaddr", be32(r), rl[i].vaddr);
		chk_u(be32(r + 4) == rl[i].symndx, "reloc symndx", be32(r + 4), rl[i].symndx);
		chk_u(be16(r + 8) == rl[i].rtype, "reloc rtype", be16(r + 8), rl[i].rtype);
		chk_u((i16)be16(r + 10) == (i16)rl[i].rsecnm, "reloc secnum", (i16)be16(r + 10),
			(i16)rl[i].rsecnm);
	}

	if (fails) {
		eprintf("xcoff32-parse: %d check(s) failed\n", fails);
		return 1;
	}
	eprintf("xcoff32-parse: PASS (all checks)\n");
	return 0;
}