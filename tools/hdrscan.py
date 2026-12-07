#!/usr/bin/env python3
"""Compare integer macro values between two AIX header trees, header by header.

    hdrscan.py --ref SYSROOT --test SYSROOT [--headers h1.h,sys/h2.h] [--out TSV]

For each header that exists in both trees, list every object-like macro either
side defines (clang -dM), keep those whose body looks like an integer constant
expression and has integer type (__builtin_classify_type 1-4), and measure
its value through clang (assembly output, as in
abicheck.py). Output rows: header, name, ref value, test value, status, where
status is same | DIFF | ref-only | test-only. Values only; no header text is
copied. Both sides compile with -D_ALL_SOURCE for maximal exposure.
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import clangvals  # noqa: E402

TARGET = 'powerpc64-ibm-aix'
DEFS = ['-D_ALL_SOURCE']
INT_BODY = re.compile(r'^[\w\s()+\-*/%<>|&^~!?:,.]*$')
NUM = re.compile(r'\b\d')
SENTINEL = -0x5A5A5A5A5A5A5A5


def clang(args, **kw):
    return subprocess.run(['clang', f'--target={TARGET}', '-w', *DEFS, *args],
                          capture_output=True, text=True, **kw)


def macros(sysroot, header):
    r = clang([f'-isysroot{sysroot}', '-E', '-dM', '-x', 'c', '-'], input=f'#include <{header}>\n')
    if r.returncode != 0:
        return None
    out = {}
    for line in r.stdout.splitlines():
        m = re.match(r'#define (\w+) (.+)$', line)
        if m and not m.group(1).startswith('__') and INT_BODY.match(m.group(2)) and NUM.search(m.group(2)):
            out[m.group(1)] = m.group(2)
    return out


def values(sysroot, header, names, work, expr='(long long)({n})'):
    """Measure names; bisect around compile errors (non-integer bodies)."""
    def attempt(batch):
        src = os.path.join(work, 'v.c')
        body = [f'#include <{header}>', 'long long __abicheck[] = {']
        for n in batch:
            body += [f'#ifdef {n}', expr.format(n=n) + ',', '#else', f'{SENTINEL}LL,', '#endif']
        body.append('};')
        open(src, 'w').write('\n'.join(body) + '\n')
        r = clang([f'-isysroot{sysroot}', '-S', '-O0', src, '-o', src + '.s'])
        if r.returncode != 0:
            return None
        vals = clangvals.read_values(src + '.s', len(batch))
        return vals

    out = {}

    def solve(batch):
        if not batch:
            return
        vals = attempt(batch)
        if vals is not None:
            for n, v in zip(batch, vals):
                out[n] = None if v == SENTINEL else v
        elif len(batch) == 1:
            out[batch[0]] = None
        else:
            mid = len(batch) // 2
            solve(batch[:mid])
            solve(batch[mid:])
    solve(sorted(names))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--ref', required=True)
    ap.add_argument('--test', required=True)
    ap.add_argument('--headers')
    ap.add_argument('--out')
    a = ap.parse_args()

    tinc = os.path.join(a.test, 'usr/include')
    if a.headers:
        headers = a.headers.split(',')
    else:
        headers = sorted(os.path.relpath(os.path.join(d, f), tinc)
                         for d, _, fs in os.walk(tinc) for f in fs
                         if f.endswith('.h') and '/bits' not in d and not d.endswith('bits'))
    rows, stats = [], {'same': 0, 'DIFF': 0, 'ref-only': 0, 'test-only': 0}
    with tempfile.TemporaryDirectory(prefix='hdrscan.') as work:
        for h in headers:
            if not os.path.exists(os.path.join(a.ref, 'usr/include', h)):
                continue
            rm, tm = macros(a.ref, h), macros(a.test, h)
            if rm is None or tm is None:
                rows.append((h, '*', '', '', 'ref-compile-error' if rm is None else 'test-compile-error'))
                continue
            names = set(rm) | set(tm)
            rv, tv = values(a.ref, h, names, work), values(a.test, h, names, work)
            # Keep integer-typed macros only: (long long) would silently truncate
            # floats/complex (e.g. _Complex_I -> 0) and pointers (SIG_IGN).
            cls = '(long long)__builtin_classify_type({n})'
            rc, tc = values(a.ref, h, names, work, cls), values(a.test, h, names, work, cls)
            for n in names:
                if rc.get(n) not in (None, 1, 2, 3, 4):
                    rv[n] = None
                if tc.get(n) not in (None, 1, 2, 3, 4):
                    tv[n] = None
            for n in sorted(names):
                r, t = rv.get(n), tv.get(n)
                if r is None and t is None:
                    continue
                st = ('same' if r == t else 'DIFF') if r is not None and t is not None else \
                     ('ref-only' if r is not None else 'test-only')
                stats[st] += 1
                rows.append((h, n, '' if r is None else str(r), '' if t is None else str(t), st))
            print(f'{h}: {sum(1 for x in rows if x[0] == h)} macros', file=sys.stderr)
    out = open(a.out, 'w') if a.out else sys.stdout
    out.write('header\tname\tref\ttest\tstatus\n')
    for row in rows:
        out.write('\t'.join(row) + '\n')
    print(' '.join(f'{k}={v}' for k, v in stats.items()), file=sys.stderr)


if __name__ == '__main__':
    main()
