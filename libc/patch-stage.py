#!/usr/bin/env python3
"""Adapt the staged musl sources to aixlibc's renamed stdio (build.sh).

    patch-stage.py STAGE RENAME_H

musl's stdio_impl.h defines fast-path macros feof/ferror/getc_unlocked/
putc_unlocked; they become __m_* macros so the renames reach them. Source
files that #undef a renamed name (to define it) get the rename back.
Idempotent."""
import os
import re
import sys

stage, rename_h = sys.argv[1:3]
names = set(re.findall(r'#define (\w+) __m_', open(rename_h).read()))

impl = os.path.join(stage, 'src/internal/stdio_impl.h')
s = open(impl).read()
for n in ('feof', 'ferror', 'getc_unlocked', 'putc_unlocked'):
    s = s.replace(f'#define {n}(', f'#define __m_{n}(')
open(impl, 'w').write(s)

# weak_alias must see renamed names: stringify after expansion.
feat = os.path.join(stage, 'src/include/features.h')
s = open(feat).read()
s = s.replace('__alias__(#old)', '__alias__(__aix_xstr(old))')
s = s.replace('#define weak_alias', '#define __aix_str(x) #x\n#define __aix_xstr(x) __aix_str(x)\n#define weak_alias', 1)
open(feat, 'w').write(s)

# Exact source edits for AIX layouts and numbering (file, old, new).
EDITS = [
    # regex_t: AIX has no __opaque; the compiled pattern goes in re_comp.
    ('src/regex/tre.h', '#define TRE_REGEX_T_FIELD __opaque', '#define TRE_REGEX_T_FIELD re_comp'),
    # struct tm: AIX has no tm_gmtoff/tm_zone; zone data stays local, and
    # strftime derives %z/%Z/%s from tm_isdst (aix/time.c).
    ('src/time/mktime.c', '\tstruct tm new;\n', '\tstruct tm new;\n\tlong gmtoff; const char *zone;\n'),
    ('src/time/mktime.c', 'new.__tm_gmtoff', 'gmtoff'),
    ('src/time/mktime.c', '&new.__tm_zone', '&zone'),
    ('src/time/localtime_r.c', '\t__secs_to_zone(*t, 0, &tm->tm_isdst, &tm->__tm_gmtoff, 0, &tm->__tm_zone);\n\tif (__secs_to_tm((long long)*t + tm->__tm_gmtoff, tm) < 0) {',
     '\tlong gmtoff; const char *zone;\n\t__secs_to_zone(*t, 0, &tm->tm_isdst, &gmtoff, 0, &zone);\n\tif (__secs_to_tm((long long)*t + gmtoff, tm) < 0) {'),
    ('src/time/gmtime_r.c', '\ttm->__tm_gmtoff = 0;\n\ttm->__tm_zone = __utc;\n', ''),
    ('src/time/timegm.c', '\ttm->__tm_gmtoff = 0;\n\ttm->__tm_zone = __utc;\n', ''),
    ('src/time/strptime.c', 'tm->__tm_gmtoff', 'gmtoff'),
    ('src/time/strptime.c', 'int i, w, neg,', 'long gmtoff; int i, w, neg,'),
    ('src/time/strftime.c', 'tm->__tm_gmtoff', '__aix_tm_gmtoff(tm)'),
    ('src/time/strftime.c', '#include "time_impl.h"', '#include "time_impl.h"\nlong __aix_tm_gmtoff(const struct tm *);'),
    ('src/time/__tz.c', '\tconst void *p = tm->__tm_zone;\n', '\tconst void *p = __tzname[tm->tm_isdst > 0];\n'),
    ('src/time/__tz.c', 'const char *__tm_to_tzname(', '''long __aix_tm_gmtoff(const struct tm *tm)
{
	LOCK(lock);
	do_tzset();
	long r = tm->tm_isdst > 0 ? -dst_off : -__timezone;
	UNLOCK(lock);
	return r;
}

const char *__tm_to_tzname('''),
    # Locale categories: AIX numbers them COLLATE 0, CTYPE 1, MONETARY 2,
    # NUMERIC 3, TIME 4, MESSAGES 5, and LC_ALL is -1; masks are not 1<<cat.
    ('src/locale/setlocale.c', 'static char buf[LC_ALL*', 'static char buf[6*'),
    ('src/locale/setlocale.c', 'if ((unsigned)cat > LC_ALL) return 0;', 'if (cat != LC_ALL && (unsigned)cat > 5) return 0;'),
    ('src/locale/setlocale.c', 'i<LC_ALL', 'i<6'),
    ('src/locale/setlocale.c', 'same==LC_ALL', 'same==6'),
    ('src/locale/newlocale.c', 'i<LC_ALL', 'i<6'),
    ('src/locale/newlocale.c', '(mask & (1<<i))', '(mask & __aix_lc_mask[i])'),
    ('src/locale/newlocale.c', '#include "lock.h"', '#include "lock.h"\nstatic const int __aix_lc_mask[6] = {LC_COLLATE_MASK, LC_CTYPE_MASK, LC_MONETARY_MASK, LC_NUMERIC_MASK, LC_TIME_MASK, LC_MESSAGES_MASK};'),
    ('src/locale/dcngettext.c', '(unsigned)category >= LC_ALL', '(unsigned)category >= 6'),
    ('src/locale/locale_map.c', '"LC_CTYPE",\n\t"LC_NUMERIC",\n\t"LC_TIME",\n\t"LC_COLLATE",\n\t"LC_MONETARY",\n\t"LC_MESSAGES",',
     '"LC_COLLATE",\n\t"LC_CTYPE",\n\t"LC_MONETARY",\n\t"LC_NUMERIC",\n\t"LC_TIME",\n\t"LC_MESSAGES",'),
    ('src/locale/dcngettext.c', '"LC_CTYPE",\n\t"LC_NUMERIC",\n\t"LC_TIME",\n\t"LC_COLLATE",\n\t"LC_MONETARY",\n\t"LC_MESSAGES",',
     '"LC_COLLATE",\n\t"LC_CTYPE",\n\t"LC_MONETARY",\n\t"LC_NUMERIC",\n\t"LC_TIME",\n\t"LC_MESSAGES",'),
    # AIX's struct dirent has no d_type: always "unknown" (glob then stats).
    ('src/regex/glob.c', 'de->d_type', '0'),
    # posix_spawnp's exec function travels in a global (AIX's attr has no slot).
    ('src/process/posix_spawnp.c', '\tspawnp_attr.__fn = (void *)__execvpe;\t\n\treturn posix_spawn(res, file, fa, &spawnp_attr, argv, envp);',
     '\textern int (*__aix_spawn_fn)();\n\t__aix_spawn_fn = (int (*)())__execvpe;\n\tint r = posix_spawn(res, file, fa, &spawnp_attr, argv, envp);\n\t__aix_spawn_fn = 0;\n\treturn r;'),
    ('src/process/posix_spawn.c', 'attr->__fn ? (int (*)())attr->__fn : execve;', '__aix_spawn_fn ? __aix_spawn_fn : execve;'),
    ('src/process/posix_spawn.c', 'struct args {', 'int (*__aix_spawn_fn)();\n\nstruct args {'),
    # posix_spawn: no CLONE_VM on AIX; a plain fork runs the same child code.
    ('src/process/posix_spawn.c', 'pid = __clone(child, stack+sizeof stack,\n\t\tCLONE_VM|CLONE_VFORK|SIGCHLD, &args);',
     'pid = fork();\n\tif (!pid) _exit(child(&args));\n\t(void)stack;'),
    # The default locale is single-byte C, as on AIX (musl defaults to C.UTF-8).
    ('src/locale/locale_map.c', '(val = "C.UTF-8");', '(val = "C");'),
    ('src/locale/locale_map.c', "if (val[0]=='.' || val[n]) val = \"C.UTF-8\";", "if (val[0]=='.' || val[n]) val = \"C\";"),
    # AIX struct statfs (sysroot/include-aix/structs/statfs.h): f_fsize is the
    # fundamental block size (musl's f_frsize), f_name_max the component name
    # length (musl's f_namelen), and there is no flags field.
    ('src/stat/statvfs.c', 'out->f_frsize = in->f_frsize ? in->f_frsize : in->f_bsize;',
     'out->f_frsize = in->f_fsize ? in->f_fsize : in->f_bsize;'),
    ('src/stat/statvfs.c', 'out->f_flag = in->f_flags;\n\tout->f_namemax = in->f_namelen;',
     'out->f_flag = 0;\n\tout->f_namemax = in->f_name_max;'),
    # AIX struct sysinfo has no memory fields and __lsysinfo is stubbed to
    # -ENOSYS (libc/src/aix/thread.c): the open libc cannot report physical
    # memory, so _SC_PHYS_PAGES/_SC_AVPHYS_PAGES are unsupported here.
    ('src/conf/sysconf.c',
     '\t\tunsigned long long mem;\n\t\tstruct sysinfo si;\n\t\t__lsysinfo(&si);\n'
     '\t\tif (!si.mem_unit) si.mem_unit = 1;\n\t\tif (name==_SC_PHYS_PAGES) mem = si.totalram;\n'
     '\t\telse mem = si.freeram + si.bufferram;\n\t\tmem *= si.mem_unit;\n\t\tmem /= PAGE_SIZE;\n'
     '\t\treturn (mem > LONG_MAX) ? LONG_MAX : mem;',
     '\t\t/* AIX: struct sysinfo has no memory fields; __lsysinfo is -ENOSYS. */\n'
     '\t\treturn -1;'),
    # AIX struct sysinfo has no load fields either: getloadavg is unsupported
    # here (AIX's own libc provides it); keep musl's n<=0 edge semantics.
    ('src/legacy/getloadavg.c',
     '\tstruct sysinfo si;\n\tif (n <= 0) return n ? -1 : 0;\n\tsysinfo(&si);\n'
     '\tif (n > 3) n = 3;\n\tfor (int i=0; i<n; i++)\n\t\ta[i] = 1.0/(1<<SI_LOAD_SHIFT) * si.loads[i];\n'
     '\treturn n;',
     '\tif (n <= 0) return n ? -1 : 0;\n\t(void)a;\n\treturn -1;'),
    # AIX struct ifreq (sysroot/include-aix/net/if.h) has no interface-index
    # field: AIX names interfaces (ifr_name), it has no ifr_ifindex/ifru_ivalue.
    # The Linux-flavored index<->name ioctls (SIOCGIFNAME/SIOCGIFINDEX) are not
    # expressible through the AIX ifreq, and AIX's own mapping is not
    # reproducible from the headers, so these are unsupported here (return the
    # failure value, as the sysconf/getloadavg stubs above). PROPOSAL, not
    # measured AIX behavior - flagged for review (Task 3, controller-ratified
    # patch-stage.py extension).
    ('src/network/if_indextoname.c',
     '\tstruct ifreq ifr;\n\tint fd, r;\n'
     '\n'
     '\tif ((fd = socket(AF_UNIX, SOCK_DGRAM|SOCK_CLOEXEC, 0)) < 0) return 0;\n'
     '\tifr.ifr_ifindex = index;\n'
     '\tr = ioctl(fd, SIOCGIFNAME, &ifr);\n'
     '\t__syscall(SYS_close, fd);\n'
     '\tif (r < 0) {\n'
     '\t\tif (errno == ENODEV) errno = ENXIO;\n'
     '\t\treturn 0;\n'
     '\t}\n'
     '\treturn strncpy(name, ifr.ifr_name, IF_NAMESIZE);',
     '\t/* AIX: struct ifreq has no interface-index field (no ifr_ifindex), so\n'
     '\t * an index->name lookup is not expressible through ifreq. Unsupported\n'
     '\t * here: report EOPNOTSUPP so a caller can tell "unsupported" from a\n'
     '\t * genuine lookup failure, and return the failure value (NULL). */\n'
     '\t(void)index;\n'
     '\t(void)name;\n'
     '\terrno = EOPNOTSUPP;\n'
     '\treturn 0;'),
    # if_nametoindex.c (unlike if_indextoname.c) does not include <errno.h>;
    # add it so the stub below can set errno.
    ('src/network/if_nametoindex.c',
     '#include <string.h>\n#include "syscall.h"',
     '#include <string.h>\n#include <errno.h>\n#include "syscall.h"'),
    ('src/network/if_nametoindex.c',
     '\tstruct ifreq ifr;\n\tint fd, r;\n'
     '\n'
     '\tif ((fd = socket(AF_UNIX, SOCK_DGRAM|SOCK_CLOEXEC, 0)) < 0) return 0;\n'
     '\tstrncpy(ifr.ifr_name, name, sizeof ifr.ifr_name);\n'
     '\tr = ioctl(fd, SIOCGIFINDEX, &ifr);\n'
     '\t__syscall(SYS_close, fd);\n'
     '\treturn r < 0 ? 0 : ifr.ifr_ifindex;',
     '\t/* AIX: struct ifreq has no interface-index field (no ifr_ifindex), so\n'
     '\t * a name->index lookup is not expressible through ifreq. Unsupported\n'
     '\t * here: report EOPNOTSUPP so a caller can tell "unsupported" from a\n'
     '\t * genuine lookup failure, and return the failure value (0). */\n'
     '\t(void)name;\n'
     '\terrno = EOPNOTSUPP;\n'
     '\treturn 0;'),
    # musl's ifaddrs.h (restored inside the libc build; getifaddrs.c is the only
    # staged source that includes it) does `#define ifa_dstaddr ifa_ifu.ifu_dstaddr`
    # for struct ifaddrs. That macro renames the `ifa_dstaddr` FIELD when the AIX
    # net/if.h struct ifaddr is parsed in the same TU. getifaddrs is dead code on
    # AIX (getifaddrs/freeifaddrs are not AIX exports); including net/if.h before
    # ifaddrs.h parses struct ifaddr before the macro exists. Mechanical include
    # reorder, no semantic change (Task 3, controller-approved 3rd consumer).
    # net/if.h's AIX alias `#define ifa_broadaddr ifa_dstaddr` is dropped
    # before ifaddrs.h, which defines ifa_broadaddr for struct ifaddrs.
    ('src/network/getifaddrs.c',
     '#include <ifaddrs.h>\n#include <syscall.h>\n#include <net/if.h>\n',
     '#include <net/if.h>\n#undef ifa_broadaddr\n#include <ifaddrs.h>\n#include <syscall.h>\n'),
]
# posix_spawn: AIX field names; AIX's file-actions object is a single pointer.
import glob
for p in glob.glob(os.path.join(stage, 'src/process/posix_spawn*.c')):
    s = open(p).read()
    for a, b in (('attr->__flags', 'attr->posix_attr_flags'), ('attr->__pgrp', 'attr->posix_attr_pgroup'),
                 ('attr->__mask', 'attr->posix_attr_sigmask'), ('attr->__def', 'attr->posix_attr_sigdefault'),
                 ('fa->__actions', '(*(void **)fa)')):
        s = s.replace(a, b)
    open(p, 'w').write(s)

for rel, old, new in EDITS:
    p = os.path.join(stage, rel)
    s = open(p).read()
    if old not in s:
        sys.exit(f'patch-stage: {rel}: text not found: {old[:60]!r}')
    open(p, 'w').write(s.replace(old, new))

for d, _, files in os.walk(os.path.join(stage, 'src')):
    for f in files:
        if not f.endswith('.c'):
            continue
        p = os.path.join(d, f)
        s = open(p).read()
        # (unless the file goes on to define its own macro of that name)
        t = re.sub(r'^#undef (\w+)\n(?!#define \1\()',
                   lambda m: (f'#undef {m[1]}\n#undef __m_{m[1]}\n#define {m[1]} __m_{m[1]}\n'
                              if m[1] in names else m[0]),
                   s, flags=re.M)
        # A function-like macro over a renamed name refers to the musl function.
        for n in names:
            if f'#define {n}(' in t:
                t = t.replace(f'({n})(', f'(__m_{n})(').replace(f': {n}((', f': __m_{n}((')
        # Weak aliases of static data crash clang's XCOFF writer; all of libc is
        # linked, so refer to the real definitions instead.
        t = re.sub(r'^static FILE \*volatile (dummy\w*) = 0;\n((?:weak_alias\(\1, \w+\);\n)+)',
                   lambda m: ''.join(f'extern FILE *volatile {a};\n'
                                     for a in re.findall(r', (\w+)\);', m[2])),
                   t, flags=re.M)
        if t != s:
            open(p, 'w').write(t)
