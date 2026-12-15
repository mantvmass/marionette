"""Dependency-free client for the Marionette x64dbg bridge.

Use it to talk to the plugin directly (no MCP layer needed), either as a library
or from the command line:

    python marionette_client.py PING
    python marionette_client.py STATE
    python marionette_client.py CMD "bp x32bridge:0x6FF0"
    python marionette_client.py EVAL "esp+10"
    python marionette_client.py READ "x32bridge.base+0x9E168" 4096
    python marionette_client.py REGS

Host/port default to 127.0.0.1:8642, override with MARIONETTE_HOST / MARIONETTE_PORT.
"""

import os
import socket

HOST = os.environ.get("MARIONETTE_HOST", "127.0.0.1")
PORT = int(os.environ.get("MARIONETTE_PORT", "8642"))


def send(line, host=HOST, port=PORT, timeout=10.0):
    """Send one request line, return the one response line (without newline)."""
    with socket.create_connection((host, port), timeout=timeout) as s:
        s.sendall(line.encode("utf-8", "replace") + b"\n")
        buf = bytearray()
        s.settimeout(timeout)
        while b"\n" not in buf:
            chunk = s.recv(4096)
            if not chunk:
                break
            buf.extend(chunk)
    return buf.split(b"\n", 1)[0].decode("utf-8", "replace")


if __name__ == "__main__":
    import sys

    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(1)
    req = " ".join(sys.argv[1:])
    print(send(req))
