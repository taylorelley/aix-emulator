#!/usr/bin/env python3
"""Compare struct layouts between two AIX header trees.

    structscan.py --ref SYSROOT --test SYSROOT [--headers a.h,b.h] [--out TSV]

Enumerates every named struct (and its fields) that the TEST headers define
(clang JSON AST), then measures sizeof/alignof/offsetof/field-size in both
trees through clang. Rows: header, struct, probe, ref, test, status
(same | DIFF | ref-missing | test-missing). Only numbers are compared.
"""
import argparse
import json
import os
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import clangvals  # noqa: E402

TARGET = 'powerpc64-ibm-aix'
DEFS = ['-D_ALL_SOURCE']


def clang(args, **kw):
    return subprocess.run(['clang', f'--target={TARGET}', '-w', *DEFS, *args],
                          capture_output=True, text=True, **kw)


def structs_in(sysroot, header):
    r = clang([f'-isysroot{sysroot}', '-fsyntax-only', '-Xclang', '-ast-dump=json', '-x', 'c', '-'],
              input=f'#include <{header}>\n')
    if r.returncode:
        return None
    out, cur, root = {}, '', os.path.realpath(sysroot)
    for node in json.loads(r.stdout).get('inner', []):
        loc = node.get('loc', {})
        loc = loc.get('expansionLoc', loc)
        if loc.get('file'):
            cur = loc['file']
        if node.get('kind') != 'RecordDecl' or node.get('tagUsed') != 'struct':
            continue
        if not node.get('name') or not node.get('completeDefinition'):
            continue
        if not os.path.realpath(cur).startswith(root):
            continue
        fields = [f['name'] for f in node.get('inner', [])
                  if f.get('kind') == 'FieldDecl' and f.get('name') and not f.get('isBitfield')]
        out[node['name']] = fields
    return out


def probes_for(name, fields):
    t = f'struct {name}'
    ps = [(f'sizeof {t}', f'sizeof({t})'), (f'alignof {t}', f'_Alignof({t})')]
    for f in fields:
        ps.append((f'offsetof {t} {f}', f'__builtin_offsetof({t}, {f})'))
        ps.append((f'size {t} {f}', f'sizeof(((({t} *)0)->{f}))'))
    return ps


def measure(sysroot, header, probes, work):
    def attempt(batch):
        src = os.path.join(work, 's.c')
        open(src, 'w').write(f'#include <{header}>\nlong long __abicheck[] = {{\n' +
                             ''.join(f'(long long)({e}),\n' for _, e in batch) + '};\n')
        r = clang([f'-isysroot{sysroot}', '-S', '-O0', src, '-o', src + '.s'])
        return clangvals.read_values(src + '.s', len(batch)) if r.returncode == 0 else None

    out = {}

    def solve(batch):
        if not batch:
            return
        v = attempt(batch)
        if v is not None:
            out.update({n: x for (n, _), x in zip(batch, v)})
        elif len(batch) == 1:
            out[batch[0][0]] = None
        else:
            solve(batch[:len(batch) // 2])
            solve(batch[len(batch) // 2:])
    solve(probes)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--ref', required=True)
    ap.add_argument('--test', required=True)
    ap.add_argument('--headers')
    ap.add_argument('--out')
    a = ap.parse_args()
    tinc = os.path.join(a.test, 'usr/include')
    headers = a.headers.split(',') if a.headers else sorted(
        os.path.relpath(os.path.join(d, f), tinc) for d, _, fs in os.walk(tinc)
        for f in fs if f.endswith('.h') and '/bits' not in d and not d.endswith('bits'))
    rows, seen = [], set()
    stats = {'same': 0, 'DIFF': 0, 'ref-missing': 0, 'test-missing': 0}
    with tempfile.TemporaryDirectory(prefix='structscan.') as work:
        for h in headers:
            if not os.path.exists(os.path.join(a.ref, 'usr/include', h)):
                continue
            ss = structs_in(a.test, h)
            if not ss:
                continue
            probes = [p for name, fields in ss.items() if name not in seen for p in probes_for(name, fields)]
            seen.update(ss)
            if not probes:
                continue
            rv, tv = measure(a.ref, h, probes, work), measure(a.test, h, probes, work)
            for n, _ in probes:
                r, t = rv.get(n), tv.get(n)
                st = ('same' if r == t else 'DIFF') if r is not None and t is not None else \
                     ('ref-missing' if r is None and t is not None else 'test-missing')
                if r is None and t is None:
                    continue
                stats[st] += 1
                rows.append((h, n.split()[2] if n.split()[1] == 'struct' else n, n,
                             '' if r is None else str(r), '' if t is None else str(t), st))
            print(f'{h}: {len(ss)} structs', file=sys.stderr)
    out = open(a.out, 'w') if a.out else sys.stdout
    out.write('header\tstruct\tprobe\tref\ttest\tstatus\n')
    for row in rows:
        out.write('\t'.join(row) + '\n')
    print(' '.join(f'{k}={v}' for k, v in stats.items()), file=sys.stderr)


if __name__ == '__main__':
    main()
