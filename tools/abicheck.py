#!/usr/bin/env python3
"""ABI facts: measure type layouts and constant values through clang, per sysroot.

    abicheck.py SPEC --sysroot DIR                    print "<probe> = <value>" facts
    abicheck.py SPEC --sysroot DIR --expect FACTS     compare against a facts file
    abicheck.py SPEC --sysroot DIR -m32               measure the 32-bit ABI

-m32 measures against 32-bit-capable (biarch) headers, e.g. the AIX reference
tree:  abicheck.py sysroot/abi/abi32/core.spec -m32 --sysroot private/sysroot
The facts live in sysroot/abi/abi32/ (docs/abi/abi32.md); the open sysroot's
headers are 64-bit-shaped until the 32-bit header work lands, so -m32 against
build/sysroot measures the open headers' 32-bit interpretation, not AIX truth.

SPEC lines (# comments allowed):
    define NAME[=VAL]            predefine a macro before the includes
    include <hdr.h>              header to include
    sizeof  <type>               e.g. sizeof struct stat
    alignof <type>
    offsetof <type> <member>     e.g. offsetof struct stat st_size
    value   <expr>               integer constant expression, e.g. value EINVAL

A probe that does not compile against DIR is reported as MISSING. Only numbers
leave the compiler; no header text is copied (see docs/PROVENANCE.md).
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import clangvals  # noqa: E402

TARGET64 = 'powerpc64-ibm-aix'
TARGET32 = 'powerpc-ibm-aix'


def parse_spec(path):
    defines, includes, probes = [], [], []
    for raw in open(path):
        line = raw.split('#', 1)[0].strip() if not raw.lstrip().startswith('include') else raw.strip()
        if not line or line.startswith('#'):
            continue
        kind, _, rest = line.partition(' ')
        rest = rest.strip()
        if kind == 'define':
            defines.append(rest)
        elif kind == 'include':
            includes.append(rest)
        elif kind in ('sizeof', 'alignof', 'value'):
            probes.append((f'{kind} {rest}', {'sizeof': f'sizeof({rest})',
                                               'alignof': f'_Alignof({rest})',
                                               'value': f'({rest})'}[kind]))
        elif kind == 'offsetof':
            typ, member = rest.rsplit(' ', 1)
            probes.append((f'offsetof {typ} {member}', f'__builtin_offsetof({typ}, {member})'))
        else:
            sys.exit(f'{path}: unknown directive: {line}')
    return defines, includes, probes


def source(defines, includes, exprs):
    lines = []
    for d in defines:
        name, _, val = d.partition('=')
        lines.append(f'#define {name} {val or 1}')
    lines += [f'#include {h}' for h in includes]
    lines.append('long long __abicheck[] = {')
    lines += [f'  (long long)({e}),' for e in exprs]
    lines.append('};')
    return '\n'.join(lines) + '\n'


def compile_values(sysroot, target, defines, includes, exprs, work):
    src, asm = os.path.join(work, 'p.c'), os.path.join(work, 'p.s')
    open(src, 'w').write(source(defines, includes, exprs))
    r = subprocess.run(['clang', f'--target={target}', f'-isysroot{sysroot}', '-w', '-S', '-O0',
                        src, '-o', asm], capture_output=True, text=True)
    if r.returncode != 0:
        return None, r.stderr
    vals = clangvals.read_values(asm, len(exprs))
    if vals is None:
        return None, 'could not read values from assembly'
    return vals, None


def measure(sysroot, target, defines, includes, probes):
    with tempfile.TemporaryDirectory(prefix='abicheck.') as work:
        vals, err = compile_values(sysroot, target, defines, includes, [e for _, e in probes], work)
        if vals is not None and len(vals) == len(probes):
            return {name: v for (name, _), v in zip(probes, vals)}, None
        # Header set itself must compile; otherwise fall back to per-probe isolation.
        base, base_err = compile_values(sysroot, target, defines, includes, ['0'], work)
        if base is None:
            return None, base_err
        out = {}
        for name, e in probes:
            v, _ = compile_values(sysroot, target, defines, includes, [e], work)
            out[name] = v[0] if v else 'MISSING'
        return out, None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('spec')
    ap.add_argument('--sysroot', required=True)
    ap.add_argument('--expect')
    ap.add_argument('-m32', '--m32', action='store_true',
                    help='measure the 32-bit ABI (target powerpc-ibm-aix); '
                         'needs 32-bit-capable headers, e.g. private/sysroot')
    a = ap.parse_args()

    target = TARGET32 if a.m32 else TARGET64
    defines, includes, probes = parse_spec(a.spec)
    facts, err = measure(a.sysroot, target, defines, includes, probes)
    if facts is None:
        sys.exit(f'headers do not compile against {a.sysroot}:\n{err}')

    if not a.expect:
        print(f'# {os.path.basename(a.spec)} measured with clang --target={target}')
        for name, v in facts.items():
            print(f'{name} = {v}')
        return

    expect = {}
    for line in open(a.expect):
        if line.strip() and not line.startswith('#'):
            k, _, v = line.rpartition(' = ')
            expect[k] = v.strip()
    bad = 0
    for name, want in expect.items():
        got = str(facts.get(name, 'NOT-PROBED'))
        if got != want:
            bad += 1
            print(f'DIFF {name}: expected {want}, got {got}')
    print(f'{len(expect) - bad}/{len(expect)} match')
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
