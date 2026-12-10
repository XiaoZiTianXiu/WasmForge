"""result.json v1 for one UE run, browser or native (markers in markers.py).

Usage: python result_v1.py <run folder> [--context <context.json>] [--fixture <name>] [--write]

Markers follow the engine contract (UE_RUN ...; older spellings are still read); game sections (gameplay, pilot) left to projects. It builds v1 from what a run leaves: run_page.py's or native_run.py's
raw keys, console.log (every line stamped `[  s.sss]` with the harness clock), the frame log (framelog.csv), the marker file
(markers.txt), mem.jsonl and load.json (load_report.py). With --write it rewrites <run>/result.json.

Read `pass`, `reasons`, `exit_code` and `config` before any number. Times in `markers_s` are seconds since the run's origin
(navigation start on the web, process launch natively). The same schema is written by native runs (AgentTools/run) and web
runs (Wasm/Build/Tools/web); the engine's in-process result file is merged into `process_result` when the run left one.
"""

from __future__ import annotations

import argparse
import csv
import gzip
import json
import math
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))
import markers as M  # noqa: E402

SCHEMA = 1
CONSOLE_TIME = M.CONSOLE_TIME
HEAP_PEAK = re.compile(r"HEAP_PEAK (\d+)")
ABORTS = {
    "main_thread_block": "Blocking on the main thread is not allowed",
    "out_of_memory": "Cannot enlarge memory",
    "runtime_error": "RuntimeError:",
    "fatal_error": "Fatal error:",
    "shader_library_missing": "Failed to initialize ShaderCodeLibrary",
    "assertion": "Assertion failed:",  # a check() that ended the run (UE prints this before the crash handler)
}
# AsyncLoading2.cpp: "Missing Dependency, missing export (...) in package P", "... missing <kind> import N(0x..) for package P",
# "... 'N' (0x..) for package P has not been serialized yet."
MISSING_EXPORT = re.compile(r"Missing Dependency, missing export \((.*?)\) in package (\S+)")
MISSING_IMPORT = re.compile(r"Missing Dependency, missing (\w+) import (\S*?) ?\(0x[0-9A-Fa-f]+\) for package (\S+)")
NOT_SERIALIZED = re.compile(r"Missing Dependency, '[^']*' \(0x[0-9A-Fa-f]+\) for package \S+ has not been serialized yet")
MISSING_PACKAGE = re.compile(r"Couldn't find file for package (\S+?)\.?(?=\s|$)", re.M)  # LevelStreaming.cpp
DEVICE_LOST = re.compile(r"device (?:was )?lost|DeviceLost", re.I)
SMOKE = re.compile(r"(WEBSMOKE|WEBGPUHELLO|RUNTIMETEST) (PASS|FAIL)\b ?(.*)$", re.M)


def _load(path: Path):
    try:
        return json.loads(Path(path).read_text(encoding="utf-8"))
    except Exception:
        return None


def _percentile(sorted_values: list[float], q: float) -> float | None:
    """Nearest-rank percentile (the frame-log reducers' definition)."""
    if not sorted_values:
        return None
    rank = max(1, math.ceil(q / 100 * len(sorted_values)))
    return sorted_values[rank - 1]


def read_console(run: Path) -> str:
    path = run / "console.log"
    if path.is_file():
        return path.read_text(encoding="utf-8", errors="replace")
    gz = run / "console.log.gz"
    if gz.is_file():
        return gzip.decompress(gz.read_bytes()).decode("utf-8", errors="replace")
    return ""


def frames_from_log(path: Path | None, warmup_s: float = 0.0) -> dict | None:
    """Frame times (ms) after READY from a frame log CSV (rows whose phase is not `loading`), with per-thread p50s.
    Header: frame,t_ms,phase,FrameTime[,GameThread,RenderThread,RHIThread,GPU,Executor]; a trailer row `EVENTS` ends it."""
    if not path or not path.is_file():
        return None
    with open(path, newline="", encoding="utf-8", errors="replace") as handle:
        rows = csv.reader(handle)
        header = next(rows, None)
        if not header or "FrameTime" not in header:
            return None
        index = {name: header.index(name) for name in header}
        first_play = None
        columns = {name: [] for name in ("FrameTime", "GameThread", "RenderThread", "RHIThread", "GPU", "Executor") if name in index}
        for row in rows:
            if row and row[0] == "EVENTS":
                break
            if "phase" in index and len(row) > index["phase"] and row[index["phase"]] == "loading":
                continue
            if warmup_s and "t_ms" in index:
                try:
                    t_ms = float(row[index["t_ms"]])
                except (ValueError, IndexError):
                    continue
                first_play = first_play if first_play is not None else t_ms
                if t_ms - first_play < warmup_s * 1000:
                    continue
            try:
                values = {name: float(row[index[name]]) for name in columns}
            except (ValueError, IndexError):
                continue
            for name, value in values.items():
                columns[name].append(value)
    times = columns.get("FrameTime") or []
    if not times:
        return None
    ordered = sorted(times)
    median = _percentile(ordered, 50)
    over = [t for t in times if t > 2 * median]
    total = sum(times)
    return {"source": "framelog", "count": len(times), "p50_ms": median, "p95_ms": _percentile(ordered, 95),
            "p99_ms": _percentile(ordered, 99), "max_ms": ordered[-1], "over_2x_median": len(over),
            "over_2x_median_wall_share": round(sum(over) / total, 4) if total else None,
            "over_100ms": sum(1 for t in times if t > 100),
            "over_100ms_per_min": round(sum(1 for t in times if t > 100) / (total / 60000), 3) if total else None,
            "wall_s": round(total / 1000, 3),
            "threads_p50_ms": {name: _percentile(sorted(values), 50) for name, values in columns.items()
                               if name != "FrameTime" and values and any(values)}}


END_DRAWING = re.compile(r"end drawing viewport: frame (\d+) submitted, (\d+) presented; waits since the last line: (.*)$")
WAIT_ITEM = re.compile(r"(\w+) (\d+)/([\d.]+) ms")
EXECUTOR = re.compile(r"executor busy ([\d.]+) ms, yield wait ([\d.]+) ms; gpu lag (\d+) frames")


def render_waits(console: str, after_s: float | None, offset: float | None) -> dict | None:
    """The WebGPU RHI's end-drawing lines (every 120 frames): blocking waits by kind, executor busy and
    yield time, GPU lag, counted over the lines after `after_s` (READY)."""
    totals: dict[str, list[float]] = {}
    busy = yield_ms = 0.0
    lags = []
    first_frame = last_frame = None
    lines = 0
    for line in console.splitlines():
        match = END_DRAWING.search(line)
        if not match:
            continue
        stamp = CONSOLE_TIME.match(line)
        when = float(stamp.group(1)) - offset if stamp and offset is not None else None
        frame = int(match.group(1))
        if after_s is not None and when is not None and when < after_s:
            first_frame = frame
            continue
        if first_frame is None:
            first_frame = frame
            continue
        lines += 1
        last_frame = frame
        for name, count, ms in WAIT_ITEM.findall(match.group(3)):
            entry = totals.setdefault(name, [0, 0.0])
            entry[0] += int(count)
            entry[1] += float(ms)
        executor = EXECUTOR.search(match.group(3))
        if executor:
            busy += float(executor.group(1))
            yield_ms += float(executor.group(2))
            lags.append(int(executor.group(3)))
    if not lines:
        return None
    frames = max(1, last_frame - first_frame)
    return {"lines": lines, "frames": frames,
            "waits": {k: {"count": int(v[0]), "ms": round(v[1], 1), "ms_per_frame": round(v[1] / frames, 3)} for k, v in totals.items()},
            "executor_busy_ms_per_frame": round(busy / frames, 3) if lags else None,
            "yield_wait_ms_per_frame": round(yield_ms / frames, 3) if lags else None,
            "gpu_lag_max": max(lags) if lags else None, "gpu_lag_last": lags[-1] if lags else None}


def counters(console: str, raw: dict, found: list[dict]) -> dict:
    created = [int(n) for n in re.findall(r"WebGPU pipelines: (\d+) created", console)]

    def last_int(pattern):
        hits = re.findall(pattern, console)
        return int(hits[-1]) if hits else None

    stubs = M.stub_hits(found)
    smokes = SMOKE.findall(console)
    # page_args: what run_page put in the page's ?args= (its raw result); absent for native runs and older results
    excused = M.excused_errors(found, raw.get("page_args"))
    return {
        "webgpu_errors": raw.get("webgpu_errors") if raw.get("webgpu_errors") is not None else console.count("WEBGPU ERROR"),
        "device_lost": bool(DEVICE_LOST.search(console)),
        "aborts": [name for name, needle in ABORTS.items() if needle in console] + ([raw["abort"]] if raw.get("abort") else []),
        # an ignored -ini: that only the web page's frame cap explains is a note (markers.excused_errors)
        "errors_reported": [e for e, note in zip(M.errors(found), excused) if not note],
        "page_switches_ignored": sum(excused),
        "ensures_logged": len(re.findall(r"Ensure condition failed", console)),
        "pipelines_created": max(created) if created else None,
        "draws": last_int(r"WEB_COUNTERS .*draws=(\d+)"),
        "bind_groups": last_int(r"WEB_COUNTERS .*bindgroups=(\d+)"),
        "wgpu_calls": last_int(r"WEB_COUNTERS .*wgpu=(\d+)"),
        "oodle_stub_hits": console.count("Oodle stub"),
        "failed_package_loads": len(MISSING_PACKAGE.findall(console)),
        "failed_packages": sorted(set(MISSING_PACKAGE.findall(console)))[:200],
        "missing_imports": len(MISSING_IMPORT.findall(console)),
        "missing_exports": len(MISSING_EXPORT.findall(console)),
        "missing_not_serialized": len(NOT_SERIALIZED.findall(console)),
        "missing_import_targets": sorted({m[1] for m in MISSING_IMPORT.findall(console) if m[1]})[:200],
        "missing_export_packages": sorted({m[1].rstrip(".") for m in MISSING_EXPORT.findall(console)})[:200],
        "stub_hits": sum(stubs.values()),
        "stubs": stubs,
        "smoke": [{"program": p, "verdict": v, "text": t.strip()[:200]} for p, v, t in smokes],
    }


def page_memory(run: Path) -> dict:
    """Peaks of mem.jsonl: the page's JS heap, the wasm buffer and Chrome's per-agent total (web), or the process's private
    bytes (native)."""
    path = run / "mem.jsonl"
    if not path.is_file():
        return {}
    samples = []
    for line in path.read_text(encoding="utf-8").splitlines():
        try:
            samples.append(json.loads(line))
        except json.JSONDecodeError:
            continue

    def peak(values):
        values = [v for v in values if isinstance(v, (int, float))]
        return max(values) if values else None

    return {"page_samples": len(samples), "js_heap_peak_bytes": peak(s.get("js_used") for s in samples),
            "wasm_buffer_peak_bytes": peak(s.get("wasm") for s in samples),
            "ua_total_peak_mb": peak((s.get("ua") or {}).get("mb") for s in samples),
            "process_peak_bytes": peak(s.get("process_bytes") for s in samples),
            # the web harness's end-of-run sample read the linear memory (its size then is the peak; without it, memory may
            # have grown after the last sample)
            "wasm_end_sampled": any(s.get("why") == "end" and isinstance(s.get("wasm"), (int, float)) for s in samples)}


def gpu_memory_used(run: Path) -> dict:
    """Peak GPU memory in use during the run, from an nvidia-smi --query-gpu CSV log beside it (gpu_load.txt, written by a
    host probe with memory.used as the only MiB field) in this run's own folder only: a log in a parent folder spans other
    loads too (a cold/warm pair's loads are subfolders of one probe run), so it is never borrowed. The whole GPU: on a probe
    host that is the browser's GPU process."""
    path = run / "gpu_load.txt"
    if not path.is_file():
        return {}
    used = [int(n) for n in re.findall(r"\b(\d+) MiB\b", path.read_text(encoding="utf-8", errors="replace"))]
    return {"gpu_used_peak_mib": max(used) if used else None, "gpu_used_samples": len(used)}


def gpu_memory(context: dict, used: dict) -> tuple[dict | None, str | None]:
    """memory.gpu and why its use is unknown: the peak GPU memory in use (gpu_memory_used) and the GPU's total from the
    run's machine info (nvidia-smi memory.total); None when neither is known."""
    total = (context.get("machine") or {}).get("gpu_memory") or context.get("gpu_memory")
    match = re.search(r"(\d+)\s*MiB", str(total or ""))
    total_mib = int(match.group(1)) if match else None
    peak = used.get("gpu_used_peak_mib")
    missing = None
    if peak is None:
        missing = ("no gpu_load.txt in this run's folder" if not used else "gpu_load.txt has no memory.used samples")
    if peak is None and total_mib is None:
        return None, missing
    gpu = {"used_peak_mib": peak, "used_samples": used.get("gpu_used_samples"), "total_mib": total_mib, "scope": "whole GPU"}
    if missing:
        gpu["used_missing"] = missing
    return gpu, missing


CALLSTACK = re.compile(r"\[Callstack\] 0x[0-9a-fA-F]+ (\S+?)!(.+?)(?: \[(.+?)\])?\s*$")
CRASH_ERROR = re.compile(r"(?:appError called: |Error: )((?:Assertion failed|Fatal error|Unhandled Exception).*)$")


def crash(console: str, raw: dict) -> dict | None:
    """The crash, if any: UE's symbolized call stack from the log, the error line, and the minidump the native runner found."""
    blocks, error, gap = [], None, True
    for line in console.splitlines():
        found = CALLSTACK.search(line)
        if found:
            module, function, where = found.groups()
            if gap:
                blocks.append([])
            blocks[-1].append({"module": module, "function": function.strip(), "source": where})
            gap = False
            continue
        gap = True
        if error is None or "Critical error" in line:
            found = CRASH_ERROR.search(line)
            if found:
                error = found.group(1).strip()
    frames = blocks[-1] if blocks and (error or raw.get("minidump") or raw.get("abort")) else []
    if not frames and not error and not raw.get("minidump"):
        return None
    return {"error": error, "callstack": frames[:64], "frames": len(frames), "stacks_logged": len(blocks),
            "minidump": raw.get("minidump"),
            "top": next((f"{f['function']} ({f['source']})" for f in frames if "Assert" not in f["function"]
                         and "FDebug::" not in f["function"]), None)}


def find_file(run: Path, suffix: str) -> Path | None:
    """The newest file ending in `suffix` of this load only: the run folder itself (the native runner's files) and its
    opfs/ copies (the web). Not recursive past those: a warm load in <out> must not take the prime load's <out>/prime files,
    and the Chrome profile is never walked."""
    found = [p for p in run.glob(f"*{suffix}") if p.is_file()]
    if (run / "opfs").is_dir():
        found += [p for p in (run / "opfs").rglob(f"*{suffix}") if p.is_file()]
    found.sort(key=lambda p: p.stat().st_mtime)
    return found[-1] if found else None


def last_run_markers(text: str) -> str:
    """A marker file appends across the loads of one profile (a warm load after its cold load): keep the lines from the
    last `BOOT page` (or the last start of the file's runs) on, so a warm result reads its own markers, as load_report does
   ."""
    lines = text.splitlines()
    starts = [i for i, line in enumerate(lines) if (M.classify(line) or ("", "", ""))[0] == "BOOT"
              and (M.classify(line)[1].split() or [""])[0] == "page"]
    return "\n".join(lines[starts[-1]:]) if starts else text


def after_reload(console: str) -> dict | None:
    """run_page.py's reload step (`HARNESS RELOAD hard|soft`): the reloaded page's READY and DONE, in seconds after the
    reload on the harness clock (the page's own ms fields restart at the new navigation)."""
    reload_at, kind, ready, done, boot = None, None, None, None, {}
    for line in console.splitlines():
        stamp = CONSOLE_TIME.match(line)
        if not stamp:
            continue
        found = re.search(r"HARNESS RELOAD (\w+)", line)
        if found:
            reload_at, kind, ready, done, boot = float(stamp.group(1)), found.group(1), None, None, {}
            continue
        if reload_at is None:
            continue
        hit = M.classify(line)
        if not hit:
            continue
        when = round(float(stamp.group(1)) - reload_at, 3)
        if hit[0] == "READY" and ready is None:
            ready = when
        elif hit[0] == "DONE" and done is None:
            done = when
        elif hit[0] == "BOOT":
            phase = (hit[1].split() or ["?"])[0]
            boot.setdefault(phase, when)
    if reload_at is None:
        return None
    return {"kind": kind, "at_s": reload_at, "ready_s": ready, "done_s": done, "boot_s": boot}


def exit_code_of(raw: dict, reasons: list[str], crashed: dict | None, done_code) -> int:
    """The run's exit code in the 2.10 taxonomy (what the tools return and what gates read)."""
    if raw.get("timed_out"):
        return M.EXIT_TIMEOUT
    if raw.get("stalled"):
        return M.EXIT_HANG
    if raw.get("killed"):
        return M.EXIT_KILLED
    if crashed or any(r.startswith("abort") for r in reasons):
        return M.EXIT_CRASH
    if isinstance(done_code, int) and done_code not in (0, None) and done_code in M.EXIT_NAMES:
        return done_code
    return M.EXIT_ERROR if reasons else M.EXIT_OK


def allowed_missing(pattern: str) -> re.Pattern:
    if pattern.startswith("@"):  # @file: a shared list, next to this file when given by bare name
        source = Path(pattern[1:])
        if not source.is_file():
            source = HERE / source.name
        pattern = source.read_text(encoding="utf-8").strip()
    return re.compile(pattern)


def build(run: Path, raw: dict | None = None, context: dict | None = None, fixture: str | None = None) -> dict:
    run = Path(run)
    raw = dict(raw if raw is not None else (_load(run / "result.json") or {}))
    for key in [k for k in raw if k in ("schema", "machine", "browser", "build", "run", "config", "world", "markers_s",
                                         "frames_v1", "counters", "render_waits", "memory", "bytes", "pass", "reasons",
                                         "warnings", "ue_markers", "events", "exit_code", "exit_name", "crash",
                                         "process_result", "display_hz", "tier")]:
        raw.pop(key)  # an upgrade of an upgraded file starts again from the raw keys
    context = context or _load(run / "context.json") or {}
    fixture = fixture or context.get("fixture")
    want = context.get("expect")
    if want is None and fixture:
        # upgrade --fixture X of a run without context.json: the fixture's own expectations
        try:
            import fixtures as F
            want = (F.load(None)["fixtures"].get(fixture) or {}).get("expect")
        except Exception:
            want = None
    want = want or {}
    console = read_console(run)
    marker_log = find_file(run, "markers.txt")
    offset = M.console_origin(console)
    found = M.parse(console, offset)
    if marker_log is not None and not any(m["kind"] in ("BOOT", "READY") for m in found):
        # Shipping on the web may lose the console; the marker file has every marker with its t= field. The console's
        # other markers are kept (the page's own), less the engine's ERROR and CONFIG lines the file already holds, so
        # an error is counted once and judged by its own boot's CONFIG (markers.excused_errors)
        logged = M.parse(last_run_markers(marker_log.read_text(encoding="utf-8", errors="replace")), None)
        held = [(m["kind"], json.dumps(m["fields"], sort_keys=True)) for m in logged if m["kind"] in ("ERROR", "CONFIG")]
        found = logged + [m for m in found if m["kind"] not in ("BOOT", "READY")
                          and (m["kind"], json.dumps(m["fields"], sort_keys=True)) not in held]

    config = M.last_config(found)
    world = {"map": (config or {}).get("map"), "source": "config" if config and config.get("map") else None}
    if not world["map"]:
        loaded = re.findall(r"LoadMap: (\S+)", console) or re.findall(r"Browse: (\S+)", console)
        if loaded:
            world.update(map=loaded[-1].split("?")[0], source="console")

    marks = M.milestones(found, console)
    exits = list(re.finditer(r"^\[\s*([\d.]+)\].*(?:HARNESS EXIT|UE_RUN DONE)", console, re.M))
    marks["harness_exit"] = round(float(exits[-1].group(1)) - offset, 3) if exits and offset is not None else None
    marks["console_offset_s"] = None if offset is None else round(offset, 3)
    marks["after_reload"] = after_reload(console)

    warmup = want.get("warmup_s", 0.0)
    frames = frames_from_log(find_file(run, "framelog.csv"), warmup) or {"source": None}
    if warmup and frames.get("source"):
        frames["warmup_s"] = warmup
    presented = [int(n) for n in re.findall(r"present frame (\d+) ", console)]
    frames["presented_lower_bound"] = max(presented) if presented else raw.get("frames")

    heap, heap_source = raw.get("heap_peak_bytes"), "page"
    if heap is None:
        peaks = [int(n) for n in HEAP_PEAK.findall(console)]
        heap, heap_source = (max(peaks), "engine") if peaks else (None, None)
    page_mem = page_memory(run)
    if heap is None and page_mem.get("wasm_buffer_peak_bytes") is not None:
        # the wasm linear memory's peak size: the same figure the web platform's memory stats report as used and peak (its
        # allocator has no in-use count), and what the page commits for the heap
        heap, heap_source = page_mem["wasm_buffer_peak_bytes"], "wasm_memory"
    # a linear memory peak without an end-of-run reading (a timed-out or hung page, an older run) is a lower bound
    heap_partial = (not page_mem.get("wasm_end_sampled")) if heap_source == "wasm_memory" else None
    gpu_used = gpu_memory_used(run)
    gpu, gpu_missing = gpu_memory(context, gpu_used)
    load = _load(run / "load.json") or {}
    count = counters(console, raw, found)
    crashed = crash(console, raw)

    reasons = []
    if raw.get("timed_out"):
        reasons.append("timed out")
    if raw.get("stalled"):
        reasons.append(f"stalled: {raw['stalled']}")
    if marks["done_code"] not in (0, None):
        reasons.append(f"UE_RUN DONE {marks['done_code']}")
    elif raw.get("exit") not in (0, None):
        reasons.append(f"exit {raw.get('exit')}")
    if raw.get("exit") is None and marks["done_code"] is None and not raw.get("timed_out") and not raw.get("stopped"):
        reasons.append("no UE_RUN DONE")  # a run the harness stopped on time has none by design
    if count["aborts"]:
        reasons.append("abort: " + ", ".join(count["aborts"]))
    if count["errors_reported"]:
        reasons.append(f"{len(count['errors_reported'])} UE_RUN ERROR")
    if count["webgpu_errors"]:
        reasons.append(f"{count['webgpu_errors']} WebGPU errors")
    if count["device_lost"]:
        reasons.append("device lost")
    if count["stub_hits"]:
        reasons.append(f"{count['stub_hits']} stub hits ({', '.join(sorted(count['stubs'])[:5])})")
    failed_smoke = [s["program"] for s in count["smoke"] if s["verdict"] == "FAIL"]
    if failed_smoke:
        reasons.append("smoke FAIL: " + ", ".join(sorted(set(failed_smoke))))
    if want.get("smoke") and not any(s["verdict"] == "PASS" for s in count["smoke"]):
        reasons.append("no WEBSMOKE/WEBGPUHELLO/RUNTIMETEST PASS")
    if want.get("map") and world["map"] and want["map"].lower() not in str(world["map"]).lower():
        reasons.append(f"world {world['map']}, the fixture wants {want['map']}")
    if want.get("max_missing") is not None:
        imports, exports, allowed = count["missing_imports"], count["missing_exports"], 0
        if want.get("allow_missing"):
            allow = allowed_missing(want["allow_missing"])
            hit = lambda *names: any(n and (allow.search(n) or allow.search(n + "/")) for n in names)  # noqa: E731
            imports = sum(1 for _kind, name, package in MISSING_IMPORT.findall(console) if not hit(name, package))
            exports = sum(1 for name, package in MISSING_EXPORT.findall(console) if not hit(name, package.rstrip(".")))
            allowed = count["missing_imports"] + count["missing_exports"] - imports - exports
        count["missing_counted"] = imports + exports
        count["missing_allowed"] = allowed
        if imports + exports > want["max_missing"]:
            reasons.append(f"content missing: {imports} imports + {exports} exports > {want['max_missing']} allowed"
                           + (f" ({allowed} more matched allow_missing)" if allowed else ""))
    if want.get("boot") and (marks["boot"] or {}).get(want["boot"]) is None:
        reasons.append(f"no UE_RUN BOOT {want['boot']}")
    if want.get("ready") and marks["ready"] is None:
        reasons.append("no UE_RUN READY")
    if want.get("reload_ready"):
        reloaded = marks["after_reload"]
        if reloaded is None:
            reasons.append("no reload step ran (HARNESS RELOAD)")
        elif reloaded["ready_s"] is None:
            reasons.append(f"no UE_RUN READY after the {reloaded['kind']} reload")
    for pattern in want.get("markers") or []:  # fixture-required lines (regex over the console)
        if not re.search(pattern, console, re.M):
            reasons.append(f"no line matching {pattern!r}")
    # The renderer tier the web RHI started (its "WebGPU tier:" line). Recorded on every run; a run fails on it only when the
    # caller asked for a tier (--expect-tier), so a tier the device fell back to is not read as the tier asked for
    tier = M.tier(console)
    expected = M.tier_name(want.get("tier"))
    if expected and tier is None:
        reasons.append(f"no WebGPU tier line (the run expects the {expected} tier)")
    elif expected and tier["ran"] != expected:
        reasons.append(f"tier {tier['ran']} ran, the run expects {expected} (asked {tier['asked']}; {tier['reason']})")
    warnings = []
    if (context.get("build") or {}).get("mixed_stage"):
        reasons.append("the stage holds binaries of " + ", ".join(context["build"]["configs_in_stage"])
                       + ": which one the page loaded is not known")
    if config is None:
        warnings.append("no UE_RUN CONFIG line (the build predates the run markers, or the process did not start): check the "
                        "world and switches by hand")
    if marks["ready"] is None and want.get("ready") is None:
        warnings.append("no UE_RUN READY (or a legacy READY marker): boot times end at the last BOOT phase")
    legacy = sorted({m["spelling"] for m in found if m["spelling"] != "ue_run"})
    if legacy:
        warnings.append("legacy marker spellings read: " + ", ".join(legacy))
    # A frame time at the frame cap or vsync is not a cost
    max_fps = ((config or {}).get("cvars") or {}).get("t.MaxFPS")
    p50 = frames.get("p50_ms")
    if p50:
        caps = [1000 / float(max_fps)] if max_fps not in (None, "0", "0.0", "", 0) else []
        caps += [1000 / 60, 1000 / 120]
        hit = next((c for c in caps if abs(p50 - c) / c < 0.03), None)
        if hit:
            frames["capped"] = True
            warnings.append(f"frame p50 {p50:.1f} ms sits at a cap ({1000 / hit:.0f} fps: t.MaxFPS or vsync), not a cost; "
                            "measure with -dpcvars=t.MaxFPS=0,r.VSync=0")
    missing = count["missing_imports"] + count["missing_exports"] + count["missing_not_serialized"]
    if missing or count["failed_package_loads"]:
        warnings.append(f"content missing: {count['missing_imports']} missing imports, {count['missing_exports']} missing "
                        f"exports, {count['missing_not_serialized']} not serialized, {count['failed_package_loads']} failed "
                        "package loads (Missing Dependency warnings): the map is not loading whole")
    if count["ensures_logged"]:
        warnings.append(f"{count['ensures_logged']} ensures logged")
    if count["page_switches_ignored"]:
        warnings.append("the build reported the web page's own frame cap (-ini:Engine:[ConsoleVariables]:t.MaxFPS) as an "
                        "ignored switch: Shipping builds of non-Server targets print it (they drop -ini:, so no cap from it); "
                        "Test builds and Shipping builds of Server targets apply -ini: and print nothing (builds without "
                        "the UE-411285 fix printed it in every Test and Shipping build, Server targets included)")
    process_result = None
    for candidate in sorted(run.glob("*.result.json")):  # the engine's in-process result file, when the runner points it here
        process_result = _load(candidate)
        break

    code = exit_code_of(raw, reasons, crashed, marks["done_code"])
    before = load.get("bytes_before_ready", load.get("bytes_before_interactive"))
    return {
        **raw,
        "schema": SCHEMA,
        "pass": not reasons,
        "reasons": reasons,
        "exit_code": code,
        "exit_name": M.EXIT_NAMES.get(code, str(code)),
        "warnings": warnings,
        "machine": context.get("machine"),
        "browser": context.get("browser") or _load(run / "browser.json"),
        # the display the page presents to (a cloud Xorg host at 60 Hz, a desktop at 165 Hz): frame numbers compare only at equal Hz
        "display_hz": (lambda m: float(m.group(1)) if m else None)(re.search(r"PAGE DISPLAY_HZ \S+ \(measured ([\d.]+)\)", console)),
        "build": context.get("build"),
        "run": {k: context.get(k) for k in ("fixture", "profile", "net", "cpus", "headed", "ue_args", "url", "exe", "rhi",
                                            "started_utc", "harness")},
        "config": config,
        "tier": tier,
        "world": world,
        "markers_s": marks,
        "ue_markers": found,
        "frames_v1": frames,
        "counters": count,
        "render_waits": render_waits(console, marks["ready"], offset),
        "crash": crashed,
        "process_result": process_result,
        "memory": {"heap_peak_bytes": heap, "heap_peak_source": heap_source, "heap_peak_partial": heap_partial, "gpu": gpu,
                   **({"gpu_missing": gpu_missing} if gpu is None and gpu_missing else {}), **page_mem, **gpu_used},
        "bytes": {"total": load.get("bytes"), "before_ready": before, "before_interactive": before,
                  "after_ready": (load["bytes"] - before) if load.get("bytes") is not None and before is not None else None,
                  "requests": load.get("requests"), "ready_ms": load.get("ready_ms", load.get("interactive_ms"))},
    }


def brief(result: dict) -> str:
    """One line for a run: what decides first (pass, world, config), then the numbers."""
    frames, marks = result.get("frames_v1") or {}, result.get("markers_s") or {}
    config = result.get("config") or {}
    parts = [("PASS" if result.get("pass") else f"FAIL({result.get('exit_code')}) " + "; ".join(result.get("reasons") or [])),
             f"world {(result.get('world') or {}).get('map')}",
             f"config {config.get('build_config', '?')} {config.get('rhi', '?')}" if config else "config ?",
             (f"ready {marks.get('ready')} s" if marks.get("ready") is not None else
              f"first_frame {(marks.get('boot') or {}).get('first_frame')} s, no READY")]
    if frames.get("count"):
        parts.append(f"frames({frames.get('source')}) {frames['count']} p50 {frames['p50_ms']:.1f} p95 {frames['p95_ms']:.1f} "
                     f"p99 {frames['p99_ms']:.1f} ms, {frames['over_2x_median']} over 2x median "
                     f"({frames['over_2x_median_wall_share']:.1%} of wall)")
    heap = (result.get("memory") or {}).get("heap_peak_bytes")
    if heap:
        parts.append(f"heap peak {heap / 2**20:.0f} MiB")
    stubs = (result.get("counters") or {}).get("stub_hits")
    if stubs:
        parts.append(f"{stubs} stub hits")
    return " | ".join(parts)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("run")
    parser.add_argument("--context", default=None, help="a context.json (default <run>/context.json)")
    parser.add_argument("--fixture", default=None)
    parser.add_argument("--write", action="store_true", help="rewrite <run>/result.json as v1")
    args = parser.parse_args(argv)
    run = Path(args.run)
    context = _load(Path(args.context)) if args.context else None
    result = build(run, context=context, fixture=args.fixture)
    if args.write:
        (run / "result.json").write_text(json.dumps(result, indent=1), encoding="utf-8")
    else:
        print(json.dumps({k: v for k, v in result.items() if k not in ("markers", "opfs_listing", "ue_markers")}, indent=1)[:8000])
    print(brief(result))
    return 0


if __name__ == "__main__":
    sys.exit(main())
