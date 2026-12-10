# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"""Minimal MCP client for Live Debug View's debugview_* tools on the engine MCP server (stdlib only).

Command line:
    python ldv.py <operation> [arguments json]      arguments default to stdin when it isn't a terminal
    python ldv.py help
    python ldv.py add_view < spec_wrapped_in_Spec.json
    python ldv.py describe_actor '{"Name": "$Viewer", "Filter": "health"}'

As a module:
    import ldv
    reply = ldv.call("query", {"Spec": {...}})     # parsed JSON reply; raises ldv.ToolError when it has ok=false

Port: LDV_PORT (default 6566, the client), host LDV_HOST (default 127.0.0.1), URL path LDV_PATH (default /mcp, the
server's ServerUrlPath setting). The game needs
-ModelContextProtocolStartServer -ModelContextProtocolPort=N (or ModelContextProtocol.StartServer N in its console).
"""

import atexit
import json
import os
import sys
import threading
import urllib.error
import urllib.request

PROTOCOL_VERSION = "2025-06-18"
TOOL_PREFIX = "debugview_"
# The MCP server's own tools, e.g. call_tool {"toolset_name": "ConsoleToolset.ConsoleToolset", "tool_name": "RunConsoleCommand", "arguments": {"command": "God"}}.
SERVER_TOOLS = ("call_tool", "list_toolsets", "describe_toolsets")


class ToolError(Exception):
    def __init__(self, reply):
        super().__init__(json.dumps(reply))
        self.reply = reply


class Session:
    def __init__(self, port=None, host=None, timeout=60, path=None):
        path = path or os.environ.get("LDV_PATH", "/mcp")
        self.url = "http://%s:%s/%s" % (host or os.environ.get("LDV_HOST", "127.0.0.1"), port or os.environ.get("LDV_PORT", "6566"), path.lstrip("/"))
        self.timeout = timeout
        self.session_id = None
        self.protocol_version = PROTOCOL_VERSION
        self.next_id = 1
        self._lock = threading.RLock()
        try:
            self._initialize()
        except BaseException:
            # The server may already hold a session for us; end it since the caller never gets this object to close.
            self.close()
            raise

    def _headers(self):
        headers = {"Content-Type": "application/json", "Accept": "application/json, text/event-stream"}
        if self.session_id:
            headers["Mcp-Session-Id"] = self.session_id
            headers["MCP-Protocol-Version"] = self.protocol_version
        return headers

    def _post(self, payload):
        headers = self._headers()
        request = urllib.request.Request(self.url, data=json.dumps(payload).encode("utf-8"), headers=headers, method="POST")
        with urllib.request.urlopen(request, timeout=self.timeout) as response:
            self.session_id = response.headers.get("Mcp-Session-Id") or self.session_id
            body = response.read().decode("utf-8")
            if not body.strip():
                return None
            if "text/event-stream" in (response.headers.get("Content-Type") or ""):
                # The reply is the last JSON-RPC message carrying our id.
                messages = [json.loads(line[5:]) for line in body.splitlines() if line.startswith("data:") and line[5:].strip()]
                for message in reversed(messages):
                    if message.get("id") == payload.get("id"):
                        return message
                return messages[-1] if messages else None
            return json.loads(body)

    def _request(self, method, params, retry=True):
        with self._lock:
            payload = {"jsonrpc": "2.0", "id": self.next_id, "method": method, "params": params}
            self.next_id += 1
            try:
                message = self._post(payload)
            except urllib.error.HTTPError as error:
                # 404 means the server no longer knows our session (it restarted): open a new one and retry once.
                if error.code != 404 or not retry or method == "initialize":
                    raise
                self.session_id = None
                self._initialize()
                return self._request(method, params, retry=False)
        if message is None:
            raise RuntimeError("No reply to %s" % method)
        if "error" in message:
            raise RuntimeError("%s failed: %s" % (method, json.dumps(message["error"])))
        return message["result"]

    def _initialize(self):
        self.protocol_version = PROTOCOL_VERSION
        result = self._request("initialize", {
            "protocolVersion": PROTOCOL_VERSION,
            "capabilities": {},
            "clientInfo": {"name": "ldv.py", "version": "1"},
        })
        self.protocol_version = result.get("protocolVersion", PROTOCOL_VERSION)
        self._post({"jsonrpc": "2.0", "method": "notifications/initialized"})

    def close(self):
        """Ends the session on the server; best effort, the server may already be gone."""
        with self._lock:
            if not self.session_id:
                return
            request = urllib.request.Request(self.url, headers=self._headers(), method="DELETE")
            self.session_id = None
            try:
                urllib.request.urlopen(request, timeout=5).close()
            except (urllib.error.URLError, OSError):
                pass

    def call(self, operation, arguments=None, check=True):
        """Calls debugview_<operation> (or one of SERVER_TOOLS as is) and returns its parsed JSON reply."""
        name = operation if operation.startswith(TOOL_PREFIX) or operation in SERVER_TOOLS else TOOL_PREFIX + operation
        result = self._request("tools/call", {"name": name, "arguments": arguments or {}})
        text = "".join(item.get("text", "") for item in result.get("content", []) if item.get("type") == "text")
        try:
            reply = json.loads(text)
        except ValueError:
            reply = {"ok": not result.get("isError", False), "text": text}
        if check and (result.get("isError") or reply.get("ok") is False):
            raise ToolError(reply)
        return reply


_default_session = None
_default_session_lock = threading.Lock()


def call(operation, arguments=None, check=True):
    """Calls a tool on a session shared by this process, opening it on first use."""
    global _default_session
    with _default_session_lock:
        if _default_session is None:
            _default_session = Session()
            atexit.register(_default_session.close)
        session = _default_session
    return session.call(operation, arguments, check)


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    is_help = argv[1] in ("help", TOOL_PREFIX + "help")
    # help takes no arguments, so an open stdin pipe must not block it.
    text = argv[2] if len(argv) > 2 else ("" if is_help or sys.stdin.isatty() else sys.stdin.read())
    arguments = json.loads(text) if text.strip() else {}
    session = None
    try:
        session = Session()
        reply = session.call(argv[1], arguments, check=False)
    except urllib.error.HTTPError as error:
        body = error.read().decode("utf-8", "replace")
        print("MCP server returned HTTP %d %s: %s" % (error.code, error.reason, body), file=sys.stderr)
        return 1
    except urllib.error.URLError as error:
        print("Can't reach the MCP server (%s). Is the game running with -ModelContextProtocolStartServer?" % error, file=sys.stderr)
        return 1
    finally:
        if session is not None:
            session.close()
    if is_help and "reference" in reply:
        print(reply["reference"])
        print(reply.get("expression_reference", ""))
        print("\n".join(reply.get("operations", [])))
    else:
        print(json.dumps(reply, indent=1))
    return 0 if reply.get("ok", True) else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
