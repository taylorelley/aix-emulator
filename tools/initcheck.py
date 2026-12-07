#!/usr/bin/env python3
"""Measure the bytes of static-initializer macros (e.g. PTHREAD_MUTEX_INITIALIZER).

    initcheck.py SPEC --sysroot DIR [--expect FACTS]

SPEC lines: "<header> <type> <macro>" ('#' comments). Each initializer is
compiled into an object of that type and read back as big-endian 8-byte words.
"""
import argparse, os, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import clangvals  # noqa: E402


def measure(sysroot, header, typ, macro, work):
    src, asm = os.path.join(work, 'i.c'), os.path.join(work, 'i.s')
    open(src, 'w').write(f'#include <{header}>\n{typ} __abicheck = {macro};\n'
                         f'char __abisize[sizeof({typ})];\n')
    r = subprocess.run(['clang', '--target=powerpc64-ibm-aix', f'-isysroot{sysroot}', '-D_ALL_SOURCE',
                        '-w', '-S', '-O0', src, '-o', asm], capture_output=True, text=True)
    if r.returncode:
        return 'MISSING'
    # number of 8-byte words: read until the csect ends (sizes here are multiples of 8)
    for n in range(32, 0, -1):
        v = clangvals.read_values(asm, n)
        if v is not None:
            return ' '.join(hex(x & (2**64 - 1)) for x in v)
    return 'UNREADABLE'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('spec'); ap.add_argument('--sysroot', required=True); ap.add_argument('--expect')
    a = ap.parse_args()
    facts = {}
    with tempfile.TemporaryDirectory(prefix='initcheck.') as work:
        for line in open(a.spec):
            line = line.split('#', 1)[0].strip()
            if line:
                header, *typ, macro = line.split()
                facts[macro] = measure(a.sysroot, header, ' '.join(typ), macro, work)
    if not a.expect:
        for k, v in facts.items():
            print(f'{k} = {v}')
        return
    bad = 0
    for line in open(a.expect):
        if ' = ' in line and not line.startswith('#'):
            k, v = line.rstrip('\n').split(' = ', 1)
            if facts.get(k) != v:
                bad += 1
                print(f'DIFF {k}: expected {v}, got {facts.get(k)}')
    print(f'{len(facts) - bad}/{len(facts)} match')
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
