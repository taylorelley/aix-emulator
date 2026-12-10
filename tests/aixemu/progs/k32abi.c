/* M5 task 0: the 32-bit ABI measurement gate. Two verdicts, both bounded:
 *
 *  G  SV3264 kernel-call round-trip gate (ruling 2): a 32-bit program imports
 *     /unix kernel FUNCTIONS with the same "syscall3264" keyword the 64-bit
 *     libc/unix.imp uses and round-trips data through them: kwrite -> kread
 *     and kwritev -> kreadv over a pipe, plus a clean-failing kopen (ENOENT)
 *     and kread (EBADF). The survey (k32kcall) proved only the EBADF shape;
 *     this probe proves the call gate carries real data in both directions.
 *
 *  W  _system_TB_config element width (ruling 3): the array is read as 32-bit
 *     words AND as big-endian 64-bit pairs; (mftb + offset) * Xint / Xfrac is
 *     compared against clock_gettime(CLOCK_REALTIME) under both interpretations
 *     and the matching one is named (TB_u64 / TB_u32 / TB_inconclusive).
 *
 *  L  layout sanity against the VM's live libc/libpthreads: getpwnam/getgrnam
 *     fields read at the measured offsets, pthread object init/use/destroy on
 *     slab objects big enough for any measured size, sigset operations.
 *
 *  H  the sizeof values of the headers the probe was compiled against (kit
 *     build: the open headers' 32-bit interpretation; private build: the VM
 *     reference headers' -- these are the numbers sysroot/abi/abi32 holds).
 *
 * Runs unchanged as 32-bit or 64-bit; exit 0 = all gates pass, 1 = a gate
 * failed. Bounded, deterministic, no hangs. Both header sets are expected to
 * pass: the kit (open-header) build's OBS H lines show the open headers'
 * 32-bit sizes next to the private build's (the VM truth) -- the gap between
 * them is the M5 task 1+ worklist (docs/abi/abi32.md).
 *
 * Build (32-bit, host open toolchain; VM link with IBM ld):
 *   clang --target=powerpc-ibm-aix -O1 -c tests/aixemu/progs/k32abi.c \
 *       --sysroot=build/aixkit/sysroot -o k32abi.o
 *   # VM:  ld k32abi.o /usr/lib/crt0.o -o k32abi -lc -lpthreads \
 *   #         -bI:tests/aixemu/progs/k32abi.imp -blibpath:/usr/lib:/lib
 * Build (32-bit against the VM reference headers -- the layout oracle):
 *   clang --target=powerpc-ibm-aix -O1 -c tests/aixemu/progs/k32abi.c \
 *       --sysroot=private/sysroot -o k32abi-priv.o
 *   # VM link: same as above.
 * Build (64-bit comparison; the kit sysroot has no pthread members, so the
 * link happens on the VM too):
 *   build/aixkit/bin/aix-cc -O1 -c tests/aixemu/progs/k32abi.c -o k32abi64.o
 *   # VM:  ld -b64 k32abi64.o /usr/lib/crt0_64.o -o k32abi64 -lc -lpthreads \
 *   #         -bI:tests/aixemu/progs/k32abi.imp -blibpath:/usr/lib:/lib
 * Run: ./k32abi (VM). Expected: gate lines + "k32abi: PASS", exit 0. */
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <signal.h>
#include <pthread.h>
#include <unistd.h>
#include <stddef.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <pwd.h>
#include <grp.h>

/* The AIX reference headers declare _system_configuration as struct
 * _system_conf (sys/systemcfg.h); the open sysroot has no such header, so
 * the probe declares the raw bytes itself when systemcfg.h is absent. */
#if defined(__has_include)
#if __has_include(<sys/systemcfg.h>)
#include <sys/systemcfg.h>
#define K32_HAVE_SYSCFG 1
#endif
#endif
#ifndef K32_HAVE_SYSCFG
extern char _system_configuration[];
#endif

/* /unix kernel calls, imported with the syscall3264 keyword (k32abi.imp). */
extern long kread(int, void *, long);
extern long kwrite(int, const void *, long);
extern long kwritev(int, const struct iovec *, int);
extern long kreadv(int, struct iovec *, int);
extern long kopen(const char *, int, int);

/* Kernel data (/unix, class UA -- width-invariant per the survey k32cfg).
 * _system_configuration is declared above (struct form when sys/systemcfg.h
 * exists, raw bytes otherwise). */
extern unsigned int _system_TB_config[];

static int fails;

static const unsigned char *sysconf_bytes(void)
{
#ifdef K32_HAVE_SYSCFG
	return (const unsigned char *)&_system_configuration;
#else
	return (const unsigned char *)_system_configuration;
#endif
}

#define CHECK(cond, ...) do { \
	if (!(cond)) { fails++; printf("OBS FAIL "); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

static unsigned long long tb_now(void)
{
#ifdef __64BIT__
	unsigned long long v;
	__asm__ volatile("mftb %0" : "=r"(v));
	return v;
#else
	unsigned int hi, lo, hi2;
	__asm__ volatile("mftbu %0" : "=r"(hi));
	__asm__ volatile("mftb %0" : "=r"(lo));
	__asm__ volatile("mftbu %0" : "=r"(hi2));
	while (hi2 != hi) {
		hi = hi2;
		__asm__ volatile("mftb %0" : "=r"(lo));
		__asm__ volatile("mftbu %0" : "=r"(hi2));
	}
	return ((unsigned long long)hi << 32) | lo;
#endif
}

int main(void)
{
	/* No setvbuf(stdout, ...): the open sysroot's 32-bit FILE size is wrong
	 * (52 vs the measured 32 -- sysroot/abi/abi32/stdio-file.facts), so its
	 * stdout/stdin/stderr macros (&_iob[N]) index the real _iob with the
	 * wrong stride and setvbuf on the result corrupts/faults (measured:
	 * a kit-built 32-bit binary linking -lpthreads SIGSEGVs in setvbuf;
	 * printf itself is a plain libc call and does not reference _iob, so
	 * output stays buffered and flushes at exit). Removing this is M5
	 * task 1+ work (docs/abi/abi32.md). */

	/* G: SV3264 kernel-call round-trip. */
	{
		int fds[2];
		char msg[] = "k32abi-pipe-roundtrip\n";
		char buf[sizeof msg];
		const long n = (long)sizeof msg - 1;
		CHECK(pipe(fds) == 0, "pipe: %d", errno);
		errno = 0;
		long w = kwrite(fds[1], msg, n);
		printf("OBS G1 kwrite(pipe,msg,%ld) = %ld errno=%d\n", n, w, errno);
		CHECK(w == n, "kwrite returned %ld, want %ld", w, n);
		errno = 0;
		long r = kread(fds[0], buf, n);
		printf("OBS G1 kread(pipe,buf,%ld) = %ld errno=%d\n", n, r, errno);
		CHECK(r == n && memcmp(buf, msg, n) == 0, "kread round-trip mismatch");
		struct iovec wiov[2] = { { msg, 12 }, { msg + 12, n - 12 } };
		struct iovec riov[2] = { { buf, 12 }, { buf + 12, n - 12 } };
		errno = 0;
		long wv = kwritev(fds[1], wiov, 2);
		printf("OBS G2 kwritev(pipe,iov,2) = %ld errno=%d\n", wv, errno);
		CHECK(wv == n, "kwritev returned %ld, want %ld", wv, n);
		errno = 0;
		long rv = kreadv(fds[0], riov, 2);
		printf("OBS G2 kreadv(pipe,iov,2) = %ld errno=%d\n", rv, errno);
		CHECK(rv == n && memcmp(buf, msg, n) == 0, "kwritev/kreadv round-trip mismatch");
		close(fds[0]);
		close(fds[1]);
		/* Clean-failing calls: string argument (ENOENT) and bad fd (EBADF). */
		errno = 0;
		long ko = kopen("/tmp/aixkit/k32abi-no-such-file", 0 /* O_RDONLY */, 0);
		printf("OBS G3 kopen(missing,O_RDONLY,0) = %ld errno=%d\n", ko, errno);
		CHECK(ko == -1 && errno == ENOENT, "kopen: want -1/ENOENT, got %ld/%d", ko, errno);
		errno = 0;
		long kr = kread(-1, buf, 0);
		printf("OBS G3 kread(-1,buf,0) = %ld errno=%d\n", kr, errno);
		CHECK(kr == -1 && errno == EBADF, "kread(-1): want -1/EBADF, got %ld/%d", kr, errno);
	}

	/* W: _system_TB_config element width. */
	{
		const int *cfg = (const int *)sysconf_bytes();
		const unsigned int *tb = _system_TB_config;
		const unsigned long long off64 =
			((unsigned long long)tb[0] << 32) | tb[1];
		const unsigned long long off32 = tb[0];
		const unsigned long long xint = (unsigned int)cfg[116 / 4];
		const unsigned long long xfrac = (unsigned int)cfg[120 / 4];
		struct timespec ts;
		clock_gettime(CLOCK_REALTIME, &ts);
		const unsigned long long ref =
			(unsigned long long)ts.tv_sec * 1000000000ULL + (unsigned long long)ts.tv_nsec;
		const unsigned long long t = tb_now();
		printf("OBS W1 TB_config words 0..3: %x %x %x %x\n", tb[0], tb[1], tb[2], tb[3]);
		printf("OBS W1 Xint=%llu Xfrac=%llu mftb=%llu realtime=%llu\n",
		       xint, xfrac, t, ref);
		/* nanoseconds = (mftb + offset) * Xint / Xfrac (docs/abi/aixlibc.md). */
		double est64 = (double)(t + off64) * (double)xint / (double)xfrac;
		double est32 = (double)(t + off32) * (double)xint / (double)xfrac;
		double d64 = est64 - (double)ref;
		double d32 = est32 - (double)ref;
		if (d64 < 0) d64 = -d64;
		if (d32 < 0) d32 = -d32;
		printf("OBS W1 |est-realtime| u64-offset=%.0fns u32-offset=%.0fns\n", d64, d32);
		const char *verdict = d64 < 1.0e6 ? "TB_u64"
			: d32 < 1.0e6 ? "TB_u32" : "TB_inconclusive";
		printf("OBS W1 verdict: %s (elements are %s)\n", verdict,
		       strstr(verdict, "u64") ? "64-bit" : strstr(verdict, "u32") ? "32-bit"
		                                : "undetermined");
		CHECK(strcmp(verdict, "TB_inconclusive") != 0,
		      "TB_config width verdict inconclusive");
		/* Cross-check: words 2..3 as a 64-bit pair vs wall-clock seconds. */
		const unsigned long long w64 =
			((unsigned long long)tb[2] << 32) | tb[3];
		printf("OBS W2 TB_config[1] as u64 pair = %llu, time(NULL) = %ld\n",
		       w64, (long)time(0));
	}

	/* L: layouts against the VM's live libc/libpthreads. */
	{
		struct passwd *p = getpwnam("root");
		CHECK(p != 0, "getpwnam(root) failed");
		if (p) {
			printf("OBS L1 passwd: name=%s uid=%d gid=%d dir=%s shell=%s\n",
			       p->pw_name, (int)p->pw_uid, (int)p->pw_gid, p->pw_dir, p->pw_shell);
			CHECK(strcmp(p->pw_name, "root") == 0 && p->pw_uid == 0,
			      "passwd fields unreadable at the measured offsets");
		}
		struct group *g = getgrnam("system");
		CHECK(g != 0, "getgrnam(system) failed");
		if (g) {
			printf("OBS L1 group: name=%s gid=%d\n", g->gr_name, (int)g->gr_gid);
			CHECK(strcmp(g->gr_name, "system") == 0,
			      "group fields unreadable at the measured offsets");
		}
		/* pthread objects on 256-byte slabs: the largest measured 32-bit
		 * object is pthread_rwlock_t (208 bytes, sysroot/abi/abi32/
		 * alltypes.facts), so the operations below cannot corrupt the
		 * stack even when the headers this binary was compiled against
		 * understate the size -- the open sysroot's 64-bit-shaped
		 * headers do (mutex 32, cond 24, rwlock 40, once 36, spin 12
		 * at 32-bit, vs the measured 52/44/208/112/24); the OBS H
		 * lines expose that gap, and closing it is M5 task 1+ work.
		 * pthread_once is deliberately absent: its PTHREAD_ONCE_INIT
		 * is header-defined and cannot be trusted across header sets;
		 * its size (112) is a spec fact instead. */
		double ms[32], cs[32], rws[32], sps[32];
		pthread_mutex_t *m = (pthread_mutex_t *)ms;
		pthread_cond_t *c = (pthread_cond_t *)cs;
		pthread_rwlock_t *rw = (pthread_rwlock_t *)rws;
		pthread_spinlock_t *sp = (pthread_spinlock_t *)sps;
		int rc = pthread_mutex_init(m, 0);
		CHECK(rc == 0, "pthread_mutex_init: %d", rc);
		rc = pthread_mutex_lock(m);
		CHECK(rc == 0, "pthread_mutex_lock: %d", rc);
		rc = pthread_mutex_unlock(m);
		CHECK(rc == 0, "pthread_mutex_unlock: %d", rc);
		rc = pthread_mutex_destroy(m);
		CHECK(rc == 0, "pthread_mutex_destroy: %d", rc);
		rc = pthread_cond_init(c, 0);
		CHECK(rc == 0, "pthread_cond_init: %d", rc);
		rc = pthread_cond_broadcast(c);
		CHECK(rc == 0, "pthread_cond_broadcast: %d", rc);
		rc = pthread_cond_destroy(c);
		CHECK(rc == 0, "pthread_cond_destroy: %d", rc);
		rc = pthread_rwlock_init(rw, 0);
		CHECK(rc == 0, "pthread_rwlock_init: %d", rc);
		rc = pthread_rwlock_wrlock(rw);
		CHECK(rc == 0, "pthread_rwlock_wrlock: %d", rc);
		rc = pthread_rwlock_unlock(rw);
		CHECK(rc == 0, "pthread_rwlock_unlock: %d", rc);
		rc = pthread_rwlock_destroy(rw);
		CHECK(rc == 0, "pthread_rwlock_destroy: %d", rc);
		rc = pthread_spin_init(sp, 0);
		CHECK(rc == 0, "pthread_spin_init: %d", rc);
		rc = pthread_spin_lock(sp);
		CHECK(rc == 0, "pthread_spin_lock: %d", rc);
		rc = pthread_spin_unlock(sp);
		CHECK(rc == 0, "pthread_spin_unlock: %d", rc);
		rc = pthread_spin_destroy(sp);
		CHECK(rc == 0, "pthread_spin_destroy: %d", rc);
		sigset_t s;
		rc = sigemptyset(&s);
		CHECK(rc == 0, "sigemptyset: %d", rc);
		rc = sigaddset(&s, SIGUSR1);
		CHECK(rc == 0, "sigaddset: %d", rc);
		CHECK(sigismember(&s, SIGUSR1) == 1, "sigismember(USR1) after add");
		CHECK(sigismember(&s, SIGKILL) == 0, "sigismember(KILL) after empty+add(USR1)");
		rc = sigemptyset(&s);
		CHECK(rc == 0 && sigismember(&s, SIGUSR1) == 0, "sigemptyset did not clear");
		printf("OBS L2 pthread/sigset object operations: ok\n");
	}

	/* H: sizeof values of the headers this binary was compiled against. */
	{
		printf("OBS H sizeof: long=%zu void*=%zu off_t=%zu sigset_t=%zu FILE=%zu\n",
		       sizeof(long), sizeof(void *), sizeof(off_t), sizeof(sigset_t), sizeof(FILE));
		printf("OBS H        mutex=%zu cond=%zu rwlock=%zu once=%zu spin=%zu\n",
		       sizeof(pthread_mutex_t), sizeof(pthread_cond_t), sizeof(pthread_rwlock_t),
		       sizeof(pthread_once_t), sizeof(pthread_spinlock_t));
		printf("OBS H        passwd=%zu group=%zu stat=%zu wchar=%zu\n",
		       sizeof(struct passwd), sizeof(struct group),
		       sizeof(struct stat), sizeof(wchar_t));
	}

	printf("k32abi: %s\n", fails ? "FAIL" : "PASS");
	return fails ? 1 : 0;
}