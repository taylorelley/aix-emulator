#!/usr/bin/env python3
"""Parse an installp table of contents (.toc) or lpp_name file.

Format: IBM "Packaging software for installation" (public AIX docs).

    lpptoc.py TOC [--json]          list every fileset: image, version, description
    lpptoc.py TOC --find FILESET    which image file holds FILESET (+ requisites)
"""
import json
import re
import sys

PKG_RE = re.compile(r'^(\S+) (\d) ([RM]) ([ISNO]) (\S+) \{$')
FS_RE = re.compile(r'^(\S+) (\d\d\.\d\d\.\d{4}\.\d{4}) (\d+) (\S) (\S) (\S+) ?(.*)$')


def parse(text):
    """Return list of packages: {image, name, filesets: [{name, vrmf, desc, requisites, sizes}]}"""
    lines = text.splitlines()
    pkgs, i = [], 1  # line 0 is the volume header
    while i < len(lines):
        m = PKG_RE.match(lines[i])
        if not m:
            i += 1
            continue
        pkg = {'image': m.group(1), 'format': m.group(2), 'name': m.group(5), 'filesets': []}
        i += 1
        while i < len(lines) and lines[i] != '}':
            fm = FS_RE.match(lines[i])
            if not fm:
                i += 1
                continue
            fs = {'name': fm.group(1), 'vrmf': fm.group(2), 'volume': int(fm.group(3)),
                  'bosboot': fm.group(4), 'content': fm.group(5), 'lang': fm.group(6),
                  'desc': fm.group(7).strip(), 'requisites': [], 'sizes': {}}
            i += 1
            if i < len(lines) and lines[i] == '[':
                i += 1
                section = 0  # 0 = requisites, 1 = sizes, 2+ = supersede/fixinfo
                while i < len(lines) and lines[i] != ']':
                    ln = lines[i]
                    if ln == '%':
                        section += 1
                    elif section == 0:
                        fs['requisites'].append(ln.strip())
                    elif section == 1:
                        parts = ln.split()
                        if len(parts) >= 2 and parts[1].isdigit():
                            fs['sizes'][parts[0]] = int(parts[1])
                    i += 1
            pkg['filesets'].append(fs)
            i += 1
        pkgs.append(pkg)
        i += 1
    return pkgs


def main(argv):
    if len(argv) < 2:
        sys.exit(__doc__)
    with open(argv[1], encoding='latin1') as f:
        pkgs = parse(f.read())
    if '--json' in argv:
        json.dump(pkgs, sys.stdout, indent=1)
        print()
        return
    if '--find' in argv:
        want = argv[argv.index('--find') + 1]
        hits = [(p, fs) for p in pkgs for fs in p['filesets'] if fs['name'] == want]
        if not hits:
            sys.exit(f'{want}: not found')
        for p, fs in hits:
            print(f"{fs['name']} {fs['vrmf']} -> image {p['image']}")
            for r in fs['requisites']:
                print(f'    {r}')
        return
    for p in pkgs:
        for fs in p['filesets']:
            print(f"{p['image']:<32} {fs['name']:<40} {fs['vrmf']}  {fs['desc']}")


if __name__ == '__main__':
    main(sys.argv)
