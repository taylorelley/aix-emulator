#!/usr/bin/env python3
"""Rewrite every symlink under ROOT so it resolves inside ROOT, using the rules
the target system would apply if ROOT were "/": absolute targets are rooted at
ROOT, and ".." never climbs above ROOT. Prints how many links were rewritten.

    chroot-links.py ROOT
"""
import os
import posixpath
import sys


def rooted(root, link):
    rel_dir = posixpath.dirname('/' + os.path.relpath(link, root))
    target = os.readlink(link)
    parts = [] if target.startswith('/') else [p for p in rel_dir.split('/') if p]
    for p in target.split('/'):
        if p in ('', '.'):
            continue
        if p == '..':
            if parts:
                parts.pop()
        else:
            parts.append(p)
    return os.path.join(root, *parts)


def main(root):
    root = os.path.realpath(root)
    fixed = 0
    for dirpath, dirnames, filenames in os.walk(root):     # does not follow links
        for name in dirnames + filenames:
            link = os.path.join(dirpath, name)
            if not os.path.islink(link):
                continue
            want = os.path.relpath(rooted(root, link), dirpath)
            if os.readlink(link) != want:
                os.unlink(link)
                os.symlink(want, link)
                fixed += 1
    print(f'links rewritten: {fixed}')


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
