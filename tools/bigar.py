#!/usr/bin/env python3
"""AIX archive reader: big format (<bigaf>) and the older small format (<aiaff>).
Format: IBM Files Reference, "ar File Format (Big)" / "ar File Format (Small)".

    bigar.py ls ARCHIVE                 list members (name, size)
    bigar.py get ARCHIVE MEMBER OUT     extract one member
"""
import sys

FL_HDR = 128          # magic(8) + 6 offsets x 20
MEM_FIXED = 112       # size, nxt, prv (20 each) + date, uid, gid, mode (12 each) + namlen(4)


def _num(b):
    b = b.strip(b' \0')
    return int(b) if b else 0


def members(data):
    if data[:8] == b'<bigaf>\n':
        w, off, last = 20, _num(data[68:88]), _num(data[88:108])     # fl_fstmoff, fl_lstmoff
    elif data[:8] == b'<aiaff>\n':
        w, off, last = 12, _num(data[32:44]), _num(data[44:56])
    else:
        raise ValueError('not an AIX archive')
    fixed = 3 * w + 4 * 12 + 4    # size, nxt, prv; date, uid, gid, mode; namlen
    while off:
        h = data[off:off + fixed]
        size, nxt = _num(h[0:w]), _num(h[w:2 * w])
        mode = int(h[3 * w + 36:3 * w + 48].strip(b' \0') or b'0', 8)
        namlen = _num(h[3 * w + 48:3 * w + 52])
        name = data[off + fixed:off + fixed + namlen].decode('latin1')
        start = off + fixed + namlen
        start += start & 1        # name padded to even
        start += 2                # "`\n" terminator
        yield name, size, mode, start
        if off == last:
            break
        off = nxt


def main(argv):
    if len(argv) < 3 or argv[1] not in ('ls', 'get'):
        sys.exit(__doc__)
    data = open(argv[2], 'rb').read()
    for name, size, mode, start in members(data):
        if argv[1] == 'ls':
            print(f'{size:>10} {mode:o} {name}')
        elif name == argv[3]:
            open(argv[4], 'wb').write(data[start:start + size])
            return
    if argv[1] == 'get':
        sys.exit(f'{argv[3]}: no such member')


if __name__ == '__main__':
    main(sys.argv)
