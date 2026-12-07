#!/usr/bin/env python3
"""List the links an installp fileset creates, from the .inventory members of liblpp.a.

    lppinv.py LIBLPP.A [...]    prints "<link-path>\t<target>" per link

Inventory format: AIX "inventory" stanza files (public installp packaging docs).
Covers SYMLINK entries (target = ...) and hard links listed via "links = ...".
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bigar  # noqa: E402


def stanzas(text):
    path, attrs = None, {}
    for line in text.splitlines():
        if line and not line[0].isspace() and line.rstrip().endswith(':'):
            if path:
                yield path, attrs
            path, attrs = line.rstrip()[:-1], {}
        elif '=' in line and path:
            k, v = line.split('=', 1)
            attrs[k.strip()] = v.strip()
    if path:
        yield path, attrs


def main(argv):
    if len(argv) < 2:
        sys.exit(__doc__)
    for lib in argv[1:]:
        data = open(lib, 'rb').read()
        for name, size, _, start in bigar.members(data):
            if not name.endswith('.inventory'):
                continue
            text = data[start:start + size].decode('latin1')
            for path, a in stanzas(text):
                if a.get('type') == 'SYMLINK' and a.get('target'):
                    print(f"{path}\t{a['target']}")
                for link in a.get('links', '').replace(',', ' ').split():
                    print(f'{link}\t{path}')


if __name__ == '__main__':
    main(sys.argv)
