"""Unreal Engine 5.9 instance registry for agents.

  python ue_instances.py list [--project <.uproject or name>] [--json] [--keep-stale]
  python ue_instances.py connect [--project <p>] [--kind editor|game|commandlet|program]   prints one instance's MCP URL

Every process in agent mode (and the MCP server of any editor) keeps %LOCALAPPDATA%/UnrealEngine/Instances/<pid>.json while
it runs: pid, exe, kind, project, log and result paths, ready flag, ports (mcp, unreal_console, ...). A file whose process is
gone is stale and is deleted here (unless --keep-stale). Standard library only. Exit 0 found, 1 none, 2 usage.
"""
import argparse, json, os, sys


def directory():
    base = os.environ.get("LOCALAPPDATA") or os.path.expanduser("~")
    return os.path.join(base, "UnrealEngine", "Instances")


def alive(pid):
    if os.name == "nt":
        import ctypes
        PROCESS_QUERY_LIMITED_INFORMATION = 0x1000
        h = ctypes.windll.kernel32.OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, False, int(pid))
        if not h:
            return False
        code = ctypes.c_ulong()
        ok = ctypes.windll.kernel32.GetExitCodeProcess(h, ctypes.byref(code))
        ctypes.windll.kernel32.CloseHandle(h)
        return bool(ok) and code.value == 259  # STILL_ACTIVE
    try:
        os.kill(int(pid), 0)
        return True
    except OSError:
        return False


def load(keep_stale=False):
    d = directory()
    out = []
    if not os.path.isdir(d):
        return out
    for name in sorted(os.listdir(d)):
        if not name.endswith(".json"):
            continue
        path = os.path.join(d, name)
        try:
            with open(path, encoding="utf-8") as f:
                rec = json.load(f)
        except (OSError, ValueError):
            continue
        pid = rec.get("pid") or name[:-5]
        if not str(pid).isdigit() or not alive(pid):
            if not keep_stale:
                try:
                    os.remove(path)
                except OSError:
                    pass
            continue
        rec["_file"] = path
        out.append(rec)
    return out


def matches(rec, project, kind):
    if kind and rec.get("kind") != kind:
        return False
    if project:
        p = project.lower().replace("\\", "/")
        names = [str(rec.get(k) or "").lower().replace("\\", "/") for k in ("project", "project_name", "projectName")]
        return any(n and (n == p or n.endswith("/" + p) or n.endswith("/" + p + ".uproject") or os.path.basename(n) == p) for n in names)
    return True


def mcp_url(rec):
    if rec.get("mcp_url") or rec.get("mcpUrl"):
        return rec.get("mcp_url") or rec.get("mcpUrl")
    port = (rec.get("ports") or {}).get("mcp")
    return f"http://127.0.0.1:{port}/mcp" if port else None


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name in ("list", "connect"):
        s = sub.add_parser(name)
        s.add_argument("--project")
        s.add_argument("--kind")
        s.add_argument("--json", action="store_true")
        s.add_argument("--keep-stale", action="store_true")
    a = ap.parse_args(argv)
    recs = [r for r in load(a.keep_stale) if matches(r, a.project, a.kind)]
    if a.cmd == "list":
        if a.json:
            print(json.dumps(recs, indent=1))
        else:
            for r in recs:
                ports = ", ".join(f"{k} {v}" for k, v in (r.get("ports") or {}).items())
                print(f"{r.get('pid')}\t{r.get('kind', '?')}\t{'ready' if r.get('ready') else 'starting'}\t"
                      f"{r.get('project') or r.get('project_name') or '-'}\t{ports or '-'}")
        return 0 if recs else 1
    with_mcp = [r for r in recs if mcp_url(r)]
    if not with_mcp:
        print("no running instance with an MCP server matches", file=sys.stderr)
        return 1
    if len(with_mcp) > 1:
        print(f"{len(with_mcp)} instances match; the newest is printed (use --project/--kind to pick)", file=sys.stderr)
    with_mcp.sort(key=lambda r: str(r.get("start_utc") or r.get("startTimeUtc") or ""))
    print(mcp_url(with_mcp[-1]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
