#!/usr/bin/env python3
"""Remove declarations of functions AIX does not provide from a header tree.

    undeclare.py apply LIST INCLUDE_DIR

LIST: one function or extern-variable name per line ('#' comments). For every header in
INCLUDE_DIR, each declaration statement of a listed function (from the start
of the line that declares it to the terminating ';', parentheses balanced) is
replaced by a comment, so that -- as with AIX's own headers -- using it is a
compile-time error rather than a link-time one, and configure-style checks
see it as absent.
"""
import os
import re
import sys


def statement_span(text, m):
    start = text.rfind('\n', 0, m.start()) + 1
    line = text[start:m.start()]
    # must look like the start of a declaration: not a macro, not a call
    if line.lstrip().startswith(('#', '//', '*', '/*')) or line.rstrip().endswith(('=', ',', '(', 'return')):
        return None
    if re.search(r'[;{}]', line):
        return None
    depth, i = 0, m.end() - 1          # at '('
    while i < len(text):
        c = text[i]
        if c == '(':
            depth += 1
        elif c == ')':
            depth -= 1
        elif c in ';{' and depth == 0:
            return (start, i + 1) if c == ';' else None
        i += 1
    return None


def extern_var_spans(text, names):
    """Whole `extern ...;` statements that declare one of the named variables."""
    for m in re.finditer(r'(?m)^[ \t]*extern\b[^;(){}]*;', text):
        decl = m.group(0)
        hit = [n for n in names if re.search(rf'\b{re.escape(n)}\b\s*(\[[^]]*\])?\s*[,;]', decl)]
        if hit:
            yield m.start(), m.end(), hit


def apply(names, inc):
    rx = re.compile(r'\b(' + '|'.join(map(re.escape, sorted(names))) + r')\s*\(')
    removed = {}
    for d, _, fs in os.walk(inc):
        for f in fs:
            if not f.endswith('.h'):
                continue
            p = os.path.join(d, f)
            text = open(p, encoding='utf-8', errors='surrogateescape').read()
            out, pos, changed = [], 0, False
            for m in rx.finditer(text):
                if m.start() < pos:
                    continue
                span = statement_span(text, m)
                if not span or span[0] < pos:
                    continue
                out.append(text[pos:span[0]])
                out.append(f'/* {m.group(1)}: not provided by AIX (aixkit) */')
                pos = span[1]
                removed[m.group(1)] = removed.get(m.group(1), 0) + 1
                changed = True
            if changed:
                out.append(text[pos:])
                text = ''.join(out)
            spans = list(extern_var_spans(text, names))
            for start, end, hit in reversed(spans):
                text = text[:start] + f'/* {", ".join(hit)}: not provided by AIX (aixkit) */' + text[end:]
                for n in hit:
                    removed[n] = removed.get(n, 0) + 1
            if changed or spans:
                open(p, 'w', encoding='utf-8', errors='surrogateescape').write(text)
    missing = sorted(set(names) - set(removed))
    print(f'undeclare: removed {sum(removed.values())} declarations of {len(removed)} functions'
          + (f'; not found: {" ".join(missing)}' if missing else ''), file=sys.stderr)


if __name__ == '__main__':
    if len(sys.argv) != 4 or sys.argv[1] != 'apply':
        sys.exit(__doc__)
    names = [l.split('#')[0].strip() for l in open(sys.argv[2])]
    apply([n for n in names if n], sys.argv[3])
