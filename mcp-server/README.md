# Marionette MCP server

Wraps the Marionette plugin's control bridge as MCP tools over stdio, so an MCP
client (such as Claude Code) can drive x64dbg.

## Install

```
pip install -r requirements.txt
```

## Quick test without MCP

The plugin must be loaded in x32dbg/x64dbg first (see the top-level README).
`marionette_client.py` talks to it directly, no dependencies:

```
python marionette_client.py PING
python marionette_client.py STATE
python marionette_client.py EVAL "x32bridge.base"
```

## Run the MCP server

```
python server.py
```

It connects to the plugin on `127.0.0.1:8642` (override with `MARIONETTE_HOST` /
`MARIONETTE_PORT`).

## Tools

- `dbg_ping` - check the bridge is up
- `dbg_state` - debugging / running state
- `dbg_command` - run an x64dbg command (breakpoints, run, step, ...)
- `dbg_eval` - evaluate an expression to a value
- `dbg_read` - read debuggee memory (hex)
- `dbg_write` - write debuggee memory (hex)
- `dbg_regs` - dump common registers
- `dbg_wait_paused` - poll until the debuggee pauses (after `run`)

## Wire into Claude Code

Add to `.mcp.json` (project) or the user config:

```json
{
  "mcpServers": {
    "marionette": {
      "command": "python",
      "args": ["C:/Users/User/Desktop/marionette/mcp-server/server.py"]
    }
  }
}
```
