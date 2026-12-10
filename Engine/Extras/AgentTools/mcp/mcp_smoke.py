"""A minimal MCP client and the MCP stack's smoke. Standard library only.

  python mcp_smoke.py live --port <port> [--host 127.0.0.1] [--path /mcp] [--call <tool> [--arguments <json>]]
         [--expect-tool <name> ...] [--min-tools N] [--protocol 2025-11-25] [--out <dir>]
  python mcp_smoke.py wait --port <port> [--seconds 300]     (until the server answers initialize; an editor is starting)
  python mcp_smoke.py selftest                              (a fake MCP server in this process: every path of the client)

`live` talks to a running editor's (or game's) MCP server over Streamable HTTP: initialize (with the protocol version),
notifications/initialized, tools/list (every page), optionally one tools/call, then DELETE of the session. It writes
<out>/mcp.json in result.json v1's spirit (pass, reasons, exit_code, server, protocol, tools, call) and prints one line.
The editor is started by the caller with its own port (`-ModelContextProtocolPort=<port>`, run_editor.ps1); the full
gate (UE6's AIAssistant.ModelContextProtocol.* / ToolsetRegistry.* / Toolsets.* automation suites with -nullrhi, then this
live smoke, packaged runs, web) grows on top of this file.
Server defaults in 5.8 and UE6: port 8000, path /mcp, Mcp-Session-Id and Mcp-Protocol-Version headers.
Exit codes: 0 ok, 1 a check failed, 124 the server did not answer in time, 2 a usage error.
"""

from __future__ import annotations

import argparse
import datetime
import json
import sys
import threading
import time
import urllib.error
import urllib.request
from pathlib import Path

PROTOCOL = "2025-11-25"
CLIENT = {"name": "ue59-mcp-smoke", "version": "1"}


class McpError(RuntimeError):
    pass


class Client:
    """JSON-RPC over MCP Streamable HTTP: one POST per message; a JSON or an event-stream answer."""

    def __init__(self, url: str, protocol: str = PROTOCOL, timeout: float = 120.0):
        self.url, self.protocol, self.timeout = url, protocol, timeout
        self.session: str | None = None
        self.negotiated: str | None = None
        self.next_id = 1
        self.log: list[dict] = []

    def _post(self, message: dict) -> dict | None:
        headers = {"Content-Type": "application/json", "Accept": "application/json, text/event-stream"}
        if self.session:
            headers["Mcp-Session-Id"] = self.session
        if self.negotiated:
            headers["Mcp-Protocol-Version"] = self.negotiated
        request = urllib.request.Request(self.url, data=json.dumps(message).encode("utf-8"), headers=headers, method="POST")
        started = time.monotonic()
        try:
            with urllib.request.urlopen(request, timeout=self.timeout) as response:
                self.session = response.headers.get("Mcp-Session-Id") or self.session
                kind = response.headers.get("Content-Type", "")
                body = response.read().decode("utf-8", errors="replace")
                status = response.status
        except urllib.error.HTTPError as error:
            body = error.read().decode("utf-8", errors="replace")
            self.log.append({"method": message.get("method"), "status": error.code, "ms": round((time.monotonic() - started) * 1000)})
            raise McpError(f"{message.get('method')}: HTTP {error.code} {body[:300]}") from None
        self.log.append({"method": message.get("method"), "status": status, "ms": round((time.monotonic() - started) * 1000)})
        if "id" not in message:
            return None  # a notification: 202 with no body
        if "text/event-stream" in kind:
            answer = None
            for line in body.splitlines():  # progress notifications first, then the response with our id
                if line.startswith("data:"):
                    try:
                        data = json.loads(line[5:].strip())
                    except json.JSONDecodeError:
                        continue
                    if data.get("id") == message["id"]:
                        answer = data
            if answer is None:
                raise McpError(f"{message.get('method')}: no response with id {message['id']} in the event stream")
            return answer
        return json.loads(body) if body.strip() else None

    def request(self, method: str, params: dict | None = None) -> dict:
        message = {"jsonrpc": "2.0", "id": self.next_id, "method": method, "params": params or {}}
        self.next_id += 1
        answer = self._post(message) or {}
        if "error" in answer:
            raise McpError(f"{method}: JSON-RPC error {answer['error']}")
        return answer.get("result") or {}

    def notify(self, method: str, params: dict | None = None) -> None:
        self._post({"jsonrpc": "2.0", "method": method, "params": params or {}})

    def initialize(self) -> dict:
        result = self.request("initialize", {"protocolVersion": self.protocol, "capabilities": {}, "clientInfo": CLIENT})
        self.negotiated = result.get("protocolVersion")
        self.notify("notifications/initialized")
        return result

    def tools(self) -> list[dict]:
        tools, cursor = [], None
        for _ in range(100):
            page = self.request("tools/list", {"cursor": cursor} if cursor else {})
            tools += page.get("tools") or []
            cursor = page.get("nextCursor")
            if not cursor:
                break
        return tools

    def call(self, name: str, arguments: dict) -> dict:
        return self.request("tools/call", {"name": name, "arguments": arguments})

    def close(self) -> None:
        if not self.session:
            return
        request = urllib.request.Request(self.url, headers={"Mcp-Session-Id": self.session}, method="DELETE")
        try:
            urllib.request.urlopen(request, timeout=10).read()
        except (urllib.error.URLError, OSError):
            pass


def url_of(args) -> str:
    return f"http://{args.host}:{args.port}{args.path}"


def cmd_live(args) -> int:
    client = Client(url_of(args), args.protocol, args.timeout)
    record = {"utc": datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="seconds"), "url": client.url,
              "requested_protocol": args.protocol, "reasons": [], "warnings": []}
    try:
        init = client.initialize()
        record["server"] = init.get("serverInfo")
        record["protocol"] = client.negotiated
        record["capabilities"] = sorted((init.get("capabilities") or {}).keys())
        tools = client.tools()
        record["tool_count"] = len(tools)
        record["tools"] = sorted(t.get("name", "?") for t in tools)
        if len(tools) < args.min_tools:
            record["reasons"].append(f"{len(tools)} tools, fewer than {args.min_tools}")
        for name in args.expect_tool:
            if name not in record["tools"]:
                record["reasons"].append(f"no tool {name}")
        if args.call:
            result = client.call(args.call, json.loads(args.arguments) if args.arguments else {})
            record["call"] = {"tool": args.call, "is_error": bool(result.get("isError")),
                              "content": [c.get("text", "")[:500] if c.get("type") == "text" else c.get("type")
                                          for c in result.get("content") or []][:10]}
            if result.get("isError"):
                record["reasons"].append(f"tools/call {args.call} returned isError")
    except McpError as error:
        record["reasons"].append(str(error))
    except (urllib.error.URLError, OSError, TimeoutError) as error:
        record["reasons"].append(f"no MCP server at {client.url}: {error}")
        record["unreachable"] = True
    finally:
        client.close()
    record["requests"] = client.log
    record["pass"] = not record["reasons"]
    record["exit_code"] = 0 if record["pass"] else (124 if record.get("unreachable") else 1)
    if args.out:
        Path(args.out).mkdir(parents=True, exist_ok=True)
        (Path(args.out) / "mcp.json").write_text(json.dumps(record, indent=1), encoding="utf-8")
    print(f"mcp_smoke {client.url}: {'PASS' if record['pass'] else 'FAIL ' + '; '.join(record['reasons'])} | server "
          f"{(record.get('server') or {}).get('name')} {(record.get('server') or {}).get('version')} | protocol "
          f"{record.get('protocol')} | {record.get('tool_count')} tools" + (f" | call {args.call}" if args.call else ""))
    return record["exit_code"]


def cmd_wait(args) -> int:
    deadline = time.monotonic() + args.seconds
    while time.monotonic() < deadline:
        client = Client(url_of(args), args.protocol, 10)
        try:
            client.initialize()
            client.close()
            print(f"mcp_smoke wait: {client.url} answers (protocol {client.negotiated})")
            return 0
        except (McpError, urllib.error.URLError, OSError, TimeoutError):
            time.sleep(2)
    print(f"mcp_smoke wait: no answer from {url_of(args)} in {args.seconds:g} s", file=sys.stderr)
    return 124


def fake_server(port_holder: list, broken: bool = False):
    """An in-process MCP server with two tools (and a broken variant whose call fails): the self-test's other end."""
    from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *_):
            pass

        def do_DELETE(self):
            self.send_response(200)
            self.end_headers()

        def do_POST(self):
            message = json.loads(self.rfile.read(int(self.headers.get("Content-Length", 0))) or b"{}")
            method = message.get("method")
            if method != "initialize" and self.headers.get("Mcp-Session-Id") != "s1":
                self.send_response(400)
                self.end_headers()
                return
            if "id" not in message:
                self.send_response(202)
                self.end_headers()
                return
            if method == "initialize":
                result = {"protocolVersion": "2025-11-25", "serverInfo": {"name": "unreal-mcp", "version": "fake"},
                          "capabilities": {"tools": {}}}
            elif method == "tools/list":
                cursor = (message.get("params") or {}).get("cursor")
                result = ({"tools": [{"name": "editor.ping"}], "nextCursor": "p2"} if not cursor
                          else {"tools": [{"name": "editor.echo"}]})
            elif method == "tools/call":
                name = message["params"]["name"]
                result = {"content": [{"type": "text", "text": "pong" if not broken else "toolset failed to load"}],
                          "isError": broken or name not in ("editor.ping", "editor.echo")}
            else:
                result = {}
            body = json.dumps({"jsonrpc": "2.0", "id": message["id"], "result": result}).encode()
            stream = method == "tools/call"  # answer tools/call as an event stream, as the server does with progress
            self.send_response(200)
            self.send_header("Mcp-Session-Id", "s1")
            self.send_header("Content-Type", "text/event-stream" if stream else "application/json")
            data = (b'data: {"jsonrpc":"2.0","method":"notifications/progress","params":{}}\n\ndata: ' + body + b"\n\n"
                    if stream else body)
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

    server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    port_holder.append(server.server_address[1])
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server


def cmd_selftest(_args) -> int:
    failures = []
    for broken in (False, True):
        holder: list = []
        server = fake_server(holder, broken)
        parser = build_parser()
        code = cmd_live(parser.parse_args(["live", "--port", str(holder[0]), "--call", "editor.ping",
                                           "--expect-tool", "editor.echo", "--min-tools", "2"]))
        server.shutdown()
        if code != (1 if broken else 0):
            failures.append(f"{'broken' if broken else 'clean'} server: exit {code}")
    code = cmd_live(build_parser().parse_args(["live", "--port", "9", "--timeout", "3"]))
    if code != 124:
        failures.append(f"no server: exit {code} (want 124)")
    print("mcp_smoke selftest: " + ("PASS" if not failures else "FAIL " + "; ".join(failures)))
    return 1 if failures else 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="command", required=True)
    for name in ("live", "wait"):
        p = sub.add_parser(name)
        p.add_argument("--port", type=int, required=True, help="the server's port")
        p.add_argument("--host", default="127.0.0.1")
        p.add_argument("--path", default="/mcp")
        p.add_argument("--protocol", default=PROTOCOL, help="protocolVersion to request (UE6 follows 2026-07-28)")
        p.add_argument("--timeout", type=float, default=120.0)
        if name == "live":
            p.add_argument("--call", default="", help="one tools/call after the listing")
            p.add_argument("--arguments", default="", help="the call's arguments as JSON")
            p.add_argument("--expect-tool", action="append", default=[], help="a tool that must be listed (repeatable)")
            p.add_argument("--min-tools", type=int, default=1)
            p.add_argument("--out", default="")
        else:
            p.add_argument("--seconds", type=float, default=300)
    sub.add_parser("selftest")
    return parser


def main(argv=None) -> int:
    args = build_parser().parse_args(argv)
    return {"live": cmd_live, "wait": cmd_wait, "selftest": cmd_selftest}[args.command](args)


if __name__ == "__main__":
    sys.exit(main())
