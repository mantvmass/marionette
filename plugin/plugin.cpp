// Marionette - an x64dbg plugin that exposes a small local control bridge.
// It listens on 127.0.0.1 and speaks a line-oriented text protocol so an MCP
// server (or any client) can drive the debugger: run commands, evaluate
// expressions, read/write memory, read registers, query state.
//
// Protocol (one request per line, one response line, fields space-separated,
// raw bytes as lowercase hex):
//   PING                      -> PONG
//   STATE                     -> STATE debugging=<0|1> running=<0|1>
//   CMD <x64dbg command>      -> OK | ERR <reason>
//   EVAL <expression>         -> VAL <hex> | ERR <reason>
//   READ <expr> <size>        -> DATA <hex> | ERR <reason>
//   WRITE <expr> <hex>        -> OK | ERR <reason>
//   REGS                      -> REGS cip=<hex> csp=<hex> cbp=<hex> cax=<hex> ...
//
// Everything is local to one machine; the listener binds 127.0.0.1 only.

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>   // must precede the Windows.h that bridgemain.h pulls in
#include <ws2tcpip.h>
#include "bridgemain.h"
#include "_plugins.h"

#include <string>
#include <sstream>
#include <vector>
#include <thread>
#include <atomic>
#include <cstring>

#pragma comment(lib, "ws2_32.lib")

#define PLUGIN_NAME "Marionette"
#define PLUGIN_VERSION 1
#define DEFAULT_PORT 8642

static int g_pluginHandle = 0;
static std::thread g_serverThread;
static std::atomic<bool> g_running{false};
static SOCKET g_listen = INVALID_SOCKET;

// ---- small helpers -------------------------------------------------------

static const char HEXD[] = "0123456789abcdef";

static std::string toHex(const unsigned char* p, size_t n)
{
    std::string s;
    s.reserve(n * 2);
    for(size_t i = 0; i < n; i++)
    {
        s.push_back(HEXD[p[i] >> 4]);
        s.push_back(HEXD[p[i] & 0xF]);
    }
    return s;
}

static int hexVal(char c)
{
    if(c >= '0' && c <= '9') return c - '0';
    if(c >= 'a' && c <= 'f') return c - 'a' + 10;
    if(c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool fromHex(const std::string& s, std::vector<unsigned char>& out)
{
    if(s.size() % 2) return false;
    out.clear();
    out.reserve(s.size() / 2);
    for(size_t i = 0; i < s.size(); i += 2)
    {
        int hi = hexVal(s[i]), lo = hexVal(s[i + 1]);
        if(hi < 0 || lo < 0) return false;
        out.push_back((unsigned char)((hi << 4) | lo));
    }
    return true;
}

static std::string hexNum(duint v)
{
    char buf[32];
#ifdef _WIN64
    sprintf_s(buf, "%llx", (unsigned long long)v);
#else
    sprintf_s(buf, "%lx", (unsigned long)v);
#endif
    return buf;
}

// ---- request dispatch ----------------------------------------------------

static std::string dispatch(const std::string& line)
{
    std::istringstream iss(line);
    std::string verb;
    iss >> verb;
    if(verb.empty())
        return "ERR empty";

    if(verb == "PING")
        return "PONG";

    if(verb == "STATE")
    {
        char buf[64];
        sprintf_s(buf, "STATE debugging=%d running=%d",
                  DbgIsDebugging() ? 1 : 0, DbgIsRunning() ? 1 : 0);
        return buf;
    }

    if(verb == "CMD")
    {
        std::string rest;
        std::getline(iss, rest);
        if(!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
        if(rest.empty()) return "ERR no-command";
        return DbgCmdExecDirect(rest.c_str()) ? "OK" : "ERR cmd-failed";
    }

    if(verb == "EVAL")
    {
        std::string expr;
        std::getline(iss, expr);
        if(!expr.empty() && expr[0] == ' ') expr.erase(0, 1);
        if(expr.empty()) return "ERR no-expr";
        bool ok = false;
        duint v = DbgEval(expr.c_str(), &ok);
        return ok ? ("VAL " + hexNum(v)) : "ERR eval-failed";
    }

    if(verb == "READ")
    {
        std::string expr;
        duint size = 0;
        iss >> expr >> size;
        if(expr.empty() || size == 0) return "ERR usage:READ <expr> <size>";
        if(size > 0x100000) return "ERR size-too-large";
        bool ok = false;
        duint va = DbgEval(expr.c_str(), &ok);
        if(!ok) return "ERR eval-failed";
        std::vector<unsigned char> buf((size_t)size);
        if(!DbgMemRead(va, buf.data(), size)) return "ERR memread-failed";
        return "DATA " + toHex(buf.data(), buf.size());
    }

    if(verb == "WRITE")
    {
        std::string expr, hex;
        iss >> expr >> hex;
        if(expr.empty() || hex.empty()) return "ERR usage:WRITE <expr> <hex>";
        bool ok = false;
        duint va = DbgEval(expr.c_str(), &ok);
        if(!ok) return "ERR eval-failed";
        std::vector<unsigned char> bytes;
        if(!fromHex(hex, bytes)) return "ERR bad-hex";
        if(!DbgMemWrite(va, bytes.data(), bytes.size())) return "ERR memwrite-failed";
        return "OK";
    }

    if(verb == "REGS")
    {
        static const char* regs[] = {
            "cip", "csp", "cbp", "cax", "cbx", "ccx", "cdx", "csi", "cdi"
        };
        std::string out = "REGS";
        for(const char* r : regs)
            out += std::string(" ") + r + "=" + hexNum(DbgValFromString(r));
        return out;
    }

    if(verb == "SCAN")
    {
        // SCAN <hexpattern> : search every committed readable region for the
        // byte pattern; return "HITS <hex> <hex> ..." (capped) or "NONE".
        std::string hex;
        iss >> hex;
        std::vector<unsigned char> pat;
        if(!fromHex(hex, pat) || pat.empty()) return "ERR bad-pattern";

        MEMMAP mm;
        memset(&mm, 0, sizeof(mm));
        if(!DbgMemMap(&mm) || !mm.page) return "ERR memmap-failed";

        const DWORD READABLE = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                               PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        std::string out = "HITS";
        int hits = 0;
        std::vector<unsigned char> buf;
        const duint ov = (duint)pat.size() - 1;
        for(int i = 0; i < mm.count && hits < 256; i++)
        {
            MEMORY_BASIC_INFORMATION& mbi = mm.page[i].mbi;
            if(mbi.State != MEM_COMMIT) continue;
            if(mbi.Protect & PAGE_GUARD) continue;
            if(!(mbi.Protect & READABLE)) continue;
            duint base = (duint)mbi.BaseAddress;
            duint size = (duint)mbi.RegionSize;
            duint pos = 0;
            while(pos < size && hits < 256)
            {
                duint want = size - pos;
                if(want > 0x800000) want = 0x800000; // 8 MiB window
                buf.resize((size_t)want);
                if(DbgMemRead(base + pos, buf.data(), want))
                {
                    for(size_t off = 0; off + pat.size() <= buf.size(); off++)
                    {
                        if(buf[off] == pat[0] && memcmp(buf.data() + off, pat.data(), pat.size()) == 0)
                        {
                            out += " " + hexNum(base + pos + (duint)off);
                            if(++hits >= 256) break;
                        }
                    }
                }
                if(want <= ov) break;
                pos += want - ov;
            }
        }
        BridgeFree(mm.page);
        return hits ? out : "NONE";
    }

    if(verb == "MAP")
    {
        // MAP : list committed regions as "<base>:<size>:<protect>" (hex).
        MEMMAP mm;
        memset(&mm, 0, sizeof(mm));
        if(!DbgMemMap(&mm) || !mm.page) return "ERR memmap-failed";
        std::string out = "MAP";
        for(int i = 0; i < mm.count; i++)
        {
            MEMORY_BASIC_INFORMATION& mbi = mm.page[i].mbi;
            if(mbi.State != MEM_COMMIT) continue;
            out += " " + hexNum((duint)mbi.BaseAddress) + ":" +
                   hexNum((duint)mbi.RegionSize) + ":" + hexNum((duint)mbi.Protect);
        }
        BridgeFree(mm.page);
        return out;
    }

    return "ERR unknown-verb";
}

// ---- one client connection ----------------------------------------------

static void handleClient(SOCKET c)
{
    std::string inbuf;
    char tmp[4096];
    for(;;)
    {
        int n = recv(c, tmp, sizeof(tmp), 0);
        if(n <= 0) break;
        inbuf.append(tmp, n);
        size_t pos;
        while((pos = inbuf.find('\n')) != std::string::npos)
        {
            std::string line = inbuf.substr(0, pos);
            inbuf.erase(0, pos + 1);
            if(!line.empty() && line.back() == '\r') line.pop_back();
            std::string resp = dispatch(line);
            resp.push_back('\n');
            int off = 0;
            while(off < (int)resp.size())
            {
                int s = send(c, resp.data() + off, (int)resp.size() - off, 0);
                if(s <= 0) return;
                off += s;
            }
        }
    }
}

// ---- listener thread -----------------------------------------------------

static void serverLoop(unsigned short port)
{
    WSADATA wsa;
    if(WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
    {
        _plugin_logputs("[" PLUGIN_NAME "] WSAStartup failed");
        return;
    }
    g_listen = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if(g_listen == INVALID_SOCKET)
    {
        _plugin_logputs("[" PLUGIN_NAME "] socket() failed");
        WSACleanup();
        return;
    }
    BOOL yes = TRUE;
    setsockopt(g_listen, SOL_SOCKET, SO_REUSEADDR, (const char*)&yes, sizeof(yes));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    if(bind(g_listen, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR ||
       listen(g_listen, 1) == SOCKET_ERROR)
    {
        _plugin_logprintf("[" PLUGIN_NAME "] bind/listen failed on 127.0.0.1:%u\n", port);
        closesocket(g_listen);
        g_listen = INVALID_SOCKET;
        WSACleanup();
        return;
    }
    _plugin_logprintf("[" PLUGIN_NAME "] listening on 127.0.0.1:%u\n", port);

    while(g_running)
    {
        SOCKET c = accept(g_listen, nullptr, nullptr);
        if(c == INVALID_SOCKET)
            break; // listener closed by plugstop()
        handleClient(c);
        closesocket(c);
    }

    if(g_listen != INVALID_SOCKET)
    {
        closesocket(g_listen);
        g_listen = INVALID_SOCKET;
    }
    WSACleanup();
}

// ---- x64dbg plugin entry points ------------------------------------------

extern "C" __declspec(dllexport) bool pluginit(PLUG_INITSTRUCT* initStruct)
{
    initStruct->pluginVersion = PLUGIN_VERSION;
    initStruct->sdkVersion = PLUG_SDKVERSION;
    strncpy_s(initStruct->pluginName, PLUGIN_NAME, _TRUNCATE);
    g_pluginHandle = initStruct->pluginHandle;
    return true;
}

extern "C" __declspec(dllexport) void plugsetup(PLUG_SETUPSTRUCT* setupStruct)
{
    (void)setupStruct;
    g_running = true;
    g_serverThread = std::thread(serverLoop, (unsigned short)DEFAULT_PORT);
    _plugin_logprintf("[" PLUGIN_NAME "] loaded (control bridge, port %d)\n", DEFAULT_PORT);
}

extern "C" __declspec(dllexport) bool plugstop()
{
    g_running = false;
    if(g_listen != INVALID_SOCKET)
    {
        closesocket(g_listen); // unblock accept()
        g_listen = INVALID_SOCKET;
    }
    if(g_serverThread.joinable())
        g_serverThread.join();
    return true;
}
