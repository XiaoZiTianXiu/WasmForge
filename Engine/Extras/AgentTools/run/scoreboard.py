"""A scoreboard of measured results: an append-only ledger and the Markdown page generated from it.

Usage:
  python scoreboard.py [--dir <folder>] add <run dir or result.json> [...] [--batch <label>] [--note "..."]
  python scoreboard.py [--dir <folder>] boot <boot run dirs> --profile cold|warm      (row 6 as a median of several runs)
  python scoreboard.py [--dir <folder>] value --axis 2 --value "52.0 MB raw, 10.7 MB Brotli" --number 10.7 \
         --machine <name> --config Shipping --commit <sha> --source <path> [--note "..."]      (axes no run measures)
  python scoreboard.py [--dir <folder>] retract --source <path> --reason "..."
  python scoreboard.py [--dir <folder>] render

Ported from the large-game web port's Tools/web/scoreboard.py (2026-10-31) with engine axes in place of the large-game web port's game axes. `add` reads a
result.json v1 (webrun.py or native_run.py) and records every axis it measures: 1 (bytes before READY), 6 (start-up), 7
(frame time), 8 (hitches), 9 (memory), 13 (robustness). Only passing runs are recorded, unless --failed. The ledger is
<dir>/scoreboard.jsonl and the page <dir>/scoreboard.md; <dir> is --dir, else UE_SCOREBOARD_DIR, else ./Saved/Scoreboard.
Per axis the page shows the best entry for each measuring setup (machine, configuration, browser or native RHI, network,
profile), because values from different setups do not compare. Lower is better on every ranking number.
"""

from __future__ import annotations

import argparse
import datetime
import json
import os
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import result_v1  # noqa: E402

VALIDATION = Path(os.environ.get("UE_SCOREBOARD_DIR") or Path.cwd() / "Saved" / "Scoreboard")
LEDGER = VALIDATION / "scoreboard.jsonl"
PAGE = VALIDATION / "scoreboard.md"
# (axis, name, metric, target): the web platform's yardsticks; a project may keep its own targets
AXES = [
    (1, "Download, first play", "bytes on the wire before READY, cold profile, after transport compression", "per project"),
    (2, "wasm", "Shipping wasm bytes raw and Brotli q11 (size report)", "per project"),
    (3, "Shaders", "WGSL bytes raw and Brotli; pipelines created before and after READY", "per project"),
    (6, "Start-up", "time to READY, cold and warm, per network profile; boot phases", "per project"),
    (7, "Frame time", "p50, p95, p99 after READY (idle, perf, soak fixtures); share over 2x median; per thread", "p95 <= 25 ms"),
    (8, "Hitches", "worst frame after READY; frames over 100 ms per minute", "worst <= 100 ms"),
    (9, "Memory", "wasm heap peak (web) or process private bytes (native)", "per project"),
    (11, "Look", "CIEDE2000 and SSIM per shot against native (the look core)", "inside native's A/A spread"),
    (13, "Robustness", "WebGPU errors; device lost; aborts; UE_RUN ERROR; stub hits", "all 0"),
    (14, "Reach", "pass matrix: browser x OS x GPU tier", "Chrome and Edge on desktop"),
]
MB = 1e6
BOOT_FIXTURES = ("boot",)
FRAME_FIXTURES = ("idle", "perf", "soak")


def setup_of(result: dict) -> dict:
    """The measuring setup: what makes two values comparable."""
    run, build, machine = result.get("run") or {}, result.get("build") or {}, result.get("machine") or {}
    browser = result.get("browser") or {}
    agent = browser.get("userAgent", "") if isinstance(browser, dict) else ""
    found = re.search(r"Chrome/(\S+)", agent)
    chrome = found.group(1) if found else "?"
    versions = ((browser.get("uaData") or {}) if isinstance(browser.get("uaData"), dict) else {}).get("fullVersionList") or []
    chrome = next((v["version"] for v in versions if v.get("brand") in ("Google Chrome", "Chromium", "HeadlessChrome")), chrome)
    where = f"Chrome {chrome} {'headed' if run.get('headed') else 'headless'}" if run.get("url") else f"native {run.get('rhi')}"
    if run.get("cpus"):
        where += f" {run['cpus']} CPUs"
    config = build.get("config") or (result.get("config") or {}).get("build_config") or "?"
    profile = "cold" if run.get("profile") == "pair" else run.get("profile")  # runs from before webrun named a pair's cold load
    name = machine.get("station") or (f"cloud {machine['ema_pool']}" if machine.get("ema_pool") else None)
    if not name and "aws" in str(machine.get("os") or ""):  # a cloud host: name it by its GPU, not its container id
        name = f"cloud ({machine.get('gpu') or 'cpu'})"
    return {"machine": name or machine.get("host"), "config": config, "where": where,
            "net": run.get("net"), "profile": profile}


def commit_of(result: dict) -> str | None:
    build = result.get("build") or {}
    stamp = build.get("stamp") or {}
    git = build.get("git") or stamp.get("tree") or {}
    return (git or {}).get("describe") or ((git or {}).get("commit") or "")[:10] or None


def entries_from(result: dict, source: str) -> list[dict]:
    """One ledger entry per axis the run measures: value (text), number (the ranking number, lower is better)."""
    out = []
    marks, frames = result.get("markers_s") or {}, result.get("frames_v1") or {}
    bytes_, memory, count = (result.get(k) or {} for k in ("bytes", "memory", "counters"))
    fixture = (result.get("run") or {}).get("fixture")

    def add(axis, value, number):
        out.append({"axis": axis, "value": value, "number": number})

    before = bytes_.get("before_ready", bytes_.get("before_interactive"))
    if before is not None and (result.get("run") or {}).get("profile") in ("cold", "pair", None):
        add(1, f"{before / MB:.1f} MB", before)
    if marks.get("ready") is not None and fixture not in BOOT_FIXTURES:  # boot runs go through `boot` (a median)
        boot = marks.get("boot") or {}
        phases = ", ".join(f"{k} {v:.1f}" for k, v in boot.items() if v is not None)
        add(6, f"ready {marks['ready']:.1f} s ({phases})", marks["ready"])
    if frames.get("count") and fixture in FRAME_FIXTURES and not frames.get("capped"):
        threads = ", ".join(f"{k} {v:.1f}" for k, v in (frames.get("threads_p50_ms") or {}).items())
        add(7, f"p50 {frames['p50_ms']:.1f} / p95 {frames['p95_ms']:.1f} / p99 {frames['p99_ms']:.1f} ms, "
               f"{frames['over_2x_median_wall_share']:.1%} over 2x ({fixture}; threads p50 {threads or 'n/a'})", frames["p95_ms"])
        add(8, f"worst {frames['max_ms']:.0f} ms, {frames.get('over_100ms_per_min')} over 100 ms per min", frames["max_ms"])
    heap = memory.get("heap_peak_bytes") or memory.get("wasm_buffer_peak_bytes") or memory.get("process_peak_bytes")
    if heap:
        add(9, f"peak {heap / 2**30:.2f} GiB ({'wasm heap' if memory.get('heap_peak_bytes') or memory.get('wasm_buffer_peak_bytes') else 'process private'})", heap)
    errors = len(count.get("errors_reported") or [])
    robust = (count.get("webgpu_errors") or 0) + int(bool(count.get("device_lost"))) + len(count.get("aborts") or []) \
        + errors + (count.get("stub_hits") or 0) + (count.get("oodle_stub_hits") or 0)
    add(13, f"WebGPU errors {count.get('webgpu_errors') or 0}, device lost {int(bool(count.get('device_lost')))}, aborts "
            f"{len(count.get('aborts') or [])}, UE_RUN ERROR {errors}, stub hits {count.get('stub_hits') or 0}, "
            f"Oodle stubs {count.get('oodle_stub_hits') or 0}", robust)
    stamp = {"utc": datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="seconds"), "source": source,
             "setup": setup_of(result), "commit": commit_of(result), "fixture": fixture}
    return [{**stamp, **entry} for entry in out]


def load_ledger() -> list[dict]:
    if not LEDGER.is_file():
        return []
    return [json.loads(line) for line in LEDGER.read_text(encoding="utf-8").splitlines() if line.strip()]


def append(entries: list[dict]) -> None:
    LEDGER.parent.mkdir(parents=True, exist_ok=True)
    with LEDGER.open("a", encoding="utf-8") as handle:
        for entry in entries:
            handle.write(json.dumps(entry) + "\n")


def setup_text(setup: dict) -> str:
    parts = [setup.get("machine") or "?", setup.get("config") or "?", setup.get("where") or "?"]
    if setup.get("net") not in (None, "none"):
        parts.append(f"net {setup['net']}")
    if setup.get("profile") not in (None, "cold"):
        parts.append(setup["profile"])
    return " / ".join(parts)


def render() -> str:
    ledger = load_ledger()
    lines = ["# Scoreboard", "",
             "Generated by `scoreboard.py render` from `scoreboard.jsonl` (append-only). Do not edit by hand: add a result "
             "with `scoreboard.py add <run>` or a measured value with `scoreboard.py value`. One row per axis and measuring "
             "setup (machine / configuration / browser or native RHI / network / profile), showing that setup's best value: "
             "values from different setups do not compare. Frame times at the frame cap or vsync are not recorded.", "",
             "| # | Axis | v1 target | Best value | Setup | Commit | Result | Date |", "|---|---|---|---|---|---|---|---|"]
    for axis, name, _metric, target in AXES:
        best: dict[str, dict] = {}
        # a retraction hides the entries of its source recorded before it (a later re-add shows again)
        retracted: dict[str, int] = {}  # source -> ledger position of its last retraction
        for position, e in enumerate(ledger):
            if e.get("retract"):
                retracted[e["source"]] = position
        for position, entry in enumerate(ledger):
            if entry.get("retract") or position < retracted.get(entry.get("source"), -1):
                continue
            if entry["axis"] != axis:
                continue
            key = setup_text(entry.get("setup") or {}) + f" [{entry.get('fixture') or '-'}]"
            if key not in best or (entry.get("number") is not None and (best[key].get("number") is None
                                                                        or entry["number"] < best[key]["number"])):
                best[key] = entry
        if not best:
            lines.append(f"| {axis} | {name} | {target} | | | | | |")
        for key, entry in sorted(best.items()):
            note = f" ({entry['note']})" if entry.get("note") else ""
            lines.append(f"| {axis} | {name} | {target} | {entry['value']}{note} | {key} | {entry.get('commit') or ''} | "
                         f"`{entry.get('source') or ''}` | {entry['utc'][:10]} |")
    lines += ["", "Metrics:", ""]
    lines += [f"{axis}. **{name}**: {metric}." for axis, name, metric, _target in AXES]
    return "\n".join(lines) + "\n"


def cmd_add(args) -> int:
    added = []
    missing = 0
    for item in args.runs:
        path = Path(item)
        run = path.parent if path.is_file() else path
        result = result_v1._load(run / "result.json")
        if not result or result.get("schema") != 1:
            # Returning here dropped the runs already listed as recorded; skip this one, record the rest
            print(f"scoreboard: {run} has no result.json v1: not recorded", file=sys.stderr)
            missing += 1
            continue
        if not result.get("pass") and not args.failed:
            print(f"scoreboard: {run} did not pass ({'; '.join(result.get('reasons') or [])}); --failed records it anyway")
            continue
        entries = entries_from(result, str(run))
        for entry in entries:
            entry.update(batch=args.batch, note=args.note)
        added += entries
        print(f"{run}: axes {', '.join(str(e['axis']) for e in entries)}")
    append(added)
    PAGE.write_text(render(), encoding="utf-8")
    return 2 if missing else 0


def cmd_boot(args) -> int:
    """Row 6 as a median over N boot runs of one profile (cold and warm are named apart; a single boot is mostly cache)."""
    results = []
    for item in args.runs:
        run = Path(item)
        result = result_v1._load((run.parent if run.is_file() else run) / "result.json")
        if result and result.get("schema") == 1:
            results.append(result)
    phases = ("engine_init", "map_loaded", "first_frame")

    def median(values):
        values = sorted(v for v in values if v is not None)
        return values[len(values) // 2] if values else None

    marks = [r.get("markers_s") or {} for r in results]
    inter = median(m.get("ready") for m in marks)
    phase_medians = {p: median((m.get("boot") or {}).get(p) for m in marks) for p in phases}
    if not results or all(v is None for v in phase_medians.values()):
        print("scoreboard boot: no boot markers in those runs", file=sys.stderr)
        return 2
    head = f"ready {inter:.1f} s" if inter is not None else "READY not reached"
    mb = median((r.get("bytes") or {}).get("before_ready", (r.get("bytes") or {}).get("before_interactive")) for r in results)
    value = (f"{args.profile}, median of {len(results)}: {head}; "
             + ", ".join(f"{p} {v:.1f}" for p, v in phase_medians.items() if v is not None)
             + (f"; {mb / 1e6:.1f} MB before ready" if mb is not None else ""))
    setup = {**setup_of(results[0]), "profile": args.profile}
    entry = {"utc": datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="seconds"),
             "source": ", ".join(str(Path(r)) for r in args.runs[:3]) + (" ..." if len(args.runs) > 3 else ""),
             "setup": setup, "commit": commit_of(results[0]), "fixture": "boot", "axis": 6, "value": value,
             "number": inter if inter is not None else phase_medians.get("first_frame"), "batch": args.batch, "note": args.note}
    append([entry])
    PAGE.write_text(render(), encoding="utf-8")
    print(value)
    return 0


def cmd_retract(args) -> int:
    """Hide every entry with this source from the page (the ledger keeps them, with this retraction and its reason)."""
    append([{"utc": datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="seconds"), "retract": True,
             "source": args.source, "axis": None, "note": args.reason}])
    PAGE.write_text(render(), encoding="utf-8")
    return 0


def cmd_value(args) -> int:
    entry = {"utc": datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="seconds"), "source": args.source,
             "setup": {"machine": args.machine, "config": args.config, "where": args.where, "net": None, "profile": None},
             "commit": args.commit, "fixture": None, "axis": args.axis, "value": args.value, "number": args.number,
             "batch": args.batch, "note": args.note}
    append([entry])
    PAGE.write_text(render(), encoding="utf-8")
    return 0


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--dir", default=None, help="the ledger folder (default UE_SCOREBOARD_DIR, else ./Saved/Scoreboard)")
    sub = parser.add_subparsers(dest="command", required=True)
    add = sub.add_parser("add")
    add.add_argument("runs", nargs="+")
    add.add_argument("--batch", default=None)
    add.add_argument("--note", default="")
    add.add_argument("--failed", action="store_true")
    value = sub.add_parser("value")
    value.add_argument("--axis", type=int, required=True, choices=[a[0] for a in AXES])
    value.add_argument("--value", required=True)
    value.add_argument("--number", type=float, default=None, help="the ranking number, lower is better")
    value.add_argument("--machine", required=True)
    value.add_argument("--config", required=True)
    value.add_argument("--where", default="size report")
    value.add_argument("--commit", default=None)
    value.add_argument("--source", required=True)
    value.add_argument("--batch", default=None)
    value.add_argument("--note", default="")
    boot = sub.add_parser("boot", help="row 6 as the median of several boot runs of one profile")
    boot.add_argument("runs", nargs="+")
    boot.add_argument("--profile", required=True, choices=["cold", "warm"])
    boot.add_argument("--batch", default=None)
    boot.add_argument("--note", default="")
    retract = sub.add_parser("retract", help="hide the entries of one source (with a reason)")
    retract.add_argument("--source", required=True)
    retract.add_argument("--reason", required=True)
    sub.add_parser("render")
    args = parser.parse_args(argv)
    global VALIDATION, LEDGER, PAGE
    if args.dir:
        VALIDATION = Path(args.dir)
        LEDGER, PAGE = VALIDATION / "scoreboard.jsonl", VALIDATION / "scoreboard.md"
    PAGE.parent.mkdir(parents=True, exist_ok=True)
    if args.command == "render":
        PAGE.write_text(render(), encoding="utf-8")
        return 0
    return {"add": cmd_add, "value": cmd_value, "boot": cmd_boot, "retract": cmd_retract}[args.command](args)


if __name__ == "__main__":
    sys.exit(main())
