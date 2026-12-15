"""Marionette MCP server.

Exposes the Marionette x64dbg control bridge as MCP tools over stdio, so an MCP
client (such as Claude Code) can drive the debugger. It is a thin wrapper around
the plugin's line protocol (see marionette_client.send).

Run:
    pip install -r requirements.txt
    python server.py

The plugin must be loaded in x32dbg/x64dbg and listening (127.0.0.1:8642 by
default; override with MARIONETTE_HOST / MARIONETTE_PORT).
"""

import time

from mcp.server.fastmcp import FastMCP

from marionette_client import send

mcp = FastMCP("marionette")


@mcp.tool()
def dbg_ping() -> str:
    """Check the bridge is up. Returns PONG when the plugin is reachable."""
    return send("PING")


@mcp.tool()
def dbg_state() -> str:
    """Report debugger state: whether a session is active and whether it is running."""
    return send("STATE")


@mcp.tool()
def dbg_command(command: str) -> str:
    """Run an x64dbg command line (DbgCmdExecDirect), e.g. a breakpoint or run/step.

    Examples: "bp x32bridge:0x6FF0", "bph esp 4", "run", "StepInto".
    Returns OK or ERR <reason>.
    """
    return send("CMD " + command)


@mcp.tool()
def dbg_eval(expression: str) -> str:
    """Evaluate an x64dbg expression and return its value as hex (VAL <hex>).

    Examples: "esp+10", "x32bridge.base", "[esp+10]", a symbol or literal.
    """
    return send("EVAL " + expression)


@mcp.tool()
def dbg_read(expr: str, size: int) -> str:
    """Read <size> bytes of debuggee memory at the address <expr> evaluates to.

    Returns "DATA <hex>" (lowercase hex) or ERR <reason>. <expr> is any x64dbg
    expression (no spaces), e.g. "x32bridge.base+0x9E168".
    """
    return send(f"READ {expr} {int(size)}")


@mcp.tool()
def dbg_write(expr: str, hex_bytes: str) -> str:
    """Write raw bytes (given as lowercase hex, no spaces) at address <expr>.

    Returns OK or ERR <reason>.
    """
    return send(f"WRITE {expr} {hex_bytes}")


@mcp.tool()
def dbg_regs() -> str:
    """Dump common registers (cip, csp, cbp, cax, cbx, ccx, cdx, csi, cdi) as hex."""
    return send("REGS")


@mcp.tool()
def dbg_wait_paused(timeout_s: float = 30.0, poll_ms: int = 100) -> str:
    """Poll STATE until the debuggee is paused (running=0) or timeout.

    Use after dbg_command("run") to wait for a breakpoint to hit. Returns the
    final STATE line, or "ERR timeout" / "ERR not-debugging".
    """
    deadline = time.monotonic() + max(0.0, timeout_s)
    while time.monotonic() < deadline:
        st = send("STATE")
        if "debugging=0" in st:
            return "ERR not-debugging"
        if "running=0" in st:
            return st
        time.sleep(max(0, poll_ms) / 1000.0)
    return "ERR timeout"


if __name__ == "__main__":
    mcp.run()
