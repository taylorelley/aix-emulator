#!/usr/bin/env python3
"""Turn hdrscan.py output into sysroot/abi/macros.facts, and apply such facts.

    macrofacts.py extract SCAN.tsv > sysroot/abi/macros.facts
    macrofacts.py apply FACTS INCLUDE_DIR        rewrite #define bodies in place

macros.facts lines: "<NAME> <AIX value>" for every macro musl defines whose AIX
value was measured (both equal and differing ones, so the file doubles as a
regression list). `apply` replaces the body of each matching object-like
#define with the AIX value as a literal, tagging the line with /* AIX */.
"""
import os
import re
import sys


def extract(scan):
    vals = {}
    for line in open(scan):
        h, name, ref, test, st = line.rstrip('\n').split('\t')
        if st in ('DIFF', 'same'):
            vals[name] = int(ref)
    print('# AIX 7.2 TL4 values of macros that musl also defines, measured with')
    print('# tools/hdrscan.py (clang, -D_ALL_SOURCE). Interface facts; see docs/PROVENANCE.md.')
    for n in sorted(vals):
        print(f'{n} {vals[n]}')


def literal(v, orig):
    if v < 0:
        return f'({v})'
    if re.match(r'^\(?\s*0[xX]', orig) or (v > 255 and v & (v - 1) == 0):
        return f'{v:#x}'
    if re.match(r'^\(?\s*0[0-7]+\b', orig) and v:
        return f'0{v:o}'
    return str(v)


def apply(facts, inc):
    vals = {}
    for line in open(facts):
        if line.strip() and not line.startswith('#'):
            n, v = line.split()
            vals[n] = int(v)
    rx = re.compile(r'^(\s*#\s*define\s+)(\w+)([ \t]+)(.*?)\s*$')
    changed = files = 0
    for d, _, fs in os.walk(inc):
        for f in fs:
            if not f.endswith('.h'):
                continue
            p = os.path.join(d, f)
            lines, dirty = open(p, encoding='utf-8', errors='surrogateescape').read().split('\n'), False
            for i, line in enumerate(lines):
                m = rx.match(line)
                if not m or m.group(2) not in vals or line.rstrip().endswith('\\'):
                    continue
                body = re.sub(r'/\*.*?\*/', '', m.group(4)).strip()
                want = literal(vals[m.group(2)], body)
                try:
                    if body and int(eval(body.replace('U', '').replace('L', ''), {})) == vals[m.group(2)]:
                        continue            # already a literal with the right value
                except Exception:
                    pass
                lines[i] = f'{m.group(1)}{m.group(2)}{m.group(3)}{want} /* AIX */'
                changed += 1
                dirty = True
            if dirty:
                files += 1
                open(p, 'w', encoding='utf-8', errors='surrogateescape').write('\n'.join(lines))
    print(f'macrofacts: rewrote {changed} definitions in {files} files', file=sys.stderr)


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'extract':
        extract(sys.argv[2])
    elif len(sys.argv) == 4 and sys.argv[1] == 'apply':
        apply(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)
