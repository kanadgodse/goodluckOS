#!/usr/bin/env python3
"""Run shell commands on the console over its USB serial port (getty on ttyGS0).

Usage: tools/console/conserial.py [--login] 'command' ['command' ...]
Uses only the standard library (termios), 115200 8N1 raw. The console is on
/dev/ttyACM0 when its DC port is plugged into the PC (set CONSOLE_TTY otherwise).
Logs in as root/root, goodluckOS's default, if it sees a login prompt.
"""
import os, select, sys, termios, time

DEV = os.environ.get("CONSOLE_TTY", "/dev/ttyACM0")


def open_port():
    fd = os.open(DEV, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    attrs = termios.tcgetattr(fd)
    attrs[0] = 0                                   # iflag
    attrs[1] = 0                                   # oflag
    attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
    attrs[3] = 0                                   # lflag: raw
    attrs[4] = attrs[5] = termios.B115200
    termios.tcsetattr(fd, termios.TCSANOW, attrs)
    return fd


def read_until(fd, markers, timeout):
    buf = b""
    end = time.time() + timeout
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.2)
        if r:
            try:
                buf += os.read(fd, 65536)
            except BlockingIOError:
                pass
            if any(m in buf for m in markers):
                break
    return buf


def send(fd, text):
    os.write(fd, text.encode())


def main():
    args = sys.argv[1:]
    login = False
    if args and args[0] == "--login":
        login, args = True, args[1:]
    fd = open_port()
    send(fd, "\r")
    out = read_until(fd, [b"login:", b"# "], 3)
    if b"login:" in out or login:
        send(fd, "root\r")
        read_until(fd, [b"assword:"], 5)
        send(fd, "root\r")
        read_until(fd, [b"# "], 8)
    for i, cmd in enumerate(args):
        marker = "__DONE_%d__" % i
        # stty -echo keeps our own command out of the output
        send(fd, "stty -echo; %s; echo %s\r" % (cmd, marker))
        out = read_until(fd, [marker.encode() + b"\r\n", marker.encode() + b"\n"], 60)
        text = out.decode("utf-8", "replace").replace("\r", "")
        text = text.split(marker)[0]
        sys.stdout.write("$ %s\n%s\n" % (cmd, text.strip("\n")))
    os.close(fd)


if __name__ == "__main__":
    main()
