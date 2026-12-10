"""Arms, interleaved loads and paired verdicts for a web performance hill climb (stdlib only).

  python hillclimb.py run --arm B0=<stage dir>[::<UE args>[::<page query>]] --arm B0a=... --arm C1=... --reps 4
         --out <job dir> [--fixture idle] [--fixtures <project fixtures.json>] [--webrun-args "<more webrun.py switches>"]
  python hillclimb.py summarize <job dir> --ref B0 [--aa B0a] --window <start,end> [--metric nf_fps] [--min-effect 0.05]
         [--md <file>] [--json <file>]

`run` measures every arm on this machine through webrun.py, one load at a time, in a rotated order per rep (rep k starts
at arm k), so later-is-faster effects (warm GPU clocks, driver caches) spread over the arms. Each load goes to
<job dir>/runs/<arm>/r<rep>/ (result.json, console.log). A cloud fan-out that writes the same layout (one host per shard,
result.json `machine.host`) is read the same way by `summarize`.

`summarize` reads each load's console for the WebGPU RHI's `end drawing viewport: frame N submitted, M presented` lines (one
every 120 frames) inside the window (seconds after `UE_RUN READY`), and result.json for READY, memory and health:

  engine_fps   submitted frames per second in the window
  presented_fps presented frames per second in the window
  nf_fps       new-frame FPS = min(engine_fps, presented_fps): frames the player saw that were new (the default metric)
  executor_ms  the RHI executor's busy ms per frame; yield_ms its wait for the browser's frame
  ready_s, heap_peak_mib, gpu_used_peak_mib (guards), webgpu_errors (health)

The verdict for each arm against --ref is paired: per host (cloud) or per rep (one machine), the change of the arm's median
over the reference's median, then the median of those changes with a bootstrap 90 % interval. An arm is `better` when the
interval is above 0 and the change is at least --min-effect, `worse` when the interval is below 0 and the change is at least
--min-effect the other way, else `same`. The A/A arm (--aa, a second copy of the reference under another name) must come out
`same` and within +-3 %; if not, the job is noisy: no arm is accepted, and only an arm whose interval cannot reach the
minimum effect is marked rejected. Loads that failed (no READY, a trap, WebGPU
errors) are counted per arm and left out of the metric.
Exit: 0 summary written, 2 setup error (no loads, unknown arm).
"""

from __future__ import annotations

import argparse
import gzip
import json
import random
import re
import shlex
import statistics
import subprocess
import sys
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
ENGINE = HERE.parents[4]  # Engine/Platforms/Wasm/Skills/web-perf-hillclimb/scripts -> Engine
WEBRUN = ENGINE / "Platforms" / "Wasm" / "Build" / "Tools" / "web" / "webrun.py"

STAMP = re.compile(r"^\[\s*([\d.]+)\]")
END_DRAWING = re.compile(r"end drawing viewport: frame (\d+) submitted, (\d+) presented")
EXECUTOR = re.compile(r"executor busy ([\d.]+) ms, yield wait ([\d.]+) ms")
READY = re.compile(r"UE_RUN READY")
METRICS_UP = ("engine_fps", "presented_fps", "nf_fps")  # higher is better; every other metric: lower is better
RESAMPLES = 2000


def parse_arm(text: str) -> tuple[str, Path, str, str]:
    name, _, rest = text.partition("=")
    parts = rest.split("::")
    if not name or not parts[0]:
        raise SystemExit(f"--arm {text!r}: NAME=<stage dir>[::<UE args>[::<page query>]]")
    return name, Path(parts[0]), parts[1] if len(parts) > 1 else "", parts[2] if len(parts) > 2 else ""


def cmd_run(a) -> int:
    arms = [parse_arm(t) for t in a.arm]
    if len({n for n, *_ in arms}) != len(arms):
        raise SystemExit("arm names must be unique")
    for name, stage, _, _ in arms:
        if not (stage / "index.html").is_file():
            raise SystemExit(f"arm {name}: {stage} has no index.html (pass the staged Wasm folder)")
    out = Path(a.out)
    if (out / "runs").is_dir() and any((out / "runs").iterdir()):
        raise SystemExit(f"{out / 'runs'} already holds loads: use a new --out per job, so runs never mix")
    failed = 0
    for rep in range(a.reps):
        order = arms[rep % len(arms):] + arms[:rep % len(arms)]
        for name, stage, uargs, query in order:
            load = out / "runs" / name / f"r{rep:03d}"
            load.mkdir(parents=True, exist_ok=True)
            cmd = [sys.executable, str(WEBRUN), "run", "--stage", str(stage), "--fixture", a.fixture, "--out", str(load)]
            if a.fixtures:
                cmd += ["--fixtures", a.fixtures]
            if uargs:
                cmd += [f"--args={uargs}"]  # the "=" form: a one-token value starting with "-" would be read as an option
            if query:
                cmd += [f"--query={query}"]
            cmd += split_args(a.webrun_args)
            print(f"rep {rep} arm {name}: {' '.join(cmd)}", flush=True)
            failed += subprocess.run(cmd).returncode != 0
    (out / "arms.json").write_text(json.dumps([{"arm": n, "stage": str(s), "args": u, "query": q} for n, s, u, q in arms],
                                              indent=1), encoding="utf-8")
    print(f"{a.reps * len(arms)} loads, {failed} failed; next: hillclimb.py summarize {out} --ref {arms[0][0]}")
    return 0


def split_args(text: str) -> list[str]:
    """Shell-like split that removes quotes but keeps backslashes (Windows paths)."""
    if not text:
        return []
    lexer = shlex.shlex(text, posix=True)
    lexer.whitespace_split, lexer.escape, lexer.commenters = True, "", ""
    return list(lexer)


def read_console(load: Path) -> str:
    for name in ("console.log", "console.log.gz", "console.txt"):
        path = load / name
        if path.is_file():
            raw = path.read_bytes()
            if name.endswith(".gz"):
                try:
                    raw = gzip.decompress(raw)
                except (OSError, EOFError, zlib.error):
                    return ""  # a truncated or damaged archive: this load has no console, the job still summarises
            return raw.decode("utf-8", errors="replace")
    return ""


def load_metrics(load: Path, w0: float, w1: float) -> dict:
    try:
        result = json.loads((load / "result.json").read_text(encoding="utf-8"))
    except (OSError, ValueError):
        result = None  # missing or unreadable: the load failed, whatever its console shows
    console = read_console(load)
    ready_at, samples = None, []
    for line in console.splitlines():
        stamp = STAMP.match(line)
        if not stamp:
            continue
        t = float(stamp.group(1))
        if ready_at is None and READY.search(line):
            ready_at = t
            continue
        match = END_DRAWING.search(line)
        if match and ready_at is not None and ready_at + w0 <= t <= ready_at + w1:
            ex = EXECUTOR.search(line)
            samples.append((t, int(match.group(1)), int(match.group(2)), float(ex.group(1)) if ex else None,
                            float(ex.group(2)) if ex else None))
    broken = result is None or not isinstance(result, dict)
    result = {} if broken else result
    memory = result.get("memory") or {}
    heap = result.get("heap_peak_bytes") or memory.get("heap_peak_bytes")
    counters = result.get("counters") or {}
    row = {"load": str(load), "host": (result.get("machine") or {}).get("host") or "local",
           "ok": not broken and bool(result.get("pass")),
           "reasons": ["no readable result.json"] if broken else (result.get("reasons") or []),
           "ready_s": (result.get("markers_s") or {}).get("ready"),
           "heap_peak_mib": round(heap / 1048576, 1) if heap else None,
           "gpu_used_peak_mib": memory.get("gpu_used_peak_mib"),
           "webgpu_errors": counters.get("webgpu_errors", 0) or 0, "lines": len(samples)}
    if len(samples) >= 2:
        (t0, f0, p0, _, _), (t1, f1, p1, _, _) = samples[0], samples[-1]
        span = t1 - t0
        if span > 0:
            row["engine_fps"] = (f1 - f0) / span
            row["presented_fps"] = (p1 - p0) / span
            row["nf_fps"] = min(row["engine_fps"], row["presented_fps"])
            busy = [s[3] for s in samples[1:] if s[3] is not None]
            wait = [s[4] for s in samples[1:] if s[4] is not None]
            if busy and f1 > f0:
                row["executor_ms"] = sum(busy) / (f1 - f0)
                row["yield_ms"] = sum(wait) / (f1 - f0)
    if row.get("nf_fps") is None:
        row["ok"] = False
        row["reasons"] = row["reasons"] + [f"{len(samples)} frame lines in the window (need 2; widen --window or run longer)"]
    if row["webgpu_errors"]:
        row["ok"] = False
    return row


def median(xs):
    xs = [x for x in xs if x is not None]
    return statistics.median(xs) if xs else None


def ci90(changes: list[float]) -> tuple[float, float] | None:
    if len(changes) < 2:
        return None
    rnd = random.Random(59)
    meds = sorted(statistics.median(rnd.choices(changes, k=len(changes))) for _ in range(RESAMPLES))
    return meds[int(0.05 * RESAMPLES)], meds[int(0.95 * RESAMPLES) - 1]


def paired(rows: dict[str, list[dict]], arm: str, ref: str, metric: str) -> dict:
    """Per pairing unit (host, or rep on one machine): arm median vs reference median."""
    hosts = {r["host"] for r in rows[arm] + rows[ref] if r["ok"]}  # a failed load must not change the pairing mode
    by = "host" if len(hosts) > 1 else "rep"
    units: dict[str, dict[str, list[float]]] = {}
    for name in (arm, ref):
        for r in rows[name]:
            if not r["ok"] or r.get(metric) is None:
                continue
            key = r["host"] if by == "host" else Path(r["load"]).name  # rep folder r<k>: one rotated round per rep
            units.setdefault(key, {}).setdefault(name, []).append(r[metric])
    changes = []
    for vals in units.values():
        if arm in vals and ref in vals:
            base = statistics.median(vals[ref])
            if base:
                changes.append(statistics.median(vals[arm]) / base - 1.0)
    return {"by": by, "units": len(changes), "change": statistics.median(changes) if changes else None,
            "ci90": ci90(changes), "changes": [round(c, 4) for c in changes]}


def verdict(p: dict, metric: str, min_effect: float) -> str:
    if p["change"] is None or p["ci90"] is None:
        return "too few pairs"
    lo, hi = p["ci90"]
    gain = p["change"] if metric in METRICS_UP else -p["change"]  # > 0 is an improvement for either direction
    gain_lo, gain_hi = (lo, hi) if metric in METRICS_UP else (-hi, -lo)  # the interval of the gain
    if gain_lo > 0 and gain >= min_effect:
        return "better"
    if gain_hi < 0 and -gain >= min_effect:
        return "worse"
    return "same"


def cmd_summarize(a) -> int:
    job = Path(a.job)
    w0, w1 = (float(x) for x in a.window.split(","))
    rows: dict[str, list[dict]] = {}
    # <job>/runs/<arm>/<load> (run) and <job>/run-<shard>/runs/<arm>/<load> (a cloud fan-out, one folder per host)
    # every load folder counts, also one without result.json (a load that never finished is a failed load)
    for pattern in ("runs/*/*", "run-*/runs/*/*"):
        for load in sorted(p for p in job.glob(pattern) if p.is_dir()):
            rows.setdefault(load.parent.name, []).append(load_metrics(load, w0, w1))
    if a.ref not in rows:
        print(f"no loads for --ref {a.ref} under {job / 'runs'} (arms found: {', '.join(rows) or 'none'})", file=sys.stderr)
        return 2
    if a.aa and a.aa == a.ref:
        print("--aa must name a second copy of the reference arm, not the reference itself", file=sys.stderr)
        return 2
    if a.aa and a.aa not in rows:
        print(f"no loads for --aa {a.aa}", file=sys.stderr)
        return 2
    aa = paired(rows, a.aa, a.ref, a.metric) if a.aa else None
    noisy = bool(aa and (aa["change"] is None or abs(aa["change"]) > 0.03 or verdict(aa, a.metric, a.min_effect) != "same"))
    cols = ("nf_fps", "presented_fps", "engine_fps", "executor_ms", "yield_ms", "ready_s", "heap_peak_mib", "gpu_used_peak_mib")
    summary = {"job": str(job), "ref": a.ref, "aa": a.aa, "metric": a.metric, "window_s": [w0, w1], "noisy": noisy, "arms": {}}
    lines = [f"# {job.name}: {a.metric}, window READY+{w0:g}..{w1:g} s, reference {a.ref}" + (f", A/A {a.aa}" if a.aa else ""),
             "", f"| arm | loads ok/all | {a.metric} min..max | " + " | ".join(cols) + " | paired change (90 % CI, n) | verdict |",
             "|---|---|---|" + "---|" * len(cols) + "---|---|"]
    for arm, rs in rows.items():
        ok = [r for r in rs if r["ok"]]
        meds = {c: median([r.get(c) for r in ok]) for c in cols}
        entry = {"loads": len(rs), "ok": len(ok), "median": meds,
                 "failed": [{"load": r["load"], "reasons": r["reasons"]} for r in rs if not r["ok"]]}
        cell, word = "-", "reference" if arm == a.ref else ""
        if arm != a.ref:
            p = paired(rows, arm, a.ref, a.metric)
            entry["paired"] = p
            word = verdict(p, a.metric, a.min_effect)
            if noisy and arm != a.aa:
                ci = p["ci90"]
                unreachable = ci and (ci[1] < a.min_effect if a.metric in METRICS_UP else ci[0] > -a.min_effect)
                word = "rejected (noisy job, but the interval cannot reach the minimum effect)" if unreachable \
                    else f"noisy job ({word})"
            if p["change"] is not None:
                ci = p["ci90"]
                cell = f"{p['change'] * 100:+.1f} % ({ci[0] * 100:+.1f}..{ci[1] * 100:+.1f}, {p['units']} {p['by']}s)" if ci \
                    else f"{p['change'] * 100:+.1f} % ({p['units']} {p['by']})"
        entry["verdict"] = word
        summary["arms"][arm] = entry
        fmt = lambda v: "-" if v is None else f"{v:.2f}"
        vals = [r[a.metric] for r in ok if r.get(a.metric) is not None]
        entry["range"] = [min(vals), max(vals)] if vals else None
        spread = f"{min(vals):.2f}..{max(vals):.2f}" if vals else "-"
        lines.append(f"| {arm} | {len(ok)}/{len(rs)} | {spread} | " + " | ".join(fmt(meds[c]) for c in cols) + f" | {cell} | {word} |")
    if noisy:
        lines += ["", f"A/A arm {a.aa} moved {aa['change'] * 100:+.1f} % (limit +-3 %): the job is noisy; rerun with more "
                  "reps or hosts before deciding." if aa["change"] is not None else f"A/A arm {a.aa}: no pairs."]
    for arm, entry in summary["arms"].items():
        for f in entry["failed"]:
            lines.append(f"- failed load {arm} {Path(f['load']).name}: {'; '.join(map(str, f['reasons']))[:200]}")
    text = "\n".join(lines) + "\n"
    print(text)
    if a.md:
        Path(a.md).write_text(text, encoding="utf-8")
    if a.json:
        Path(a.json).write_text(json.dumps(summary, indent=1), encoding="utf-8")
    return 0


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run", help="measure arms interleaved on this machine (webrun.py)")
    r.add_argument("--arm", action="append", required=True, help="NAME=<stage dir>[::<UE args>[::<page query>]]")
    r.add_argument("--reps", type=int, default=4)
    r.add_argument("--fixture", required=True, help="a project fixture with a fixed view and no -dpcvars of its own")
    r.add_argument("--fixtures", default="")
    r.add_argument("--webrun-args", default="")
    r.add_argument("--out", required=True)
    s = sub.add_parser("summarize", help="per-arm medians and paired verdicts of a job folder")
    s.add_argument("job")
    s.add_argument("--ref", required=True)
    s.add_argument("--aa", default="")
    s.add_argument("--window", required=True, help="seconds after READY: start,end, after the fixture's last camera move; "
                   "long enough for 2+ frame lines (one every 120 frames) at the slowest arm's rate")
    s.add_argument("--metric", default="nf_fps")
    s.add_argument("--min-effect", type=float, default=0.05)
    s.add_argument("--md", default="")
    s.add_argument("--json", default="")
    a = ap.parse_args(argv)
    return cmd_run(a) if a.cmd == "run" else cmd_summarize(a)


if __name__ == "__main__":
    sys.exit(main())
