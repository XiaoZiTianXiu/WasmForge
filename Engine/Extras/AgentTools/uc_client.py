"""Stdlib client for Unreal Console: start a host, wait for it, talk to its daemon or its MCP server.

  python uc_client.py start  --project <P.uproject> [--host auto|standalone|editor] [--mode daemon|mcp|both]
                             [--mcp-port N] [--engine <Engine dir>] [--seconds 300] [-- <extra host args>]
  python uc_client.py daemon --marker <daemon-<pid>.json> <command ...>      (ping, help, listcommandlets, gc, cmd <x>,
                                                                             mount-plugin <P>, <Commandlet> [args], quit)
  python uc_client.py wait   --port <mcp port> [--seconds 300]               (MCP initialize answers: the host is ready)
  python uc_client.py tools  --port <mcp port>                               (list_toolsets: every toolset and its tools)
  python uc_client.py call   --port <mcp port> <Toolset> <Tool> [<json arguments>]
  python uc_client.py smoke  --project <P.uproject> [--host ...] --mcp-port N   (start both, a read over each, quit)
  python uc_client.py run    --project <P.uproject> [--host ...] -- -run=<Commandlet> [args]   (one-shot, exit code)

Hosts: `standalone` is the monolithic `UnrealConsole.exe` (Engine/Binaries/Win64, or <Project>/Binaries/Win64 when built
with -project=); `editor` is `UnrealEditor-Cmd.exe <project> -unrealconsole`, which needs no extra build but a project
that enables the UnrealConsoleRuntime plugin. `auto` takes the standalone exe when it exists.

Readiness is the daemon's marker file (it carries the port and the per-session token, owner-only) or an MCP `initialize`
that answers; never a fixed sleep. Only `initialize` and `ping` are retried: a mutation (`call`, a commandlet, `cmd`) is
sent once, and a lost answer is reported, not repeated. Output is JSON on stdout; the exit code is 0 for an ok answer.
"""

import argparse
import json
import os
import socket
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "mcp"))
import mcp_smoke  # noqa: E402  (the Streamable HTTP client next to this file)

ENGINE_DIR = Path(__file__).resolve().parents[2]
CLIENT = {"name": "ue59-uc-client", "version": "1"}


def emit(obj, code=0):
    print(json.dumps(obj, indent=1))
    return code


def host_command(args):
    engine = Path(args.engine) if args.engine else ENGINE_DIR
    project = Path(args.project).resolve() if args.project else None
    candidates = []
    if project:
        candidates.append(project.parent / "Binaries" / "Win64" / "UnrealConsole.exe")
    candidates.append(engine / "Binaries" / "Win64" / "UnrealConsole.exe")
    standalone = next((c for c in candidates if c.exists()), None)
    host = args.host
    if host == "auto":
        host = "standalone" if standalone else "editor"
    if host == "standalone":
        if not standalone:
            raise SystemExit(f"no UnrealConsole.exe in {', '.join(map(str, candidates))}; build it or use --host editor")
        cmd = [str(standalone)] + ([f"-projectdir={project.parent.as_posix()}"] if project else [])
    else:
        if not project:
            raise SystemExit("--host editor needs --project (a project that enables UnrealConsoleRuntime)")
        cmd = [str(engine / "Binaries" / "Win64" / "UnrealEditor-Cmd.exe"), project.as_posix(), "-unrealconsole", "-nullrhi"]
    return host, cmd, project


def no_dialog_flags():
    if os.name != "nt":
        return {}
    import ctypes
    ctypes.windll.kernel32.SetErrorMode(0x0001 | 0x0002)  # children inherit: a crash is an exit code, never a box
    return {"creationflags": subprocess.CREATE_NO_WINDOW}


def cmd_start(args):
    host, cmd, project = host_command(args)
    saved = (project.parent if project else ENGINE_DIR) / "Saved" / "UnrealConsole"
    saved.mkdir(parents=True, exist_ok=True)
    marker = saved / f"daemon-client-{os.getpid()}-{int(time.time())}.json"
    if args.mode in ("daemon", "both"):
        cmd += ["-daemon", f"-marker={marker.as_posix()}"]
    if args.mode in ("mcp", "both"):
        cmd += ["-mcp", f"-mcp-port={args.mcp_port}"]
    cmd += ["-unattended", "-nopause", "-nosplash"] + args.extra
    log = saved / f"client-{int(time.time())}.log"
    with open(log, "wb") as out:
        proc = subprocess.Popen(cmd, stdout=out, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, **no_dialog_flags())
    started = time.monotonic()
    ready = {}
    while time.monotonic() - started < args.seconds:
        if proc.poll() is not None:
            return emit({"ok": False, "error": f"host exited {proc.returncode} before it was ready", "log": str(log),
                         "cmd": cmd}, 1)
        if args.mode in ("daemon", "both") and "daemon" not in ready and marker.exists():
            try:
                ready["daemon"] = json.loads(marker.read_text(encoding="utf-8"))
            except ValueError:
                pass  # written but not complete yet
        if args.mode in ("mcp", "both") and "mcp" not in ready and mcp_ready(args.mcp_port, timeout=5):
            ready["mcp"] = {"url": f"http://127.0.0.1:{args.mcp_port}/mcp"}
        if all(k in ready for k in {"daemon": ["daemon"], "mcp": ["mcp"], "both": ["daemon", "mcp"]}[args.mode]):
            ready.get("daemon", {}).pop("token", None)  # never print the token
            return emit({"ok": True, "host": host, "pid": proc.pid, "marker": str(marker) if "daemon" in ready else None,
                         "ready_s": round(time.monotonic() - started, 1), "ready": ready, "log": str(log)})
        time.sleep(0.25)
    proc.kill()
    return emit({"ok": False, "error": f"not ready after {args.seconds} s (killed)", "log": str(log), "cmd": cmd}, 1)


def daemon_request(marker_path, command, timeout):
    marker = json.loads(Path(marker_path).read_text(encoding="utf-8"))
    with socket.create_connection(("127.0.0.1", int(marker["port"])), timeout=timeout) as sock:
        sock.sendall(f"{marker['token']} {command}\n".encode("utf-8"))
        chunks = []
        while True:
            data = sock.recv(65536)
            if not data:
                break
            chunks.append(data)
    text = b"".join(chunks).decode("utf-8", errors="replace").strip()
    try:
        return json.loads(text)
    except ValueError:
        return {"ok": False, "error": "answer is not JSON", "text": text[:2000]}


def cmd_daemon(args):
    command = " ".join(args.command)
    tries = 3 if command.strip().lower() == "ping" else 1  # only the health check is retried
    for attempt in range(tries):
        try:
            answer = daemon_request(args.marker, command, args.timeout)
            return emit(answer, 0 if answer.get("ok") else 1)
        except (OSError, ValueError, KeyError) as error:
            if attempt + 1 == tries:
                return emit({"ok": False, "error": f"{type(error).__name__}: {error}",
                             "note": "not retried" if tries == 1 else "ping failed 3 times"}, 1)
            time.sleep(1)


def mcp_client(port, timeout=120.0):
    client = mcp_smoke.Client(f"http://127.0.0.1:{port}/mcp", timeout=timeout)
    mcp_smoke.CLIENT.update(CLIENT)
    return client


def mcp_ready(port, timeout=5.0):
    client = mcp_client(port, timeout)
    try:
        client.initialize()
        return True
    except (mcp_smoke.McpError, OSError, ValueError):
        return False
    finally:
        client.close()


def cmd_wait(args):
    started = time.monotonic()
    while time.monotonic() - started < args.seconds:
        if mcp_ready(args.port):
            return emit({"ok": True, "port": args.port, "ready_s": round(time.monotonic() - started, 1)})
        time.sleep(1)
    return emit({"ok": False, "error": f"no MCP answer on port {args.port} after {args.seconds} s"}, 1)


def tool_text(result):
    """call_tool's content: the first text item, parsed as JSON when it is JSON."""
    for item in result.get("content") or []:
        if item.get("type") == "text":
            try:
                return json.loads(item["text"])
            except ValueError:
                return item["text"]
    return result


def cmd_tools(args):
    client = mcp_client(args.port)
    try:
        client.initialize()
        return emit({"ok": True, "toolsets": tool_text(client.call("list_toolsets", {}))})
    except mcp_smoke.McpError as error:
        return emit({"ok": False, "error": str(error)}, 1)
    finally:
        client.close()


def cmd_call(args):
    arguments = json.loads(args.arguments) if args.arguments else {}
    client = mcp_client(args.port, args.timeout)
    try:
        client.initialize()
        result = client.call("call_tool", {"toolset_name": args.toolset, "tool_name": args.tool, "arguments": arguments})
    except (mcp_smoke.McpError, OSError) as error:
        return emit({"ok": False, "error": str(error), "note": "sent once, not retried"}, 1)
    finally:
        client.close()
    return emit({"ok": not result.get("isError"), "result": tool_text(result)}, 1 if result.get("isError") else 0)


def cmd_run(args):
    _, cmd, _ = host_command(args)
    cmd += ["-unattended", "-nopause", "-nosplash"] + args.extra
    started = time.monotonic()
    proc = subprocess.run(cmd, stdin=subprocess.DEVNULL, capture_output=True, **no_dialog_flags())
    tail = proc.stdout.decode("utf-8", errors="replace").splitlines()[-40:]
    return emit({"ok": proc.returncode == 0, "exit_code": proc.returncode, "seconds": round(time.monotonic() - started, 1),
                 "cmd": cmd, "stdout_tail": tail}, 0 if proc.returncode == 0 else 1)


def cmd_smoke(args):
    """start --mode both, then ping, listcommandlets, DumpAsset, the MCP tool list and GetProcessInfo, then quit."""
    import contextlib
    import io
    report = {"steps": []}

    def step(name, fn):
        buf = io.StringIO()
        started = time.monotonic()
        with contextlib.redirect_stdout(buf):
            code = fn()
        text = buf.getvalue()
        try:
            answer = json.loads(text)
        except ValueError:
            answer = text[-2000:]
        report["steps"].append({"step": name, "exit": code, "s": round(time.monotonic() - started, 2), "answer": answer})
        return code, answer

    args.mode = "both"
    code, started = step("start", lambda: cmd_start(args))
    if code != 0:
        return emit(report | {"ok": False}, 1)
    marker = started["marker"]

    def daemon(*words):
        return lambda: cmd_daemon(argparse.Namespace(marker=marker, timeout=600, command=list(words)))

    step("ping", daemon("ping"))
    step("listcommandlets", daemon("listcommandlets"))
    step("DumpAsset", daemon("DumpAsset", "-AssetPath=/Engine/BasicShapes/Cube", "-Out=uc-smoke-cube.json"))
    _, tools = step("tools", lambda: cmd_tools(argparse.Namespace(port=args.mcp_port)))
    text = json.dumps(tools)
    report["uc_toolsets_listed"] = {name: name in text for name in ("UnrealConsoleHostToolset", "UnrealConsoleAssetToolset")}
    host_toolset = next((t for t in text.replace("\\n", "\n").split() if t.endswith("UnrealConsoleHostToolset:")), "").rstrip(":")
    if host_toolset:
        step("GetProcessInfo", lambda: cmd_call(argparse.Namespace(port=args.mcp_port, timeout=120, toolset=host_toolset,
                                                                   tool="GetProcessInfo", arguments="")))
    step("quit", daemon("quit"))
    ok = all(s["exit"] == 0 for s in report["steps"]) and all(report["uc_toolsets_listed"].values())
    return emit(report | {"ok": ok}, 0 if ok else 1)


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    extra = []
    if "--" in argv:
        at = argv.index("--")
        argv, extra = argv[:at], argv[at + 1:]
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="verb", required=True)
    for name in ("start", "run", "smoke"):
        p = sub.add_parser(name)
        p.add_argument("--project", default="")
        p.add_argument("--host", choices=["auto", "standalone", "editor"], default="auto")
        p.add_argument("--engine", default="", help="the Engine folder (default: the one this file is in)")
        if name in ("start", "smoke"):
            p.add_argument("--mode", choices=["daemon", "mcp", "both"], default="daemon")
            p.add_argument("--mcp-port", type=int, default=8000)
            p.add_argument("--seconds", type=float, default=300)
    p = sub.add_parser("daemon")
    p.add_argument("--marker", required=True)
    p.add_argument("--timeout", type=float, default=600)
    p.add_argument("command", nargs=argparse.REMAINDER, help="the request; arguments that start with - pass through")
    p = sub.add_parser("wait")
    p.add_argument("--port", type=int, required=True)
    p.add_argument("--seconds", type=float, default=300)
    p = sub.add_parser("tools")
    p.add_argument("--port", type=int, required=True)
    p = sub.add_parser("call")
    p.add_argument("--port", type=int, required=True)
    p.add_argument("--timeout", type=float, default=600)
    p.add_argument("toolset")
    p.add_argument("tool")
    p.add_argument("arguments", nargs="?", default="")
    args = parser.parse_args(argv)
    args.extra = extra
    return {"start": cmd_start, "run": cmd_run, "smoke": cmd_smoke, "daemon": cmd_daemon, "wait": cmd_wait, "tools": cmd_tools,
            "call": cmd_call}[args.verb](args)


if __name__ == "__main__":
    sys.exit(main())
