"""Summarize one page load: time to READY and the bytes fetched.

Usage: python load_report.py --serve-log <serve.py --log-json file> --run <run_page.py --out folder> [--stage <folder>]
         [--json <out file>]

Times are ms since navigation start: the page's LOADTIME marks (result.json timings, console.log) and `ready`, the
process's `UE_RUN READY <ms>` (or a legacy READY spelling, markers.py), read from the console or from the marker file read
back from OPFS when Shipping prints no log. The server log's first request for the page is the server's navigation start;
bytes are what the server sent, split at READY (before ready, and the whole run).
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
from collections import defaultdict
from pathlib import Path

HERE = Path(__file__).resolve().parent


def _core() -> Path:
    """The platform-neutral run core (markers.py, result_v1.py): Engine/Extras/AgentTools/run in the engine, ../run in an
    job bundle, UE_RUN_CORE to override. Scripts may run under `python -I`, so the path is added by hand."""
    engine = HERE.parents[4] if len(HERE.parents) > 4 else HERE
    for candidate in (os.environ.get("UE_RUN_CORE"), HERE.parent / "run", engine / "Extras" / "AgentTools" / "run", HERE):
        if candidate and (Path(candidate) / "markers.py").is_file():
            return Path(candidate)
    raise SystemExit("load_report: no markers.py (set UE_RUN_CORE to Engine/Extras/AgentTools/run)")


sys.path.insert(0, str(HERE))
sys.path.insert(0, str(_core()))
import markers as M  # noqa: E402


def covered(ranges: list[tuple[int, int]]) -> int:
    """Bytes in the union of inclusive ranges"""
    total, end = 0, -1
    for first, last in sorted(ranges):
        if last <= end:
            continue
        total += last - max(first, end + 1) + 1
        end = last
    return total


def ready_ms_of(console: str, marker_files: list[str]) -> int | None:
    """READY of this load's first navigation, in ms since that navigation, the time base nav0 below uses (review:
    the last READY was a reloaded page's, counted from its own navigation, so a `reload` fixture's bytes before READY
    shrank to its first seconds; result_v1's markers_s.ready is the first READY too).
    The console's first READY wins; without one, the marker file's last run (a file appends across the loads of one
    profile: its last `BOOT page` block is this load's) gives its first READY."""
    # The engine's page bridge prints a bare `UE_RUN READY` (no ms): its time is the line's console stamp from the page's
    # origin, as result_v1 reads it. Without this every byte of the load counted as before READY
    readies = [m for m in M.parse(console, M.console_origin(console)) if m["kind"] == "READY" and m["t"] is not None]
    if readies:
        return round(readies[0]["fields"][0] if readies[0]["fields"] else readies[0]["t"] * 1000)
    for text in marker_files:
        lines = text.splitlines()
        starts = [i for i, line in enumerate(lines)
                  if (M.classify(line) or ("",))[0] == "BOOT" and (M.classify(line)[1].split() or [""])[0] == "page"]
        last_run = "\n".join(lines[starts[-1]:]) if starts else text
        readies = [m for m in M.parse(last_run, None) if m["kind"] == "READY" and m["fields"]]
        if readies:
            return round(readies[0]["fields"][0])
    return None


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--serve-log", required=True)
    parser.add_argument("--run", required=True)
    parser.add_argument("--stage", default=None, help="the served folder, for file sizes")
    parser.add_argument("--json", default=None)
    args = parser.parse_args(argv)
    run = Path(args.run)
    result = json.loads((run / "result.json").read_text(encoding="utf-8")) if (run / "result.json").is_file() else {}
    timings = result.get("timings") or {}
    console = (run / "console.log").read_text(encoding="utf-8", errors="replace") if (run / "console.log").is_file() else ""
    for name, value in re.findall(r"LOADTIME (\w+) (\d+)", console):
        timings.setdefault(name, int(value))
    marker_files = [extra.read_text(encoding="utf-8", errors="replace")
                    for extra in (sorted((run / "opfs").rglob("*.txt")) if (run / "opfs").is_dir() else [])]
    ready_ms = ready_ms_of(console, marker_files)

    log = Path(args.serve_log)
    records = [json.loads(line) for line in log.read_text(encoding="utf-8").splitlines() if line.strip()] if log.is_file() else []
    page = [r for r in records if r["path"].endswith("/index.html") or r["path"] == "/"]
    # The load's first navigation: run_page reopens the page after a stop or a timeout (to read OPFS), and taking the last
    # index.html request moved nav0 past READY and zeroed the bytes before it
    nav0 = page[0]["t0"] if page else (records[0]["t0"] if records else 0)
    records = [r for r in records if r["t0"] >= nav0 - 0.001]
    files = defaultdict(lambda: {"requests": 0, "bytes": 0, "bytes_before_ready": 0, "ranges": [], "enc": None})
    for r in records:
        entry = files[r["path"]]
        entry["requests"] += 1
        entry["bytes"] += r["bytes"]
        entry["enc"] = r["enc"] or entry["enc"]
        if ready_ms is None or (r["t1"] - nav0) * 1000 <= ready_ms:
            entry["bytes_before_ready"] += r["bytes"]
        match = re.match(r"bytes=(\d+)-(\d+)", r["range"] or "")
        if match:
            entry["ranges"].append((int(match.group(1)), int(match.group(2))))
    stage = Path(args.stage) if args.stage else None
    rows = []
    for path, entry in sorted(files.items(), key=lambda kv: -kv[1]["bytes"]):
        size = None
        if stage is not None:
            local = stage / path.lstrip("/")
            size = local.stat().st_size if local.is_file() else None
        rows.append({"path": path, "requests": entry["requests"], "bytes": entry["bytes"],
                     "bytes_before_ready": entry["bytes_before_ready"], "enc": entry["enc"], "size": size,
                     "covered": covered(entry["ranges"]) if entry["ranges"] else None})
    before = sum(r["bytes_before_ready"] for r in rows)
    summary = {
        "timings_ms": timings,
        "ready_ms": ready_ms,
        "interactive_ms": ready_ms,  # an older name, kept for its readers
        "requests": len(records),
        "bytes": sum(r["bytes"] for r in rows),
        "bytes_before_ready": before,
        "bytes_before_interactive": before,
        "last_byte_ms": round((max(r["t1"] for r in records) - nav0) * 1000) if records else None,
        "files": rows,
    }
    if args.json:
        Path(args.json).write_text(json.dumps(summary, indent=1), encoding="utf-8")
    mb = 1e6
    print(f"ready {ready_ms} ms; marks {timings}")
    print(f"{summary['requests']} requests, {summary['bytes'] / mb:.2f} MB sent, {before / mb:.2f} MB before ready")
    for row in rows[:15]:
        extra = f" of {row['size'] / mb:.2f} MB" if row["size"] else ""
        cover = f", {row['covered'] / mb:.2f} MB distinct" if row["covered"] is not None else ""
        print(f"  {row['bytes'] / mb:8.2f} MB{extra} in {row['requests']} req{cover} {row['enc'] or ''} {row['path']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
