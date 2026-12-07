#!/usr/bin/env python3
"""Minimal read-only ISO9660 reader (with Rock Ridge NM names). No dependencies.

    isofs.py ls ISO                 list every entry
    isofs.py get ISO PATH OUTFILE   copy one file out of the image
"""
import struct
import sys

SECTOR = 2048


def _rr_name(sys_use):
    i, name = 0, None
    while i + 4 <= len(sys_use):
        sig, ln = sys_use[i:i + 2], sys_use[i + 2]
        if ln < 4:
            break
        if sig == b'NM':
            name = (name or b'') + sys_use[i + 5:i + ln]
        i += ln
    return name.decode('latin1') if name else None


def _records(f, lba, size):
    f.seek(lba * SECTOR)
    data, off = f.read(size), 0
    while off < len(data):
        ln = data[off]
        if ln == 0:  # records never span sectors; skip padding
            off = (off // SECTOR + 1) * SECTOR
            continue
        rec = data[off:off + ln]
        off += ln
        ext = struct.unpack('<I', rec[2:6])[0]
        sz = struct.unpack('<I', rec[10:14])[0]
        is_dir = bool(rec[25] & 2)
        nl = rec[32]
        raw = rec[33:33 + nl]
        if raw in (b'\x00', b'\x01'):  # "." and ".."
            continue
        su = rec[33 + nl + ((nl + 1) % 2):]
        name = _rr_name(su) or raw.decode('latin1').split(';')[0]
        yield name, ext, sz, is_dir


def walk(f):
    f.seek(16 * SECTOR)
    root = f.read(SECTOR)[156:190]
    stack = [('', struct.unpack('<I', root[2:6])[0], struct.unpack('<I', root[10:14])[0])]
    while stack:
        path, lba, size = stack.pop()
        for name, ext, sz, is_dir in _records(f, lba, size):
            p = f'{path}/{name}'
            yield p, ext, sz, is_dir
            if is_dir:
                stack.append((p, ext, sz))


def get(f, want, out):
    for p, ext, sz, is_dir in walk(f):
        if p == want and not is_dir:
            f.seek(ext * SECTOR)
            with open(out, 'wb') as o:
                rem = sz
                while rem:
                    b = f.read(min(rem, 1 << 20))
                    if not b:
                        raise EOFError(want)
                    o.write(b)
                    rem -= len(b)
            return
    raise FileNotFoundError(want)


def main(argv):
    if len(argv) < 3 or argv[1] not in ('ls', 'get'):
        sys.exit(__doc__)
    with open(argv[2], 'rb') as f:
        if argv[1] == 'ls':
            for p, _, sz, is_dir in sorted(walk(f)):
                print(f"{'d' if is_dir else '-'} {sz:>12} {p}")
        else:
            get(f, argv[3], argv[4])


if __name__ == '__main__':
    main(sys.argv)
