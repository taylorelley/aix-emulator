/* aixlibc: the mini-loader core (docs/abi/aixlibc.md § Loader interface).
 *
 * aixlibc loads XCOFF modules itself: open the file, extract the archive
 * member, map it, apply loader-section relocations, build the symbol
 * table, and run the module's __rtinit init entries. The system loader's
 * entries are not used (probe evidence: loader region read-only, r2-
 * writing prologues; /unix kload poisons the process -- the Ruling in
 * docs/abi/aixlibc.md). One implementation for both platforms: file and
 * memory access go through the kernel-call boundary (kernel.h) only.
 *
 * These are NOT AIX interfaces: they are the private core that the public
 * dlopen/load family (Task 2) wraps, listed in libc/private.exports.
 *
 * Contracts (oracle: kloader-dl, real AIX 7.2 TL4 SP2 -- recorded in
 * docs/abi/aixlibc.md):
 *  - open returns a small-integer handle (> 0) or -errno; errno is set
 *    on failure and NEVER cleared on success (the oracle's loader calls
 *    leave errno untouched on success).
 *  - ENOENT: the file or the archive member does not exist.
 *  - EACCES: the path is not an archive / not a 64-bit XCOFF module
 *    (bad magic), or the file cannot be read.
 *  - EINVAL: bogus handle, or a structurally broken module.
 *  - Handles are slots in a private table; a closed slot may be reused
 *    by a later open -- VERIFIED on the VM (kmodref probe under LIBPATH,
 *    AIX 7.2 TL4 SP2: dlopen-after-close reused the handle; docs/abi/
 *    aixlibc.md § Implementation status; m2-vm-results.md). The oracle
 *    only pins "new handle per dlopen call" and EINVAL for bogus handles.
 */
#ifndef AIXLIBC_LOADER_H
#define AIXLIBC_LOADER_H

/* Open "path" or "path/archive.a(member)" (member syntax per the
 * oracle's RTLD_MEMBER loads). Maps the member image (*img_out receives
 * its base; NULL is accepted), applies relocations, builds the symbol
 * table and runs the module's init entries. Returns the handle or
 * -errno. */
long __aix_loader_open(const char *spec, void **img_out);

/* Value of the module's exported symbol "name" (runtime address), or 0.
 * 0 also for a bogus handle (errno EINVAL). */
void *__aix_loader_sym(long handle, const char *name);

/* Fill an ld_info-style record in buf (the caller's buffer must hold
 * sizeof(struct aix_loader_info) + strlen(filename) + 1 bytes; the
 * filename is appended). For loadquery (Task 2 chains the records).
 * Returns 0, or -EINVAL (errno EINVAL) for a bogus handle. */
struct aix_loader_info {
	unsigned int li_next;      /* ldinfo_next: 0 (a single record) */
	unsigned int li_flags;     /* ldinfo_flags: 0 */
	int li_fd;                 /* ldinfo_fd: -1 (no descriptor kept) */
	void *li_textorg;          /* mapped text base */
	unsigned long li_textsize;
	void *li_dataorg;          /* mapped data base (load()'s return) */
	unsigned long li_datasize; /* data + bss */
	char li_filename[1];       /* NUL-terminated module file name */
};
int __aix_loader_info(long handle, char *buf);

/* Free the handle slot and drop its module reference. The module's
 * fini entries run, and it is unmapped, only when its LAST reference
 * goes (other handles, a load() reference held by the table, or a
 * parent's dependency reference keep it live) -- VERIFIED on the VM:
 * kmodref probe under LIBPATH, AIX 7.2 TL4 SP2, dtor ran on the last
 * close; see docs/abi/aixlibc.md § Implementation status.
 * Returns 0, or -EINVAL (errno EINVAL) for a bogus handle. */
int __aix_loader_close(long handle);

/* The module's data base (the oracle's load() return value), or 0 with
 * errno EINVAL for a bogus handle. */
long __aix_loader_data_base(long handle);

/* ---- internal helpers for the public API layer (same module) ---- */

/* Open WITHOUT member extraction: the whole spec is the file name
 * (load() without L_LOADMEMBER -- the oracle's flags 0..0x80 case,
 * where "archive(member)" is treated as a file name and fails ENOENT). */
long __aix_loader_open_plain(const char *spec, void **img_out);

/* Nonzero when the handle is a live module. */
int __aix_loader_live(long handle);

/* Drop a handle slot WITHOUT releasing the module reference (load():
 * no handle is handed out; the module's reference belongs to the module
 * table -- unload is a no-op by contract, so it is never dropped). */
void __aix_loader_slot_drop(long handle);

#endif