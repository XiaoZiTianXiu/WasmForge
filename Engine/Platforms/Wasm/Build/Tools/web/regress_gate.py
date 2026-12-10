"""The web look and performance regression gate, provider-neutral core.

  python regress_gate.py evaluate --records <records.json> [--records <records.json> ...] --floors <floors.json>
         [--ref <arm>] [--cand <arm>] --out <dir> [--min-runs 3]
  python regress_gate.py floors --records <records.json> [...] --arm <arm> --name <project> --config Shipping
         --out <floors.json> [--provisional "<why>"] [--headroom 1.25]
  python regress_gate.py local --ref-stage <dir> --cand-stage <dir> --runs 3 --out <dir> [--fixtures <file>]
         [--modes loadpair,look]            (the local provider: this machine's Chrome, arms interleaved)
  python regress_gate.py selftest

What it decides, for one project and configuration, from runs of a reference build (arm `ref`) and a candidate build (arm
`cand`) measured interleaved on the same hosts (in the cloud through a fan-out wrapper; locally: `local`):

  timing    every metric in the floors file (cold/warm ready, boot phases, frame p50/p95, bytes before READY): `worse`
            when the bootstrap 90 % interval of the median change (cand - ref) excludes 0 and the change is at least
            min_effect x the reference median; `over floor` when the candidate median is above the stored ceiling
            (a sanity bound for runs without a usable reference; ceilings are headroom x the median of the run that
            made the floors).
  health    per candidate run, result.json v1 counters: WebGPU errors, device lost, aborts, missing imports/exports,
            failed package loads; each must stay at or below the floors file's allowance (0 unless recorded).
  pass      every counted candidate run passed its fixture (READY reached).
  look      shots (fixture `look`: look_a, look_b, look after READY): each candidate run against the first reference run,
            with the other reference runs and the stored look floors as the A/A spread (Engine/Extras/AgentTools/look/
            compare.py: CIEDE2000, SSIM-Y, mean dRGB per 3x3 region).
A run counts only when the provider says so (a hardware adapter; the records' `counted`). Fewer than --min-runs counted
runs per arm is a setup failure, never a pass.

Records: a JSON list of {arm, rep, counted, ok, metrics: {name: value}, dir} (a cloud runner's records.json; `local` writes the
same). `dir` is the run folder holding result.json (or cold/ and warm/) and the shots.
Writes <out>/gate.json and <out>/gate.md (the verdict table). Exit 0 pass, 1 regression, 2 setup failure.
Floors files are per project, configuration and pool, kept in the project (UE59WebTest/Build/Wasm/pol51/ for the stock
templates). A floors file with "provisional" set still gates, and the table says why its numbers are provisional.
"""

from __future__ import annotations

import argparse
import gzip
import json
import random
import statistics
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ENGINE = HERE.parents[4]  # Engine/Platforms/Wasm/Build/Tools/web -> Engine
COMPARE = ENGINE / "Extras" / "AgentTools" / "look" / "compare.py"
SCHEMA = "pol51-floors-v1"
# the default metric set and how much worse counts: boot times 5 %, frame times 5 %, bytes 1 % (deterministic)
DEFAULT_METRICS = {
    "cold.ready": 0.05, "warm.ready": 0.05, "cold.boot.engine_init": 0.05, "cold.boot.map_loaded": 0.05,
    "cold.bytes.before_interactive_mb": 0.01, "warm.bytes.before_interactive_mb": 0.01,
    "ready": 0.05, "bytes.before_interactive_mb": 0.01, "frames.p50_ms": 0.05, "frames.p95_ms": 0.05,
}
HEALTH = ("webgpu_errors", "device_lost", "aborts", "missing_imports", "missing_exports", "failed_package_loads")
LOOK_SHOTS = ("look", "look_b")
RESAMPLES = 2000


def load_records(paths: list[str]) -> list[dict]:
    out = []
    for path in paths:
        data = json.loads(Path(path).read_text(encoding="utf-8"))
        out += data if isinstance(data, list) else data.get("records", [])
    return out


def results_of(run_dir: Path) -> list[dict]:
    """The result.json files of one run (cold/warm for a pair)."""
    found = []
    for sub in ("", "cold", "warm"):
        path = run_dir / sub / "result.json"
        if path.is_file():
            found.append(json.loads(path.read_text(encoding="utf-8")))
    return found


def health_of(run_dir: Path) -> dict[str, int]:
    out = {name: 0 for name in HEALTH}
    for result in results_of(run_dir):
        counters = result.get("counters") or {}
        for name in HEALTH:
            value = counters.get(name)
            if isinstance(value, bool):
                value = int(value)
            elif isinstance(value, list):
                value = len(value)
            if isinstance(value, (int, float)):
                out[name] += int(value)
    return out


def bootstrap_median_delta(ref: list[float], cand: list[float], seed: int = 1) -> tuple[float, float]:
    rng = random.Random(seed)
    deltas = sorted(statistics.median(rng.choices(cand, k=len(cand))) - statistics.median(rng.choices(ref, k=len(ref)))
                    for _ in range(RESAMPLES))
    return deltas[int(0.05 * RESAMPLES)], deltas[int(0.95 * RESAMPLES) - 1]


def by_arm(records: list[dict], arm: str) -> list[dict]:
    return [r for r in records if r.get("arm") == arm and r.get("counted", True)]


def metric_rows(ref: list[dict], cand: list[dict], floors: dict) -> list[dict]:
    rows = []
    for name, spec in (floors.get("metrics") or {}).items():
        a = [r["metrics"][name] for r in ref if isinstance((r.get("metrics") or {}).get(name), (int, float))]
        b = [r["metrics"][name] for r in cand if isinstance((r.get("metrics") or {}).get(name), (int, float))]
        if not b:
            # A metric the floors gate on but no candidate run reported (renamed marker, broken frame log) fails, unless
            # the floors mark it optional.
            if not spec.get("optional"):
                rows.append({"metric": name, "ref_n": len(a), "cand_n": 0, "cand_median": None,
                             "ref_median": statistics.median(a) if a else None, "ceiling": spec.get("ceiling"),
                             "verdict": "missing"})
            continue
        lower = spec.get("better", "lower") == "lower"
        row = {"metric": name, "ref_n": len(a), "cand_n": len(b), "cand_median": statistics.median(b),
               "ref_median": statistics.median(a) if a else None, "ceiling": spec.get("ceiling"), "verdict": "same"}
        if a:
            lo, hi = bootstrap_median_delta(a, b)
            delta = row["cand_median"] - row["ref_median"]
            effect = spec.get("min_effect", 0.05) * abs(row["ref_median"])
            row.update(delta=delta, ci=[lo, hi], min_change=effect)
            if lower and lo > 0 and delta >= effect or not lower and hi < 0 and -delta >= effect:
                row["verdict"] = "worse"
            elif lower and hi < 0 and -delta >= effect or not lower and lo > 0 and delta >= effect:
                row["verdict"] = "better"
        ceiling = spec.get("ceiling")
        if isinstance(ceiling, (int, float)) and (row["cand_median"] > ceiling if lower else row["cand_median"] < ceiling):
            row["verdict"] = "over floor" if row["verdict"] != "worse" else "worse, over floor"
        rows.append(row)
    return rows


def find_shot_dirs(run: dict) -> Path | None:
    folder = Path(run.get("dir") or "")
    for candidate in (folder, folder / "cold"):
        if any((candidate / f"{s}.png").is_file() for s in LOOK_SHOTS):
            return candidate
    return None


def look_rows(ref: list[dict], cand: list[dict], floors: dict, out: Path) -> list[dict]:
    ref_dirs = [d for d in (find_shot_dirs(r) for r in ref) if d]
    cand_dirs = [(r, d) for r, d in ((r, find_shot_dirs(r)) for r in cand) if d]
    if not ref_dirs or not cand_dirs:
        return []
    stored = (floors.get("look") or {}).get("floors")
    floors_file = None
    if stored:
        floors_file = out / "look-floors.json"
        floors_file.write_text(json.dumps({"floors": stored}), encoding="utf-8")
    shots = ",".join((floors.get("look") or {}).get("shots") or LOOK_SHOTS)
    rows = []
    for run, folder in cand_dirs:
        dest = out / "look" / f"{run.get('arm')}-r{int(run.get('rep') or 0):03d}"
        command = [sys.executable, str(COMPARE), "--ref", str(ref_dirs[0]), "--test", str(folder), "--out", str(dest),
                   "--shots", shots, "--sheet", "--tag", f"{run.get('arm')} r{run.get('rep')}"]
        for extra in ref_dirs[1:]:
            command += ["--ref2", str(extra)]
        if floors_file:
            command += ["--floors", str(floors_file)]
        done = subprocess.run(command, capture_output=True, text=True)
        result = json.loads((dest / "look.json").read_text(encoding="utf-8")) if (dest / "look.json").is_file() else {}
        frame = {name: (shot.get("regions") or {}).get("frame") or {} for name, shot in (result.get("shots") or {}).items()}
        rows.append({"run": f"{run.get('arm')} r{run.get('rep')}", "pass": bool(result.get("pass")) and done.returncode == 0,
                     "shots": {name: {"pass": shot.get("pass"), "fails": shot.get("fails"), "de_mean": frame[name].get("de_mean"),
                                      "ssim_y": frame[name].get("ssim_y")} for name, shot in (result.get("shots") or {}).items()},
                     "report": str(dest / "look.md"), "error": "" if done.returncode == 0 else (done.stderr or done.stdout)[-400:]})
    return rows


def evaluate(records: list[dict], floors: dict, ref_arm: str, cand_arm: str, out: Path, min_runs: int) -> int:
    out.mkdir(parents=True, exist_ok=True)
    ref, cand = by_arm(records, ref_arm), by_arm(records, cand_arm)
    gate = {"schema": "pol51-gate-v1", "name": floors.get("name"), "config": floors.get("config"), "pool": floors.get("pool"),
            "provisional": floors.get("provisional") or "", "ref_arm": ref_arm, "cand_arm": cand_arm,
            "counted": {"ref": len(ref), "cand": len(cand)},
            "uncounted": sum(1 for r in records if not r.get("counted", True)), "failures": []}
    if len(cand) < min_runs or (ref_arm != cand_arm and len(ref) < min_runs):
        gate["verdict"] = "SETUP"
        gate["failures"].append(f"counted runs ref {len(ref)}, cand {len(cand)} < --min-runs {min_runs}")
    else:
        gate["metrics"] = metric_rows(ref, cand, floors)
        allowed = {name: (floors.get("health") or {}).get(name, 0) for name in HEALTH}
        gate["health"] = []
        for run in cand:
            counts = health_of(Path(run.get("dir") or ""))
            bad = {k: v for k, v in counts.items() if v > allowed[k]}
            gate["health"].append({"run": f"r{run.get('rep')}", "counts": counts, "over": bad, "ok": bool(run.get("ok"))})
        gate["look"] = look_rows(ref, cand, floors, out)
        for row in gate["metrics"]:
            if row["verdict"] not in ("same", "better"):
                gate["failures"].append(f"{row['metric']}: {row['verdict']} (cand {fmt(row['cand_median'])}, ref "
                                        f"{row['ref_median'] if row['ref_median'] is None else round(row['ref_median'], 4)},"
                                        f" ceiling {row['ceiling']})")
        for row in gate["health"]:
            if row["over"]:
                gate["failures"].append(f"health {row['run']}: {row['over']} over the allowance")
            if not row["ok"]:
                gate["failures"].append(f"run {row['run']} did not pass its fixture")
        for row in gate["look"]:
            if not row["pass"]:
                gate["failures"].append(f"look {row['run']}: " + "; ".join(
                    f"{n}: {s.get('fails')}" for n, s in row["shots"].items() if not s.get("pass")) + (row["error"] and f" ({row['error'][:120]})"))
        gate["verdict"] = "FAIL" if gate["failures"] else "PASS"
    (out / "gate.json").write_text(json.dumps(gate, indent=1), encoding="utf-8")
    (out / "gate.md").write_text(render(gate), encoding="utf-8")
    print(render(gate))
    return {"PASS": 0, "FAIL": 1}.get(gate["verdict"], 2)


def fmt(value, digits=4) -> str:
    if value is None:
        return "-"
    if isinstance(value, float):
        return f"{value:.{digits}g}"
    return str(value)


def render(gate: dict) -> str:
    lines = [f"# Regression gate: {gate.get('name')} {gate.get('config')} ({gate.get('pool') or 'local'}): **{gate['verdict']}**", ""]
    if gate.get("provisional"):
        lines += [f"Floors are provisional: {gate['provisional']}", ""]
    lines += [f"Counted runs: ref {gate['counted']['ref']}, cand {gate['counted']['cand']}; uncounted {gate['uncounted']}.", ""]
    if gate.get("metrics"):
        lines += ["| metric | ref median | cand median | change | 90 % interval | min change | ceiling | verdict |",
                  "|---|---:|---:|---:|---|---:|---:|---|"]
        for r in gate["metrics"]:
            ci = r.get("ci")
            lines.append(f"| {r['metric']} | {fmt(r['ref_median'])} | {fmt(r['cand_median'])} | {fmt(r.get('delta'))} | "
                         f"{'-' if not ci else f'[{ci[0]:.3g}, {ci[1]:.3g}]'} | {fmt(r.get('min_change'))} | {fmt(r['ceiling'])} | "
                         f"{r['verdict']} |")
        lines.append("")
    if gate.get("health"):
        lines += ["| cand run | passed | " + " | ".join(HEALTH) + " |", "|---|---|" + "---:|" * len(HEALTH)]
        for r in gate["health"]:
            lines.append(f"| {r['run']} | {r['ok']} | " + " | ".join(str(r["counts"][k]) for k in HEALTH) + " |")
        lines.append("")
    if gate.get("look"):
        lines += ["| look run | pass | " + " | ".join(f"{s} dE00 / SSIM" for s in LOOK_SHOTS) + " |", "|---|---|" + "---|" * len(LOOK_SHOTS)]
        for r in gate["look"]:
            cells = [f"{fmt(r['shots'].get(s, {}).get('de_mean'), 3)} / {fmt(r['shots'].get(s, {}).get('ssim_y'), 3)}"
                     for s in LOOK_SHOTS]
            lines.append(f"| {r['run']} | {r['pass']} | " + " | ".join(cells) + " |")
        lines.append("")
    if gate["failures"]:
        lines += ["Failures:", ""] + [f"- {f}" for f in gate["failures"]]
    return "\n".join(lines) + "\n"


def make_floors(records: list[dict], arm: str, name: str, config: str, pool: str, provisional: str, headroom: float,
                out: Path) -> int:
    runs = by_arm(records, arm)
    if len(runs) < 2:
        print(f"floors: {len(runs)} counted runs of arm {arm}; need 2 or more", file=sys.stderr)
        return 2
    metrics = {}
    for metric, effect in DEFAULT_METRICS.items():
        values = [r["metrics"][metric] for r in runs if isinstance((r.get("metrics") or {}).get(metric), (int, float))]
        if values:
            metrics[metric] = {"better": "lower", "min_effect": effect, "ceiling": round(statistics.median(values) * headroom, 4),
                               "made_from_median": round(statistics.median(values), 4), "made_from_n": len(values)}
    health = {k: 0 for k in HEALTH}
    for run in runs:
        for k, v in health_of(Path(run.get("dir") or "")).items():
            health[k] = max(health[k], v)
    look = {}
    shot_dirs = [d for d in (find_shot_dirs(r) for r in runs) if d]
    if len(shot_dirs) >= 2:
        with tempfile.TemporaryDirectory() as tmp:
            target = Path(tmp) / "floors.json"
            subprocess.run([sys.executable, str(COMPARE), "floors", "--runs", *map(str, shot_dirs), "--out", str(target)], check=True)
            look = {"shots": list(LOOK_SHOTS), "floors": json.loads(target.read_text(encoding="utf-8"))["floors"],
                    "made_from_n": len(shot_dirs)}
    floors = {"schema": SCHEMA, "name": name, "config": config, "pool": pool, "provisional": provisional, "headroom": headroom,
              "metrics": metrics, "health": health, "look": look,
              "made_from": sorted({str(Path(r.get("dir") or "").parent.parent) for r in runs})[:8]}
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(floors, indent=1) + "\n", encoding="utf-8")
    print(f"floors: {len(metrics)} metrics, health {health}, look shots {len(look.get('floors') or {})} -> {out}")
    return 0


def metrics_of(result: dict) -> dict[str, float]:
    """The numbers of a result.json v1 the gate reads (the same names cloud records carry)."""
    out = {}
    marks = result.get("markers_s") or {}
    for phase, value in (marks.get("boot") or {}).items():
        if isinstance(value, (int, float)):
            out[f"boot.{phase}"] = float(value)
    for name in ("ready", "first_frame"):
        if isinstance(marks.get(name), (int, float)):
            out[name] = float(marks[name])
    frames = result.get("frames_v1") or {}
    for name in ("p50_ms", "p95_ms", "p99_ms"):
        if isinstance(frames.get(name), (int, float)):
            out[f"frames.{name}"] = float(frames[name])
    before = (result.get("bytes") or {}).get("before_interactive")
    if isinstance(before, (int, float)):
        out["bytes.before_interactive_mb"] = round(before / 1e6, 3)
    return out


def local(args) -> int:
    """The local provider: --runs interleaved reps of ref and cand per mode on this machine's Chrome (webrun.py)."""
    out = Path(args.out)
    stages = {"ref": args.ref_stage, "cand": args.cand_stage}
    code = 0
    for mode in [m for m in args.modes.split(",") if m]:
        fixture, profile = {"loadpair": ("boot", "pair"), "look": ("look", "cold"), "boot": ("boot", "cold"),
                            "perf": ("perf", "cold")}[mode]
        records = []
        for rep in range(1, args.runs + 1):
            order = ["ref", "cand"] if rep % 2 else ["cand", "ref"]
            for arm in order:
                run_dir = out / mode / "runs" / arm / f"r{rep:03d}"
                command = [sys.executable, str(HERE / "webrun.py"), "run", "--stage", stages[arm], "--fixture", fixture,
                           "--profile", profile, "--out", str(run_dir)] + (["--fixtures", args.fixtures] if args.fixtures else [])
                command += args.webrun_args.split()
                done = subprocess.run(command)
                results = {"": run_dir} if (run_dir / "result.json").is_file() else \
                    {f"{n}.": run_dir / n for n in ("cold", "warm") if (run_dir / n / "result.json").is_file()}
                metrics, ok, adapter_ok = {}, bool(results), True
                for prefix, folder in results.items():
                    result = json.loads((folder / "result.json").read_text(encoding="utf-8"))
                    ok = ok and bool(result.get("pass"))
                    adapter = (result.get("browser") or {}).get("adapter") or {}
                    adapter_ok = adapter_ok and not (isinstance(adapter, dict) and adapter.get("isFallbackAdapter"))
                    metrics.update({prefix + k: v for k, v in metrics_of(result).items()})
                records.append({"arm": arm, "rep": rep, "counted": adapter_ok and bool(results), "ok": ok and done.returncode == 0,
                                "metrics": metrics, "dir": str(run_dir)})
        path = out / mode / "records.json"
        path.write_text(json.dumps(records, indent=1), encoding="utf-8")
        print(f"local {mode}: {len(records)} runs -> {path}")
        if any(not by_arm(records, arm) for arm in ("ref", "cand")):
            print(f"local {mode}: an arm has no counted run")
            code = 2
    return code


# --- the test-set gate (EngineTest and other automation sets): per test, the state a candidate build reached against the
# states of the reference build that made the floors ---------------------------------------------------------------------
TESTS_SCHEMA = "pol51-tests-floors-v1"


def load_states(paths: list[str], tier: str, names: list[str] | None) -> dict[str, str]:
    """{test: state} for one tier from comparison rows ([{test, <tier>: Success|Fail|Skipped|NotRun, ...}], e.g. an
    EngineTest compare.json) or from plain {test: state} maps. Later files win per test; tests outside `names` are left
    out; a test of `names` no file mentions is NotRun."""
    states: dict[str, str] = {}
    for path in paths:
        data = json.loads(Path(path).read_text(encoding="utf-8"))
        rows = data if isinstance(data, list) else data.get("tests", data)
        if isinstance(rows, dict):
            states.update({k: v if isinstance(v, str) else v.get("state", "NotRun") for k, v in rows.items()})
            continue
        for row in rows:
            if row.get("test") and isinstance(row.get(tier), str):
                states[row["test"]] = row[tier]
    if names:
        return {n: states.get(n, "NotRun") for n in names}
    return states


def count_states(states: dict[str, str]) -> dict[str, int]:
    out = {"tests": len(states), "pass": 0, "fail": 0, "skipped": 0, "notrun": 0}
    for state in states.values():
        key = {"Success": "pass", "Fail": "fail", "Skipped": "skipped"}.get(state, "notrun")
        out[key] += 1
    out["ran"] = out["pass"] + out["fail"] + out["skipped"]
    return out


def make_test_floors(tiers: dict[str, dict[str, str]], aa: dict[str, dict[str, str]], name: str, test_set: str, config: str,
                     pool: str, made_from: list[str], provisional: str, out: Path) -> int:
    """Floors per tier: the passing tests, the counts, and the flaky tests (a different state in the A/A run of the same
    build, when given). Allowances: lost passes and lost runs up to the A/A spread (a host that traps drops its batch)."""
    floors = {"schema": TESTS_SCHEMA, "name": name, "set": test_set, "config": config, "pool": pool, "provisional": provisional,
              "made_from": made_from, "tiers": {}}
    for tier, states in tiers.items():
        counts = count_states(states)
        if not counts["ran"]:
            print(f"tests-floors: tier {tier}: no test ran", file=sys.stderr)
            return 2
        other = aa.get(tier) or {}
        # flaky: ran in both runs of the same build with a different pass state (a batch that did not run in the A/A run,
        # a host trap or timeout, is not a test property: it sets the lost_ran allowance instead)
        flaky = sorted(n for n in states if n in other and "NotRun" not in (states[n], other[n])
                       and (states[n] == "Success") != (other[n] == "Success"))
        lost_runs = sum(1 for n in states if n in other and (states[n] == "NotRun") != (other[n] == "NotRun"))
        floors["tiers"][tier] = {
            "counts": counts, "aa_counts": count_states(other) if other else None,
            "passing": sorted(n for n, s in states.items() if s == "Success" and n not in flaky),
            "flaky": flaky,
            "allow": {"lost_pass": 0, "lost_ran": lost_runs},
            "states": dict(sorted(states.items()))}
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(floors, indent=1) + "\n", encoding="utf-8")
    print("tests-floors: " + "; ".join(f"{t}: {f['counts']['pass']} pass of {f['counts']['tests']} ({f['counts']['ran']} ran), "
                                         f"{len(f['flaky'])} flaky" for t, f in floors["tiers"].items()) + f" -> {out}")
    return 0


def evaluate_tests(tiers: dict[str, dict[str, str]], floors: dict, out: Path) -> int:
    """FAIL when a floor-passing test (not flaky) does not pass, beyond allow.lost_pass, or fewer tests ran than the floor
    allows; SETUP when a gated tier has no candidate states. New passes are listed (re-baseline to keep them)."""
    out.mkdir(parents=True, exist_ok=True)
    gate = {"schema": "pol51-tests-gate-v1", "name": floors.get("name"), "set": floors.get("set"), "config": floors.get("config"),
            "pool": floors.get("pool"), "provisional": floors.get("provisional") or "", "tiers": {}, "failures": []}
    setup = False
    for tier, spec in (floors.get("tiers") or {}).items():
        states = tiers.get(tier)
        if not states or not count_states(states)["ran"]:
            gate["failures"].append(f"{tier}: no candidate results (nothing ran)")
            setup = True
            continue
        counts = count_states(states)
        # lost: a floor-passing test that ran and did not pass; one that did not run counts against the run allowance
        lost = [n for n in spec["passing"] if states.get(n, "NotRun") not in ("Success", "NotRun")]
        gained = sorted(n for n, s in states.items() if s == "Success" and n not in spec["passing"] and n not in spec["flaky"])
        floor_ran = spec["counts"]["ran"] - spec["allow"]["lost_ran"]
        row = {"counts": counts, "floor": spec["counts"], "lost": [{"test": n, "state": states.get(n, "NotRun")} for n in lost],
               "gained": gained, "flaky_seen": [n for n in spec["flaky"] if states.get(n) != spec["states"].get(n)],
               "verdict": "PASS"}
        if len(lost) > spec["allow"]["lost_pass"]:
            row["verdict"] = "FAIL"
            gate["failures"].append(f"{tier}: {len(lost)} floor-passing test(s) no longer pass (allowed "
                                    f"{spec['allow']['lost_pass']}): " + ", ".join(n.split('.')[-1] for n in lost[:6]))
        if counts["ran"] < floor_ran:
            row["verdict"] = "FAIL"
            gate["failures"].append(f"{tier}: {counts['ran']} tests ran, floor {spec['counts']['ran']} - "
                                    f"{spec['allow']['lost_ran']} allowed")
        gate["tiers"][tier] = row
    gate["verdict"] = "SETUP" if setup else "FAIL" if gate["failures"] else "PASS"
    (out / "gate.json").write_text(json.dumps(gate, indent=1), encoding="utf-8")
    (out / "gate.md").write_text(render_tests(gate), encoding="utf-8")
    print(render_tests(gate))
    return {"PASS": 0, "FAIL": 1}.get(gate["verdict"], 2)


def render_tests(gate: dict) -> str:
    lines = [f"# Test-set regression gate: {gate.get('name')} {gate.get('set')} {gate.get('config')} ({gate.get('pool')}): "
             f"**{gate['verdict']}**", ""]
    if gate.get("provisional"):
        lines += [f"Floors are provisional: {gate['provisional']}", ""]
    lines += ["| tier | pass (floor) | fail | skipped | not run | ran (floor) | lost | gained | flaky changed | verdict |",
              "|---|---:|---:|---:|---:|---:|---:|---:|---:|---|"]
    for tier, r in gate["tiers"].items():
        c, f = r["counts"], r["floor"]
        lines.append(f"| {tier} | {c['pass']} ({f['pass']}) | {c['fail']} | {c['skipped']} | {c['notrun']} | {c['ran']} "
                     f"({f['ran']}) | {len(r['lost'])} | {len(r['gained'])} | {len(r['flaky_seen'])} | {r['verdict']} |")
    lines.append("")
    for tier, r in gate["tiers"].items():
        if r["lost"]:
            lines += [f"Lost on {tier} (passed at the floors):", ""] + [f"- {x['test']}: {x['state']}" for x in r["lost"]] + [""]
        if r["gained"]:
            lines += [f"Gained on {tier} (re-baseline to keep): {len(r['gained'])}", ""]
    if gate["failures"]:
        lines += ["Failures:", ""] + [f"- {f}" for f in gate["failures"]]
    return "\n".join(lines) + "\n"


def tiers_from(args_tiers: list[str], names: list[str] | None) -> dict[str, dict[str, str]]:
    """--tier TIER=<file>[,<file>...] (repeatable) -> {tier: states}."""
    out = {}
    for item in args_tiers:
        tier, _, files = item.partition("=")
        out[tier] = load_states([f for f in files.split(",") if f], tier, names)
    return out


def test_names(path: str) -> list[str] | None:
    if not path:
        return None
    return [line.strip() for line in Path(path).read_text(encoding="utf-8").splitlines() if line.strip() and not line.startswith("#")]


def selftest_tests(tmp: Path) -> bool:
    names = [f"T.{i}" for i in range(10)]
    ref = [{"test": n, "desktop": "Success" if i < 6 else "Fail"} for i, n in enumerate(names)]
    aa = [dict(r, desktop="Fail") if r["test"] == "T.5" else r for r in ref]  # T.5 flips in the A/A run: flaky
    lost = [dict(r, desktop="Fail") if r["test"] == "T.0" else r for r in ref]
    crash = [dict(r, desktop="NotRun") if r["test"] in ("T.0", "T.1", "T.6", "T.7") else r for r in ref]
    files = {}
    for key, rows in (("ref", ref), ("aa", aa), ("lost", lost), ("crash", crash)):
        files[key] = tmp / f"tests-{key}.json"
        files[key].write_text(json.dumps(rows), encoding="utf-8")
    load = lambda key: {"desktop": load_states([str(files[key])], "desktop", names)}  # noqa: E731
    rc = make_test_floors(load("ref"), load("aa"), "selftest", "set", "Development", "none", [], "", tmp / "tests-floors.json")
    floors = json.loads((tmp / "tests-floors.json").read_text(encoding="utf-8"))
    same = evaluate_tests(load("aa"), floors, tmp / "tests-aa")
    bad = evaluate_tests(load("lost"), floors, tmp / "tests-lost")
    dead = evaluate_tests(load("crash"), floors, tmp / "tests-crash")
    none = evaluate_tests({}, floors, tmp / "tests-none")
    ok = rc == 0 and floors["tiers"]["desktop"]["flaky"] == ["T.5"] and same == 0 and bad == 1 and dead == 1 and none == 2
    print(f"regress_gate selftest (tests): {'PASS' if ok else 'FAIL'} (A/A {same}, lost {bad}, crash {dead}, none {none})")
    return ok


def selftest() -> int:
    tmp = Path(tempfile.mkdtemp(prefix="pol51-selftest-"))
    rng = random.Random(7)
    recs = []
    for arm, shift in (("ref", 0.0), ("same", 0.0), ("slow", 0.8)):
        for rep in range(1, 7):
            d = tmp / arm / f"r{rep:03d}"
            d.mkdir(parents=True)
            (d / "result.json").write_text(json.dumps({"pass": True, "counters": {"webgpu_errors": 1 if arm == "slow" and rep == 1 else 0}}),
                                           encoding="utf-8")
            recs.append({"arm": arm, "rep": rep, "counted": True, "ok": True, "dir": str(d),
                         "metrics": {"cold.ready": 4.0 + shift + rng.uniform(-0.1, 0.1), "cold.bytes.before_interactive_mb": 40.0}})
    rc = make_floors(recs, "ref", "selftest", "Shipping", "none", "selftest", 1.25, tmp / "floors.json")
    floors = json.loads((tmp / "floors.json").read_text(encoding="utf-8"))
    aa = evaluate(recs, floors, "ref", "same", tmp / "aa", 3)
    bad = evaluate(recs, floors, "ref", "slow", tmp / "bad", 3)
    setup = evaluate(recs[:2], floors, "ref", "same", tmp / "setup", 3)
    ok = rc == 0 and aa == 0 and bad == 1 and setup == 2
    gate = json.loads((tmp / "bad" / "gate.json").read_text(encoding="utf-8"))
    ok = ok and any("health" in f for f in gate["failures"]) and any("cold.ready" in f for f in gate["failures"])
    ok = selftest_tests(tmp) and ok
    print(f"regress_gate selftest: {'PASS' if ok else 'FAIL'} (A/A {aa}, slow {bad}, too few {setup}) in {tmp}")
    return 0 if ok else 1


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="command", required=True)
    e = sub.add_parser("evaluate")
    e.add_argument("--records", action="append", required=True)
    e.add_argument("--floors", required=True)
    e.add_argument("--ref", default="ref")
    e.add_argument("--cand", default="cand")
    e.add_argument("--out", required=True)
    e.add_argument("--min-runs", type=int, default=3)
    f = sub.add_parser("floors")
    f.add_argument("--records", action="append", required=True)
    f.add_argument("--arm", default="ref")
    f.add_argument("--name", required=True)
    f.add_argument("--config", default="Shipping")
    f.add_argument("--pool", default="g6")
    f.add_argument("--provisional", default="")
    f.add_argument("--headroom", type=float, default=1.25)
    f.add_argument("--out", required=True)
    lo = sub.add_parser("local")
    lo.add_argument("--ref-stage", required=True)
    lo.add_argument("--cand-stage", required=True)
    lo.add_argument("--runs", type=int, default=3)
    lo.add_argument("--modes", default="loadpair,look")
    lo.add_argument("--fixtures", default="")
    lo.add_argument("--webrun-args", default="", help="more webrun.py run switches (e.g. --net 300mbit, --headless)")
    lo.add_argument("--out", required=True)
    tf = sub.add_parser("tests-floors", help="floors of a test set (EngineTest) from a reference build's per-test states")
    tf.add_argument("--tier", action="append", required=True, help="TIER=<compare.json>[,...] of the reference build")
    tf.add_argument("--aa", action="append", default=[], help="TIER=<compare.json> of an A/A run of the same build (flaky tests)")
    tf.add_argument("--tests", default="", help="the set: one test name per line (default: every test in the files)")
    tf.add_argument("--name", required=True)
    tf.add_argument("--set", default="")
    tf.add_argument("--config", default="Development")
    tf.add_argument("--pool", default="g6")
    tf.add_argument("--made-from", action="append", default=[])
    tf.add_argument("--provisional", default="")
    tf.add_argument("--out", required=True)
    te = sub.add_parser("tests-evaluate", help="a candidate build's per-test states against a test set's floors")
    te.add_argument("--tier", action="append", required=True, help="TIER=<compare.json>[,...] of the candidate build")
    te.add_argument("--floors", required=True)
    te.add_argument("--out", required=True)
    sub.add_parser("selftest")
    args = parser.parse_args(argv)
    if args.command == "tests-floors":
        names = test_names(args.tests)
        return make_test_floors(tiers_from(args.tier, names), tiers_from(args.aa, names), args.name, args.set or
                                Path(args.tests).stem, args.config, args.pool, args.made_from, args.provisional, Path(args.out))
    if args.command == "tests-evaluate":
        floors = json.loads(Path(args.floors).read_text(encoding="utf-8"))
        names = sorted({n for spec in floors["tiers"].values() for n in spec["states"]})
        return evaluate_tests(tiers_from(args.tier, names), floors, Path(args.out))
    if args.command == "evaluate":
        floors = json.loads(Path(args.floors).read_text(encoding="utf-8"))
        return evaluate(load_records(args.records), floors, args.ref, args.cand, Path(args.out), args.min_runs)
    if args.command == "floors":
        return make_floors(load_records(args.records), args.arm, args.name, args.config, args.pool, args.provisional,
                           args.headroom, Path(args.out))
    if args.command == "local":
        return local(args)
    return selftest()


if __name__ == "__main__":
    sys.exit(main())
