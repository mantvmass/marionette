# Marionette

An [x64dbg](https://x64dbg.com) plugin that exposes a small local control bridge, so an
MCP server (or any client) can drive the debugger: run commands, evaluate expressions,
read and write memory, read registers, and query state.

The plugin listens on `127.0.0.1` only and speaks a line-oriented text protocol. A thin
MCP server wraps that socket so an AI agent can puppet the debugger during reverse
engineering: set breakpoints, continue, inspect memory when execution pauses, and so on.

## Layout

```
plugin/      C++ plugin source -> builds marionette.dp32 (x32dbg) + marionette.dp64 (x64dbg)
mcp-server/  MCP server (stdio) that talks to the plugin   [work in progress]
sdk/         vendored x64dbg plugin SDK (headers + import libs), see sdk/NOTICE
build.bat    build both architectures with Visual Studio (C++ desktop workload)
```

## Build

Needs Visual Studio with the C++ desktop workload (x86 and x64 tools).

```
build.bat
```

Output: `build/marionette.dp32` and `build/marionette.dp64`. Copy the matching one into
the x64dbg `plugins/` folder (`release/x32/plugins/` for the 32-bit debugger,
`release/x64/plugins/` for the 64-bit one).

## Protocol

One request per line, one response line. Fields are space separated; raw bytes are
lowercase hex. The listener binds `127.0.0.1` on port `8642`.

| Request | Response |
|---|---|
| `PING` | `PONG` |
| `STATE` | `STATE debugging=<0\|1> running=<0\|1>` |
| `CMD <x64dbg command>` | `OK` or `ERR <reason>` |
| `EVAL <expression>` | `VAL <hex>` or `ERR <reason>` |
| `READ <expr> <size>` | `DATA <hex>` or `ERR <reason>` |
| `WRITE <expr> <hex>` | `OK` or `ERR <reason>` |
| `REGS` | `REGS cip=<hex> csp=<hex> cbp=<hex> cax=<hex> ...` |

`<expr>` is any x64dbg expression (`esp+10`, `module.base`, a symbol, a literal). Commands
run via `DbgCmdExecDirect`, so anything the x64dbg command line accepts works (breakpoints,
run, step, hardware breakpoints).

## Status

- Plugin: builds for x32 and x64, control bridge working.
- MCP server: work in progress.

## Third party

`sdk/` contains the x64dbg plugin SDK, which is the work of the x64dbg project and is
covered by its license. See `sdk/NOTICE`. The import libraries under `sdk/lib/` are export
stubs generated from x64dbg's own DLLs; they contain no x64dbg code.
