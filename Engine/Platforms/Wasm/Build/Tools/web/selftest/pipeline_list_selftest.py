"""Self-test of pipeline_list.py: small made-up console logs in a temporary folder, no engine, no browser.

  python -I pipeline_list_selftest.py

Checks: a log from an engine without UE_PIPELINE_READY is placed by its ready line alone, also with a window, and the tool names
each such run that logged pipelines after its ready line (by the log as given and its page load), but neither a run with nothing
after READY nor any run under --no-split; a run that logs its ready signal puts a record made before it in the start-up part,
unmarked, also one logged after the ready line and also without a window, while a record logged before the ready line stays
there unmarked whatever its clock (the clock only moves records toward the start-up part); on the desktop tier
(SF_WEBGPU_SM5) a pipeline a
record of which carries "sync" within the window after its run's ready signal stays in the start-up part, marked "soon":1 and
after the other start-up lines, while one without "sync", one past the window and one made after a map change go after ready;
the window includes both its ends (a record at the ready signal, one exactly the window after it, also where those seconds are
not exact in binary) and the run's first map change after READY ends it there, also one logged before the ready signal's line;
a pipeline first made by a skippable draw and recorded again with "sync" is placed by that record, also by --prune; "t" and
"sync" never reach the list; other shader formats get no window unless --soon-window says so, which refuses a value that is not
a finite number of milliseconds or is below 0; a clock value that is not one counts as no clock; each page load in a log is
placed against its own ready signal; a merge writes new pre-READY lines before
marked ones, clears the mark when a run makes the pipeline before its ready line, keeps it otherwise, and keeps the
{"after":"ready"} line while marked lines remain, also with nothing after it; --no-split drops the marks; --prune marks from the
logs alone; a record's back-buffer mask ("bb") reaches the list on its own line. The temporary folder is removed when every check passes.
"""

from __future__ import annotations

import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

TOOL = Path(__file__).resolve().parent.parent / "pipeline_list.py"
DESK, MOB = "SF_WEBGPU_SM5", "SF_WEBGPU_ES3_1"
MARKER = {"after": "ready"}


def render(key: int, t: float, sync: bool = False) -> dict:
    line = {"key": key, "vs": f"{key:016X}", "ps": "00000000000000AA", "levers": "", "t": t}
    if sync:
        line["sync"] = 1
    return line


def compute(key: int, t: float) -> dict:
    return {"key": key, "cs": f"{key:016X}", "entry": "MainCS", "levers": "", "sync": 1, "t": t}


def record(shader_format: str, line: dict) -> str:
    return f"[    1.000] log: LogWasmPipelines: Display: UE_PIPELINE {shader_format} {json.dumps(line, separators=(',', ':'))}"


def write_log(folder: Path, name: str, lines: list) -> Path:
    path = folder / name
    path.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    return path


def read(out: Path, shader_format: str):
    """(start-up lines, after-ready lines, has the marker) as dicts; nothing when the tool wrote no list"""
    start, after, marker = [], [], False
    path = out / f"PipelinePrewarm-{shader_format}.jsonl"
    if not path.exists():
        return start, after, marker
    for text in path.read_text(encoding="utf-8").splitlines():
        if not text.strip():
            continue
        line = json.loads(text)
        if line == MARKER:
            marker = True
            continue
        (after if marker else start).append(line)
    return start, after, marker


def ids(lines: list) -> list:
    """(kind, key) of each line: a render and a compute pipeline may share a key value"""
    return [("c" if "cs" in line else "r", line["key"]) for line in lines]


def marks(lines: list) -> list:
    return [line.get("soon") for line in lines]


def tagged_run(shader_format: str) -> list:
    """A run from an engine that tags its records: ready signal at 5 s on the records' clock, a map change at 30 s"""
    return ["log: UE_RUN BOOT page 77",
            record(shader_format, render(1, 1.0)),                 # before ready: start-up
            "UE_RUN READY",
            record(shader_format, render(2, 4.9, sync=True)),      # made before the ready signal, logged after its line
                                                                   # (the clock places it: start-up, unmarked)
            "log: LogWasmPipelines: Display: UE_PIPELINE_READY 5.000",
            record(shader_format, compute(3, 7.0)),                # 2 s after ready, a dispatch: soon
            record(shader_format, render(4, 8.0)),                 # 3 s after, skippable: after ready
            record(shader_format, render(5, 9.0, sync=True)),      # 4 s after, a depth write: soon
            record(shader_format, compute(6, 20.0)),               # 15 s after: past the window
            "log: LogWasmPipelines: Display: UE_PIPELINE_MAP 30.000",
            record(shader_format, compute(7, 31.0))]               # after a map change: after ready


def main() -> int:
    failures = []

    def check(name: str, condition: bool, detail: str = "") -> None:
        print(("PASS " if condition else "FAIL ") + name + ("" if condition else f": {detail}"))
        if not condition:
            failures.append(name)

    def run(out: Path, *args: str) -> subprocess.CompletedProcess:
        result = subprocess.run([sys.executable, "-I", str(TOOL), "--out", str(out), *args], capture_output=True, text=True)
        check(f"the tool ran ({out.name})", result.returncode == 0, result.stderr.strip()[-300:])
        return result

    folder = Path(tempfile.mkdtemp(prefix="pipeline-list-selftest-"))
    R, C = "r", "c"

    desk_log = write_log(folder, "desk.log", tagged_run(DESK))
    out = folder / "desk"
    run(out, "--replace", str(desk_log))
    start, after, marker = read(out, DESK)
    check("desktop: start-up = pre-READY lines (by the clock too), then the soon ones",
          ids(start) == [(R, 1), (R, 2), (C, 3), (R, 5)], str(ids(start)))
    check("desktop: soon lines marked, others not", marks(start) == [None, None, 1, 1], str(marks(start)))
    check("desktop: skippable, past-window and other-map lines after ready", ids(after) == [(R, 4), (C, 6), (C, 7)],
          str(ids(after)))
    check("desktop: \"t\" and \"sync\" never reach the list", all("t" not in l and "sync" not in l for l in start + after))
    check("desktop: split", marker)

    run(folder / "desk0", "--replace", "--soon-window", "0", str(desk_log))
    start, after, _ = read(folder / "desk0", DESK)
    check("--soon-window 0: no window, the clock still puts a use before the signal in start-up",
          ids(start) == [(R, 1), (R, 2)] and marks(start) == [None, None] and len(after) == 5,
          f"{ids(start)} / {ids(after)}")

    mob_log = write_log(folder, "mob.log", tagged_run(MOB))
    run(folder / "mob", "--replace", str(mob_log))
    start, after, _ = read(folder / "mob", MOB)
    check("mobile: no window by default", ids(start) == [(R, 1), (R, 2)] and marks(start) == [None, None], str(ids(start)))
    run(folder / "mob10", "--replace", "--soon-window", "10", str(mob_log))
    start, after, _ = read(folder / "mob10", MOB)
    check("mobile: --soon-window 10 applies", ids(start) == [(R, 1), (R, 2), (C, 3), (R, 5)], str(ids(start)))
    for bad in ("inf", "nan", "-1", "1e306"):
        result = subprocess.run([sys.executable, "-I", str(TOOL), "--out", str(folder / "bad"), "--soon-window", bad,
                                 str(mob_log)], capture_output=True, text=True)
        check(f"--soon-window {bad} refused", result.returncode == 2 and "--soon-window" in result.stderr, result.stderr[-200:])

    # a pipeline a skippable draw made, recorded again with "sync" by a later use: placed by that record
    again = ["log: UE_RUN BOOT page 78", "UE_RUN READY", "UE_PIPELINE_READY 5.000",
             record(DESK, render(8, 6.0)), record(DESK, render(8, 8.0, sync=True)),
             record(DESK, render(9, 6.0)), record(DESK, render(9, 18.0, sync=True))]
    run(folder / "again", "--replace", str(write_log(folder, "again.log", again)))
    start, after, _ = read(folder / "again", DESK)
    check("recorded again with sync in the window: soon", ids(start) == [(R, 8)] and marks(start) == [1], str(start))
    check("recorded again with sync past the window: after ready", ids(after) == [(R, 9)], str(after))

    # an engine from before the tags, alone and mixed with a tagged run: no window for its runs, and the tool says so
    old = [l for l in tagged_run(DESK) if "UE_PIPELINE_READY" not in l and "UE_PIPELINE_MAP" not in l]
    old_log = write_log(folder, "old.log", old)
    result = run(folder / "old", "--replace", "--soon-window", "10", str(old_log))
    start, after, _ = read(folder / "old", DESK)
    check("older engine: placed by the ready line alone", ids(start) == [(R, 1)] and len(after) == 6,
          f"{ids(start)} / {ids(after)}")
    check("older engine: says the window was not applied", "1 of 1" in result.stdout and "old.log" in result.stdout,
          result.stdout)
    check("older engine: the note names the log as given and its page load", f"{old_log} (page load 1)" in result.stdout,
          result.stdout)
    unready = [l for l in old if "UE_RUN READY" not in l]   # a run that ended before READY: every record is start-up
    result = run(folder / "unready", "--replace", str(write_log(folder, "unready.log", unready)))
    check("a run with nothing after READY is not named", "note:" not in result.stdout, result.stdout)
    result = run(folder / "old-nosplit", "--replace", "--no-split", str(old_log))
    check("--no-split: no note and no window", "note:" not in result.stdout and "soon window" not in result.stdout,
          result.stdout)
    result = run(folder / "old-nowindow", "--replace", "--soon-window", "0", str(old_log))
    check("--soon-window 0: no note and no window", "note:" not in result.stdout and "soon window" not in result.stdout,
          result.stdout)
    result = run(folder / "old-mob", "--replace", str(write_log(folder, "old-mob.log", [l.replace(DESK, MOB) for l in old])))
    check("a tier with no window by default: no note and no window",
          "note:" not in result.stdout and "soon window" not in result.stdout, result.stdout)
    result = run(folder / "mixed", "--replace", str(old_log), str(desk_log))
    check("mixed logs: says which runs got no window", "1 of 2" in result.stdout and "old.log" in result.stdout, result.stdout)

    # two page loads in one log: each against its own ready line and ready signal
    two = ["log: UE_RUN BOOT page 70", record(DESK, render(11, 1.0)), "UE_RUN READY",
           "UE_PIPELINE_READY 20.000", record(DESK, render(12, 25.0)),
           "log: UE_RUN BOOT page 71", record(DESK, render(13, 1.0)), "UE_RUN READY",
           "UE_PIPELINE_READY 2.000", record(DESK, compute(14, 10.0))]
    run(folder / "two", "--replace", str(write_log(folder, "two.log", two)))
    start, after, _ = read(folder / "two", DESK)
    check("two page loads: the second load's pre-READY line is start-up", (R, 13) in ids(start), str(ids(start)))
    check("two page loads: the second load's window uses its own ready signal",
          [l.get("soon") for l in start if l["key"] == 14] == [1], str(start))

    # the window's ends on the desktop tier (10 s): sync records at the ready signal and exactly 10 s after it are soon, one
    # just past that goes after ready; in a second page load a map change inside the window ends it at the change; in a
    # third the first map change counts, also with its line before the ready signal's; in a fourth the window's end is
    # 8.100 + 10 = 18.100 s, which binary floating point does not reach exactly
    edges = ["log: UE_RUN BOOT page 80", "UE_RUN READY", "UE_PIPELINE_READY 2.000",
             record(DESK, compute(31, 2.0)), record(DESK, compute(32, 12.0)), record(DESK, compute(33, 12.001)),
             "log: UE_RUN BOOT page 81", "UE_RUN READY", "UE_PIPELINE_READY 2.000",
             record(DESK, compute(34, 5.999)), "UE_PIPELINE_MAP 6.000",
             record(DESK, compute(35, 6.0)), record(DESK, compute(36, 7.0)),
             "log: UE_RUN BOOT page 83", "UE_RUN READY", "UE_PIPELINE_MAP 3.000", "UE_PIPELINE_READY 2.000",
             record(DESK, compute(37, 2.5)), record(DESK, compute(38, 3.5)), "UE_PIPELINE_MAP 20.000",
             "log: UE_RUN BOOT page 84", "UE_RUN READY", "UE_PIPELINE_READY 8.100",
             record(DESK, compute(39, 18.1)), record(DESK, compute(40, 18.101))]
    run(folder / "edges", "--replace", str(write_log(folder, "edges.log", edges)))
    start, after, _ = read(folder / "edges", DESK)
    check("window ends: at the ready signal, 10 s after it (also 8.100 to 18.100) and before the first map change: soon",
          ids(start) == [(C, 31), (C, 32), (C, 34), (C, 37), (C, 39)] and marks(start) == [1] * 5, str(start))
    check("window ends: just past 10 s, at the first map change and after it: after ready",
          ids(after) == [(C, 33), (C, 35), (C, 36), (C, 38), (C, 40)], str(ids(after)))

    # --prune places a pipeline recorded again with sync by that record, from the logs alone (a merge would keep both in the
    # start-up part, unmarked): of two plain start-up lines one is marked by the window and one goes after ready
    again_pruned = folder / "again-pruned"
    early = ["log: UE_RUN BOOT page 82", record(DESK, render(8, 1.0)), record(DESK, render(9, 1.0)), "UE_RUN READY"]
    run(again_pruned, "--replace", str(write_log(folder, "early.log", early)))
    run(again_pruned, "--prune", str(folder / "again.log"))
    start, after, _ = read(again_pruned, DESK)
    check("--prune: recorded again with sync in the window soon, past it after ready",
          ids(start) == [(R, 8)] and marks(start) == [1] and ids(after) == [(R, 9)], f"{start} / {after}")

    # a record time or a ready signal that is not a finite number of milliseconds: no clock, so the line places the record
    odd = ["log: UE_RUN BOOT page 85", "UE_RUN READY", "UE_PIPELINE_READY 2.000", record(DESK, compute(41, float("inf"))),
           record(DESK, compute(46, int("9" * 400))), record(DESK, compute(47, True)),
           "log: UE_RUN BOOT page 86", "UE_RUN READY", "UE_PIPELINE_READY " + "9" * 400, record(DESK, compute(42, 3.0)),
           "log: UE_RUN BOOT page 88", "UE_RUN READY", "UE_PIPELINE_READY 2.000", "UE_PIPELINE_MAP " + "9" * 400,
           record(DESK, compute(48, 3.0)), "UE_PIPELINE_MAP 20.000"]   # a first map change with no clock closes the window
    run(folder / "odd", "--replace", str(write_log(folder, "odd.log", odd)))
    start, after, _ = read(folder / "odd", DESK)
    check("a clock value that is not a finite number of ms counts as no clock",
          not start and ids(after) == [(C, 41), (C, 46), (C, 47), (C, 42), (C, 48)], f"{start} / {after}")

    # logged before the ready line but made after the ready signal (the line reached the console late): start-up, unmarked,
    # with sync inside the window too; the clock only moves records toward the start-up part
    early = ["log: UE_RUN BOOT page 87", "UE_PIPELINE_READY 2.000", record(DESK, compute(43, 2.5)),
             record(DESK, render(44, 2.6)), "UE_RUN READY", record(DESK, render(45, 2.7))]
    run(folder / "early", "--replace", str(write_log(folder, "early-line.log", early)))
    start, after, _ = read(folder / "early", DESK)
    check("logged before the ready line: start-up, unmarked, whatever the clock",
          ids(start) == [(C, 43), (R, 44)] and marks(start) == [None, None] and ids(after) == [(R, 45)], f"{start} / {after}")

    # merges into the desktop list (start-up 1, 2, soon 3 and 5; after ready 4, 6, 7)
    merged = folder / "merged"
    run(merged, "--replace", str(desk_log))
    later = ["log: UE_RUN BOOT page 72",
             record(DESK, compute(3, 1.0)),          # the soon dispatch, now made before ready: its mark goes
             record(DESK, render(15, 1.5)),          # a new pre-READY line: written before the marked ones
             record(DESK, render(4, 1.8)),           # an after-ready line, now made before ready: start-up, unmarked
             "UE_RUN READY", "UE_PIPELINE_READY 2.000",
             record(DESK, render(1, 3.0, sync=True)),  # a plain start-up line used in the window: stays plain
             record(DESK, render(5, 40.0, sync=True))]  # a soon line used past the window: stays soon
    run(merged, str(write_log(folder, "later.log", later)))
    start, after, marker = read(merged, DESK)
    check("merge: new and newly plain start-up lines before the marked one",
          ids(start) == [(R, 1), (R, 2), (C, 3), (R, 4), (R, 15), (R, 5)], str(ids(start)))
    check("merge: only the soon line used past the window keeps its mark", marks(start) == [None] * 5 + [1], str(marks(start)))
    check("merge: the rest stays after ready", ids(after) == [(C, 6), (C, 7)] and marker, f"{ids(after)} {marker}")

    only_soon = ["log: UE_RUN BOOT page 73", record(DESK, render(21, 1.0)), "UE_RUN READY",
                 "UE_PIPELINE_READY 2.000", record(DESK, compute(22, 3.0))]
    lone = folder / "lone"
    run(lone, "--replace", str(write_log(folder, "only-soon.log", only_soon)))
    start, after, marker = read(lone, DESK)
    check("nothing after ready but soon lines: still split", marker and not after, f"{marker} {after}")
    run(lone, "--soon-window", "0", str(write_log(folder, "pre-only.log", only_soon[:3])))
    start, after, marker = read(lone, DESK)
    check("a later merge keeps the mark and the split", marker and marks(start) == [None, 1], f"{marker} {start}")
    run(lone, "--no-split", str(write_log(folder, "pre-only2.log", only_soon[:3])))
    start, after, marker = read(lone, DESK)
    check("--no-split: one part, no marks", not marker and not after and marks(start) == [None, None], f"{marker} {start}")

    # --prune: the logs alone place and mark each pipeline
    pruned = folder / "pruned"
    run(pruned, "--replace", str(desk_log))
    prune_log = ["log: UE_RUN BOOT page 74", record(DESK, compute(3, 1.0)), "UE_RUN READY", "UE_PIPELINE_READY 2.000",
                 record(DESK, render(5, 3.0, sync=True))]
    run(pruned, "--prune", str(write_log(folder, "prune.log", prune_log)))
    start, after, _ = read(pruned, DESK)
    check("--prune: only these logs' pipelines, marked by them", ids(start) == [(C, 3), (R, 5)] and marks(start) == [None, 1],
          str(start))

    # The back-buffer mask ("bb", UE-413628): the replay maps the marked targets to the device's canvas format, so the list
    # keeps it as recorded, on the line it was recorded on
    marked = folder / "marked"
    bb_line = dict(render(11, 1.0), colors=[22], bb=1)
    off_line = dict(render(12, 1.0), colors=[22])
    run(marked, "--replace", str(write_log(folder, "bb.log", ["log: UE_RUN BOOT page 75", record(MOB, bb_line), record(MOB, off_line),
                                                                  "UE_RUN READY"])))
    start, after, _ = read(marked, MOB)
    check("\"bb\" kept on the line recorded with it, none added to another",
          [(l["key"], l.get("bb")) for l in start] == [(11, 1), (12, None)], str(start))
    # a pipeline made off-screen and recorded again for a later back-buffer use: one line, its targets' masks combined
    again = dict(render(12, 2.0), colors=[22], bb=1)
    run(marked, str(write_log(folder, "bb2.log", ["log: UE_RUN BOOT page 76", record(MOB, off_line), record(MOB, again),
                                                  "UE_RUN READY"])))
    start, after, _ = read(marked, MOB)
    check("a later record with \"bb\" marks the pipeline's one line",
          [(l["key"], l.get("bb")) for l in start] == [(11, 1), (12, 1)], str(start))

    if failures:
        print(f"pipeline_list selftest: {len(failures)} FAILED (files kept in {folder})")
        return 1
    shutil.rmtree(folder, ignore_errors=True)
    print("pipeline_list selftest: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
