/* aixlibc: wave 1 quick-win exports (missing-exports plan, Task 0).
 *
 * rpmatch, the errno/signal string tables and the _B1_load stub: the three
 * families that unblock 15 IBM 64-bit programs (usage analysis §3.2).
 *
 * Facts used here:
 * - rpmatch is not POSIX (man-pages: STANDARDS None; HISTORY GNU,
 *   FreeBSD, AIX): a response beginning "y"/"Y" returns 1, "n"/"N"
 *   returns 0, anything else -1. *(assumed)*: de-facto (glibc/AIX)
 *   first-character semantics; AIX's exact acceptance set is unrecorded.
 * - errno numbers are the AIX facts (sysroot/abi/macros.facts): EPERM 1 ...
 *   EOVERFLOW 127. The errno strings are the public AIX/BSD ones
 *   *(assumed)*: not recorded as facts yet; a VM probe can tighten them.
 * - Signal numbers are the AIX facts too (SIGHUP 1 ... SIGVTALRM 34);
 *   sys_siglist strings are the standard BSD-style set *(assumed)*.
 * - sys_errlist/sys_nerr/sys_siglist are RW data exports in AIX's
 *   libc.a(shr_64.o) (sysroot/libs/libc.a/shr_64.o.exports), so they are
 *   plain writable data here too; build.sh derives the export class from
 *   the symbol.
 * - _B1_load is an undocumented internal (the batch/cron job loader; no
 *   header declares it). TODO #4 allows ENOSYS stubs for undocumented
 *   internals; *(assumed)*: returns -1 and sets ENOSYS.
 */
#include <errno.h>

/* ---- rpmatch: de-facto (glibc/AIX) yes/no response parsing ---- */
int rpmatch(const char *s)
{
	if (!s)
		return -1;
	switch (*s) {
	case 'y': case 'Y':
		return 1;
	case 'n': case 'N':
		return 0;
	}
	return -1;
}

/* ---- errno strings: sys_errlist / sys_nerr ----
 * Indexed by the AIX errno value (macros.facts). Entries for errnos AIX
 * does not define, and slot 0, carry fallback strings so that a program
 * printing sys_errlist[err] never dereferences NULL. The table has one
 * slot per errno value 0..127 (the highest AIX errno, EOVERFLOW);
 * sys_nerr is the highest valid index, so the common `err <= sys_nerr'
 * bounds check never reads past the table. */
char *sys_errlist[128] = {
	[0] = "No error information",
	[1] = "Not owner",
	[2] = "No such file or directory",
	[3] = "No such process",
	[4] = "Interrupted system call",
	[5] = "I/O error",
	[6] = "No such device or address",
	[7] = "Argument list too long",
	[8] = "Exec format error",
	[9] = "Bad file number",
	[10] = "No child processes",
	[11] = "Try again",
	[12] = "Out of memory",
	[13] = "Permission denied",
	[14] = "Bad address",
	[15] = "Block device required",
	[16] = "Device busy",
	[17] = "File exists",
	[18] = "Cross-device link",
	[19] = "No such device",
	[20] = "Not a directory",
	[21] = "Is a directory",
	[22] = "Invalid argument",
	[23] = "Too many open files in system",
	[24] = "Too many open files",
	[25] = "Inappropriate ioctl for device",
	[26] = "Text file busy",
	[27] = "File too large",
	[28] = "No space left on device",
	[29] = "Illegal seek",
	[30] = "Read-only file system",
	[31] = "Too many links",
	[32] = "Broken pipe",
	[33] = "Math argument",
	[34] = "Math result not representable",
	[35] = "No message of desired type",
	[36] = "Identifier removed",
	[37] = "Channel number out of range",
	[38] = "Level 2 not synchronized",
	[39] = "Level 3 halted",
	[40] = "Level 3 reset",
	[41] = "Link number out of range",
	[42] = "Protocol driver not attached",
	[43] = "No CSI structure available",
	[44] = "Level 2 halted",
	[45] = "Resource deadlock avoided",
	[46] = "Unknown error",
	[47] = "Unknown error",
	[48] = "Unknown error",
	[49] = "No locks available",
	[50] = "Unknown error",
	[51] = "Unknown error",
	[52] = "Stale file handle",
	[53] = "Unknown error",
	[54] = "Unknown error",
	[55] = "Operation now in progress",
	[56] = "Operation already in progress",
	[57] = "Socket operation on non-socket",
	[58] = "Destination address required",
	[59] = "Message too long",
	[60] = "Protocol wrong type for socket",
	[61] = "Protocol not available",
	[62] = "Protocol not supported",
	[63] = "Socket type not supported",
	[64] = "Operation not supported",
	[65] = "Protocol family not supported",
	[66] = "Address family not supported by protocol",
	[67] = "Address already in use",
	[68] = "Cannot assign requested address",
	[69] = "Network is down",
	[70] = "Network is unreachable",
	[71] = "Network dropped connection on reset",
	[72] = "Software caused connection abort",
	[73] = "Connection reset by peer",
	[74] = "No buffer space available",
	[75] = "Transport endpoint is already connected",
	[76] = "Transport endpoint is not connected",
	[77] = "Cannot send after transport endpoint shutdown",
	[78] = "Connection timed out",
	[79] = "Connection refused",
	[80] = "Host is down",
	[81] = "No route to host",
	[82] = "System call interrupted",
	[83] = "Unknown error",
	[84] = "Too many users",
	[85] = "Too many levels of symbolic links",
	[86] = "File name too long",
	[87] = "Unknown error",
	[88] = "Disk quota exceeded",
	[89] = "Unknown error",
	[90] = "Unknown error",
	[91] = "Unknown error",
	[92] = "Unknown error",
	[93] = "Remote object",
	[94] = "State not recoverable",
	[95] = "Previous owner died",
	[96] = "Unknown error",
	[97] = "Unknown error",
	[98] = "Unknown error",
	[99] = "Unknown error",
	[100] = "Unknown error",
	[101] = "Unknown error",
	[102] = "Unknown error",
	[103] = "Unknown error",
	[104] = "Unknown error",
	[105] = "Unknown error",
	[106] = "Unknown error",
	[107] = "Unknown error",
	[108] = "Unknown error",
	[109] = "Function not implemented",
	[110] = "Unknown error",
	[111] = "Unknown error",
	[112] = "Unknown error",
	[113] = "Unknown error",
	[114] = "Unknown error",
	[115] = "Too many references: cannot splice",
	[116] = "Illegal byte sequence",
	[117] = "Operation canceled",
	[118] = "Out of streams resources",
	[119] = "Timer expired",
	[120] = "Bad message",
	[121] = "Protocol error",
	[122] = "No data available",
	[123] = "Device not a STREAM",
	[124] = "Operation not supported",
	[125] = "Multihop attempted",
	[126] = "Link has been severed",
	[127] = "Value too large for defined data type",
};
int sys_nerr = 127;

/* ---- signal strings: sys_siglist ----
 * Indexed by the AIX signal number (macros.facts: SIGHUP 1 ... SIGVTALRM
 * 34); sized to the headers' _NSIG (65) so a program scanning up to NSIG
 * never reads past the table. Slots without a defined signal carry a
 * fallback string. */
char *sys_siglist[65] = {
	[0] = "No signal",
	[1] = "Hangup",
	[2] = "Interrupt",
	[3] = "Quit",
	[4] = "Illegal instruction",
	[5] = "Trace/BPT trap",
	[6] = "Abort trap",
	[7] = "Unknown signal",
	[8] = "Floating point exception",
	[9] = "Killed",
	[10] = "Bus error",
	[11] = "Segmentation fault",
	[12] = "Bad system call",
	[13] = "Broken pipe",
	[14] = "Alarm clock",
	[15] = "Terminated",
	[16] = "Urgent I/O condition",
	[17] = "Stopped (signal)",
	[18] = "Stopped",
	[19] = "Continued",
	[20] = "Child exited",
	[21] = "Stopped (tty input)",
	[22] = "Stopped (tty output)",
	[23] = "I/O possible",
	[24] = "Cputime limit exceeded",
	[25] = "Filesize limit exceeded",
	[26] = "Unknown signal",
	[27] = "Unknown signal",
	[28] = "Window changed",
	[29] = "Power-fail-to-boot",
	[30] = "User defined signal 1",
	[31] = "User defined signal 2",
	[32] = "Profiling timer expired",
	[33] = "Unknown signal",
	[34] = "Virtual timer expired",
	[35] = "Unknown signal",
	[36] = "Unknown signal",
	[37] = "Unknown signal",
	[38] = "Unknown signal",
	[39] = "Unknown signal",
	[40] = "Unknown signal",
	[41] = "Unknown signal",
	[42] = "Unknown signal",
	[43] = "Unknown signal",
	[44] = "Unknown signal",
	[45] = "Unknown signal",
	[46] = "Unknown signal",
	[47] = "Unknown signal",
	[48] = "Unknown signal",
	[49] = "Unknown signal",
	[50] = "Unknown signal",
	[51] = "Unknown signal",
	[52] = "Unknown signal",
	[53] = "Unknown signal",
	[54] = "Unknown signal",
	[55] = "Unknown signal",
	[56] = "Unknown signal",
	[57] = "Unknown signal",
	[58] = "Unknown signal",
	[59] = "Unknown signal",
	[60] = "Unknown signal",
	[61] = "Unknown signal",
	[62] = "Unknown signal",
	[63] = "Unknown signal",
	[64] = "Unknown signal",
};

/* ---- _B1_load: batch/cron job loader stub (undocumented internal) ---- */
int _B1_load(void)
{
	errno = ENOSYS;
	return -1;
}
