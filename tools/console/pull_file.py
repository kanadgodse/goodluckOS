#!/usr/bin/env python3
"""Copy a file from the console over the serial console: gzip + base64, checked by sha256.

Usage: tools/console/pull_file.py REMOTE LOCAL
The console must be connected on its DC port and logged in, or at a login prompt
(see conserial.py).
"""
import base64, gzip, hashlib, os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from conserial import open_port, read_until, send

remote, local = sys.argv[1], sys.argv[2]
fd = open_port()
send(fd, "\r"); read_until(fd, [b"# "], 3)
send(fd, "stty -echo; sha256sum '%s' | cut -c1-64; echo __S__\r" % remote)
out = read_until(fd, [b"__S__\r\n", b"__S__\n"], 60).decode("utf-8", "replace").replace("\r", "")
want = out.split("__S__")[0].strip().split()[-1]
send(fd, "gzip -c '%s' | base64; echo __E__\r" % remote)
buf = b""; end = time.time() + 900
while time.time() < end and b"__E__" not in buf:
    buf += read_until(fd, [b"__E__"], 5)
os.close(fd)
data = buf.decode("ascii", "replace").split("__E__")[0]
data = "".join(l.strip() for l in data.splitlines() if l.strip() and not l.startswith("#"))
raw = gzip.decompress(base64.b64decode(data))
got = hashlib.sha256(raw).hexdigest()
if got != want:
    sys.exit("checksum mismatch: %s vs %s" % (got, want))
open(local, "wb").write(raw)
print("ok", len(raw), "bytes")
