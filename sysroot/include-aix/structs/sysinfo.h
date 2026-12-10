/* struct ttystat: the AIX sys/iostat.h helper type embedded by struct sysinfo
 * (AIX sys/sysinfo.h includes sys/iostat.h; the open tree carries the helper
 * here so the sysinfo definition is self-contained). */
struct ttystat {
	long rawinch;
	long caninch;
	long rawoutch;
};

struct sysinfo {
	long cpu[4];
	long bread;
	long bwrite;
	long lread;
	long lwrite;
	long phread;
	long phwrite;
	long pswitch;
	long syscall;
	long sysread;
	long syswrite;
	long sysfork;
	long sysexec;
	long runque;
	long runocc;
	long swpque;
	long swpocc;
	long iget;
	long namei;
	long dirblk;
	long readch;
	long writech;
	long rcvint;
	long xmtint;
	long mdmint;
	struct ttystat ttystat;
	long msg;
	long sema;
	long ksched;
	long koverf;
	long kexit;
	long rbread;
	long rcread;
	long rbwrt;
	long rcwrt;
	long devintrs;
	long softintrs;
	long traps;
};