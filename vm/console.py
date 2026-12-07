#!/usr/bin/env python3
"""Hold the AIX VM serial console (a QEMU unix socket): log it, and type into it.

    console.py SOCK --log FILE [--fifo PATH] [--script FILE] [--timeout SECONDS]

All console output is appended to FILE (\\r stripped). QEMU accepts one client
on the socket, so this process is the only one connected; other tools send
input through the command FIFO (created if missing), e.g.

    printf 'send 1\\\\r\\n' > private/vm/console.fifo     (vm/send.sh wraps this)

Commands (FIFO lines and --script lines alike):
    send <text>        type text; \\r \\n \\t escapes are honoured
    expect <regex>     (script only) wait for console output matching regex
    sleep <seconds>    (script only)
"""
import argparse
import os
import re
import select
import socket
import sys
import time


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('sock')
    ap.add_argument('--log', required=True)
    ap.add_argument('--fifo')
    ap.add_argument('--script')
    ap.add_argument('--timeout', type=float, default=7200)
    a = ap.parse_args()

    for _ in range(120):
        try:
            s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            s.connect(a.sock)
            break
        except OSError:
            time.sleep(0.5)
    else:
        sys.exit(f'cannot connect to {a.sock}')
    log = open(a.log, 'a', buffering=1, encoding='utf-8', errors='replace')

    fifo_fd = None
    if a.fifo:
        if not os.path.exists(a.fifo):
            os.mkfifo(a.fifo)
        # O_RDWR keeps the FIFO open even when no writer is attached.
        fifo_fd = os.open(a.fifo, os.O_RDWR | os.O_NONBLOCK)
    fifo_buf = b''
    buf = ''

    def send(text):
        s.sendall(text.encode().decode('unicode_escape').encode('latin1'))

    def pump(wait=1.0):
        """Move console output to the log and FIFO commands to the console."""
        nonlocal buf, fifo_buf
        fds = [s] + ([fifo_fd] if fifo_fd is not None else [])
        ready, _, _ = select.select(fds, [], [], wait)
        if s in ready:
            data = s.recv(65536)
            if not data:
                return False
            text = data.decode('latin1').replace('\r', '')
            log.write(text)
            buf = (buf + text)[-65536:]
        if fifo_fd is not None and fifo_fd in ready:
            fifo_buf += os.read(fifo_fd, 4096)
            while b'\n' in fifo_buf:
                line, fifo_buf = fifo_buf.split(b'\n', 1)
                op, _, arg = line.decode().strip().partition(' ')
                if op == 'send':
                    log.write(f'\n[console.py] send {arg}\n')
                    send(arg)
        return True

    if a.script:
        for line in open(a.script):
            line = line.strip()
            if not line or line.startswith('#'):
                continue
            op, _, arg = line.partition(' ')
            log.write(f'\n[console.py] {op} {arg}\n')
            if op == 'expect':
                rx, deadline = re.compile(arg), time.time() + a.timeout
                while not rx.search(buf):
                    if time.time() > deadline:
                        log.write(f'\n[console.py] TIMEOUT waiting for {arg!r}\n')
                        sys.exit(2)
                    if not pump():
                        sys.exit('console closed')
                buf = ''
            elif op == 'send':
                send(arg)
            elif op == 'sleep':
                end = time.time() + float(arg)
                while time.time() < end:
                    pump(0.2)
        log.write('\n[console.py] script complete\n')

    while pump():
        pass
    log.write('\n[console.py] console closed\n')


if __name__ == '__main__':
    main()
