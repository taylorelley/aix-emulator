"""Read the values of `long long __abicheck[]` from clang's AIX assembly output.

clang encodes data as .vbyte N, value / .byte b / .space N (zero fill) depending
on the contents, so the csect is decoded as a byte stream and split into
big-endian 64-bit signed integers.
"""
import re

_CSECT = re.compile(r'^\s*\.csect\s+__abicheck\[RW\]')
_VBYTE = re.compile(r'^\s*\.vbyte\s+(\d+),\s*(-?(?:0x)?[0-9a-fA-F]+)')
_BYTE = re.compile(r'^\s*\.byte\s+(-?(?:0x)?[0-9a-fA-F]+)\s*(?:#.*)?$')
_SPACE = re.compile(r'^\s*\.space\s+(\d+)')
_SKIP = re.compile(r'^\s*(\.globl|\.align|\.weak|#|$)')


def read_values(asm_path, count):
    data, on = bytearray(), False
    for line in open(asm_path):
        if _CSECT.match(line):
            on = True
            continue
        if not on:
            continue
        m = _VBYTE.match(line)
        if m:
            n, v = int(m.group(1)), int(m.group(2), 0)
            data += (v % (1 << (8 * n))).to_bytes(n, 'big')
        elif (m := _BYTE.match(line)):
            data.append(int(m.group(1), 0) & 0xff)
        elif (m := _SPACE.match(line)):
            data += bytes(int(m.group(1)))
        elif _SKIP.match(line):
            continue
        else:
            break
        if len(data) >= 8 * count:
            break
    if len(data) < 8 * count:
        return None
    return [int.from_bytes(data[i:i + 8], 'big', signed=True) for i in range(0, 8 * count, 8)]
