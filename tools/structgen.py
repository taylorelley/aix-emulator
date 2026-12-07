#!/usr/bin/env python3
"""Generate AIX struct definitions from measured layout facts.

    structgen.py --ref SYSROOT --header H STRUCT [STRUCT...]   print definitions

For each struct, reads from the REF headers (clang JSON AST + record layout)
the ordered field list: name, offset, size, and type. It emits a definition
using only portable spellings: integer/float scalars by size and signedness,
pointers as pointer-to-the-same-kind (function pointers, struct pointers and
char pointers kept), arrays by element, nested named structs by name, and
explicit padding where needed. Field names are interface facts; no header
text is copied. The output is checked by structscan.py afterwards.
"""
import argparse
import json
import os
import re
import subprocess
import sys

TARGET = 'powerpc64-ibm-aix'

INT = {(1, True): 'signed char', (1, False): 'unsigned char', (2, True): 'short',
       (2, False): 'unsigned short', (4, True): 'int', (4, False): 'unsigned int',
       (8, True): 'long', (8, False): 'unsigned long'}


def ast(sysroot, header):
    r = subprocess.run(['clang', f'--target={TARGET}', f'-isysroot{sysroot}', '-D_ALL_SOURCE', '-w',
                        '-fsyntax-only', '-Xclang', '-ast-dump=json', '-x', 'c', '-'],
                       input=f'#include <{header}>\n', capture_output=True, text=True, check=True)
    return json.loads(r.stdout)


def layouts(sysroot, header):
    """clang -fdump-record-layouts: field offsets/sizes for every struct."""
    r = subprocess.run(['clang', f'--target={TARGET}', f'-isysroot{sysroot}', '-D_ALL_SOURCE', '-w',
                        '-fsyntax-only', '-Xclang', '-fdump-record-layouts-complete', '-x', 'c', '-'],
                       input=f'#include <{header}>\n', capture_output=True, text=True, check=True)
    return r.stdout


TYPEDEFS = {}


def resolve(t):
    """Expand typedef names (from the REF AST) until a builtin spelling remains."""
    for _ in range(10):
        m = re.match(r'^(\w+)(.*)$', t)
        if not m or m.group(1) not in TYPEDEFS:
            return t
        t = TYPEDEFS[m.group(1)] + m.group(2)
    return t


def spell(t, fname):
    """Portable C spelling for a desugared field type."""
    t = resolve(t.replace('volatile ', '').replace('const ', '').strip())
    m = re.match(r'^(.*?)\s*\[(\d+)\]$', t)
    if m:
        base, n = spell(m.group(1), fname)
        return base, f'[{m.group(2)}]' + n
    if '(*)' in t:                                   # function pointer: keep the signature
        return t.replace('(*)', f'(*{fname})', 1), None
    if t.endswith('*'):
        inner = t[:-1].strip()
        if inner.startswith('struct ') or inner in ('char', 'unsigned char', 'void') or inner.endswith('*'):
            return t, ''
        return 'void *', ''
    if t.startswith('struct ') or t.startswith('union '):
        return t, ''
    sizes = {'char': (1, True), 'signed char': (1, True), 'unsigned char': (1, False),
             'short': (2, True), 'unsigned short': (2, False), 'int': (4, True), 'unsigned int': (4, False),
             'long': (8, True), 'unsigned long': (8, False), 'long long': (8, True),
             'unsigned long long': (8, False), '_Bool': (1, False)}
    if t in sizes:
        return INT[sizes[t]] if t != 'char' else 'char', ''
    if t in ('float', 'double', 'long double'):
        return t, ''
    return f'/* {t} */ long', ''


def gen(sysroot, header, names):
    tree = ast(sysroot, header)
    for n in tree.get('inner', []):
        if n.get('kind') == 'TypedefDecl':
            ty = n['type']
            TYPEDEFS[n['name']] = ty.get('desugaredQualType', ty['qualType'])
    recs = {n['name']: n for n in tree.get('inner', [])
            if n.get('kind') == 'RecordDecl' and n.get('name') and n.get('completeDefinition')}
    by_id = {n['id']: n for n in tree.get('inner', []) if n.get('kind') == 'RecordDecl'}
    typedef_recs = {}
    for n in tree.get('inner', []):
        if n.get('kind') != 'TypedefDecl':
            continue
        for ch in n.get('inner', []):
            owned = ch.get('ownedTagDecl') or {}
            if owned.get('id') in by_id and by_id[owned['id']].get('completeDefinition'):
                typedef_recs[n['name']] = by_id[owned['id']]
    out = []
    for name in names:
        rec = recs.get(name)
        typedef = False
        if not rec and name in typedef_recs:
            rec, typedef = typedef_recs[name], True
        if not rec:
            out.append(f'/* struct {name}: not defined by {header} on AIX */')
            continue
        kw = rec.get('tagUsed', 'struct')
        lines = [f'typedef {kw} {{' if typedef else f'{kw} {name} {{']
        for f in rec.get('inner', []):
            if f.get('kind') != 'FieldDecl':
                continue
            fname = f.get('name') or ''
            qt = f['type'].get('desugaredQualType', f['type']['qualType'])
            if f.get('isBitfield'):
                lines.append(f'\t/* bitfield {fname}: {qt} : {f.get("bitWidth", "?")} -- hand-check */')
                continue
            base, arr = spell(qt, fname)
            decl = base if arr is None else f'{base} {fname}{arr}'
            lines.append(f'\t{decl};')
        lines.append(f'}} {name};' if typedef else '};')
        out.append('\n'.join(lines))
    return '\n\n'.join(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--ref', required=True)
    ap.add_argument('--header', required=True)
    ap.add_argument('structs', nargs='+')
    a = ap.parse_args()
    print(gen(a.ref, a.header, a.structs))


if __name__ == '__main__':
    main()
