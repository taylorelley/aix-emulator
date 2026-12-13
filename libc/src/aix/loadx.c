/* aixlibc: __loadx — the loader internal (missing-exports plan,
 * Task 4 / wave 3, step 1).
 *
 * What it is: the usage analysis (§3.2 item 7) groups load/loadbind/
 * __loadx as the loader family "used by chfs64/logredo64/kdb_64";
 * measured on the importers' loader sections, `load' is imported by
 * chfs64/logredo64/kdb_64 and `loadbind' by kdb_64 — __loadx itself
 * has no measured importer in private/ (it is not among the 77
 * imported names). It is declared in no header (an AIX libc internal;
 * AIX's export list classes it SV — a function class, storage class 8
 * in the XCOFF numbering this repo's tools use). The "x" suffix marks
 * it as a loader-API variant in the load/loadbind family.
 *
 * M2 relationship (merge note): load/loadbind are PROVIDED by M2's
 * loader work (PR #4) and the plan's Global Constraints forbid
 * re-implementing them here; __loadx rides with that family. M2's
 * loader API is NOT on this branch, so per the plan this file is a
 * stub, and if M2's merge lands a real __loadx (or retires the name),
 * this stub is superseded — delete it then. TODO #4 allows ENOSYS
 * stubs for undocumented internals; *(assumed)*: the error convention
 * is -1 with errno ENOSYS (the wave-1 _B1_load convention), and the
 * signature is a guess-free `void' — the stub ignores whatever a
 * caller passes (PPC64 argument registers).
 *
 * Export-class note: AIX classes __loadx SV; our build exports by
 * name and the linker classes the defined function DS. Name-based
 * resolution (aixemu and the AIX loader both match exports by name
 * for module imports) is unaffected; if M2's loader work re-exports
 * kernel-side names with exact classes, that is the place to settle
 * it.
 */
#include <errno.h>

/* Declared in no header (loader internal; signature *(assumed)*). */
int __loadx(void);

int __loadx(void)
{
	errno = ENOSYS;
	return -1;
}
