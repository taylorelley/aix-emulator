#!/usr/bin/env python3
"""Check that functions and extern variables declared by the headers exist in
the AIX libraries.

    declcheck.py --sysroot SYSROOT [--headers a.h,b.h] [--libs DIR] [--out TSV]

Collects every non-inline extern function declared by each header (clang JSON
AST), then looks each name up in the export lists of sysroot/libs/*/*.exports
and the globals defined by static members (sysroot/libs/*/*.c, via nm after
mksysroot), plus libm when present. Prints per-header counts and writes rows
"header<TAB>function<TAB>where" (where = archive(member) or MISSING).
"""
import argparse
import glob
import json
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TARGET = 'powerpc64-ibm-aix'


def provided():
    have = {}
    for exp in glob.glob(os.path.join(ROOT, 'sysroot/libs/*/*.exports')):
        archive = os.path.basename(os.path.dirname(exp))
        member = os.path.basename(exp)[:-len('.exports')]
        for line in open(exp):
            line = line.split('#', 1)[0].split()
            if line:
                have.setdefault(line[0], f'{archive}({member})')
    nm = os.path.join(ROOT, 'build/toolchain/bin/powerpc-ibm-aix7.2-nm')
    for lib in glob.glob(os.path.join(ROOT, 'build/sysroot/usr/lib/*.a')):
        r = subprocess.run([nm, '--defined-only', lib], capture_output=True, text=True)
        member = None
        for line in r.stdout.splitlines():
            if line.endswith(':'):
                member = line[:-1]
                continue
            p = line.split()
            if len(p) == 3 and p[1] in 'TDWV' and not p[2].startswith('.'):
                have.setdefault(p[2], f'{os.path.basename(lib)}({member}) static')
    return have


DEFS = ['-D_ALL_SOURCE']


def declared(sysroot, header):
    r = subprocess.run(['clang', f'--target={TARGET}', f'-isysroot{sysroot}', *DEFS, '-w',
                        '-fsyntax-only', '-Xclang', '-ast-dump=json', '-x', 'c', '-'],
                       input=f'#include <{header}>\n', capture_output=True, text=True)
    if r.returncode != 0:
        return None, r.stderr.strip().splitlines()[0] if r.stderr else 'error'
    names, cur, root = set(), '', os.path.realpath(sysroot)
    for node in json.loads(r.stdout).get('inner', []):
        loc = node.get('loc', {})
        loc = loc.get('expansionLoc', loc)
        if loc.get('file'):            # clang only emits "file" when it changes
            cur = loc['file']
        kind = node.get('kind')
        if kind == 'VarDecl':
            if node.get('storageClass') != 'extern':
                continue             # extern objects only (e.g. program_invocation_name)
        elif kind != 'FunctionDecl' or node.get('isImplicit'):
            continue
        if node.get('storageClass') == 'static' or node.get('inline'):
            continue
        if cur and os.path.realpath(cur).startswith(root):
            names.add(node['name'])
    return names, None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--sysroot', required=True)
    ap.add_argument('--headers')
    ap.add_argument('--out')
    ap.add_argument('--default-features', action='store_true',
                    help='compile without -D_ALL_SOURCE (what most programs see)')
    a = ap.parse_args()
    if a.default_features:
        DEFS.clear()
    inc = os.path.join(a.sysroot, 'usr/include')
    headers = a.headers.split(',') if a.headers else sorted(
        os.path.relpath(os.path.join(d, f), inc) for d, _, fs in os.walk(inc)
        for f in fs if f.endswith('.h') and '/bits' not in d and not d.endswith('bits'))
    have = provided()
    seen, rows = set(), []
    for h in headers:
        names, err = declared(a.sysroot, h)
        if names is None:
            rows.append((h, '*', f'COMPILE-ERROR {err}'))
            continue
        for n in sorted(names - seen):
            seen.add(n)
            rows.append((h, n, have.get(n, 'MISSING')))
    missing = [r for r in rows if r[2] == 'MISSING']
    errors = [r for r in rows if r[2].startswith('COMPILE-ERROR')]
    out = open(a.out, 'w') if a.out else sys.stdout
    for r in rows:
        out.write('\t'.join(r) + '\n')
    print(f'functions: {len(seen)} declared, {len(seen) - len(missing)} provided, '
          f'{len(missing)} missing; {len(errors)} headers failed to compile', file=sys.stderr)


if __name__ == '__main__':
    main()
