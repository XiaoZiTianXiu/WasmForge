"""Merge the pipelines a -WebGPUPipelineRecord run logged into a project's pipeline prewarm lists.

Usage: python -I pipeline_list.py --out <Project>/Build/Wasm/PipelinePrewarm <console.log> [<console.log> ...]
                                 [--replace | --prune] [--no-split] [--soon-window <seconds>]

A run with -WebGPUPipelineRecord logs every new render and compute pipeline as
"UE_PIPELINE <shader format> <json line>" (WasmPage WasmPipelinePrewarm.cpp); run_page.py writes the page's console to
<out>/console.log. This tool collects those lines into PipelinePrewarm-<shader format>.jsonl, one file per renderer tier,
which UAT stages into the project's Content folder and the game compiles at the end of engine init.

Lines are merged with the list already there (--replace starts it afresh) and deduplicated by the RHI's pipeline key, so
several recording runs (the front end, each map, both tiers) add up. The order is first seen first: the pipelines needed
earliest are compiled first. Console logs may be gzipped (.gz), as the harness keeps them.

--prune keeps the list's order but drops every pipeline that none of the given logs recorded: re-record the project's runs
after a content change and prune with all of them, so pipelines of deleted or changed materials do not stay in the list
for good. It prunes only the tiers the logs recorded (another tier's list is left as it is, with a note), and it changes
nothing when a log holds an unreadable UE_PIPELINE line, since that pipeline would look unrecorded. A list line that
cannot be read (cut off, or not UTF-8) is skipped with a warning, and the list is written to a temporary file that
replaces it only when complete, so an interrupted run never leaves a cut-off list behind.

Split at ready: a pipeline a run first made after its "UE_RUN READY" line goes after a {"after":"ready"} line, which
the game's prewarm queues at its ready signal instead of at the end of engine init (Wasm.PipelinePrewarmSplit), so the
start-up part does not wait behind pipelines nobody draws before the game is ready. A pipeline any run made before its
ready line stays in the start-up part, and so does one whose record the run's clock puts before its ready signal
(UE_PIPELINE_READY, below): the page prints the ready line and the engine logs the records by different paths, which
reach the console up to tens of ms apart. Each engine run in a log (each "UE_RUN BOOT page") has its own ready line.
--no-split writes one part, as before.

Soon after ready: a pipeline also stays in the start-up part when a record of it that carries "sync" came at or after its
run's ready signal and at most --soon-window seconds after it (both ends included, on the engine's 1 ms clock), before
the run's first map change after that signal: a use that cannot wait for the pipeline needed it soon after READY, on the
map the run was on then. A list made without a window from logs without that clock (an engine from before it), one page
load per log, is the same as before. A dispatch is never skipped, nor is a draw that writes depth or stencil
(r.WebGPU.SyncDepthWrites) or that a kept frame needs (a sky, reflection or scene capture, Lumen's surface cache): the RHI
makes such a pipeline synchronously when it is not compiled yet, on the browser's GPU main thread, and no frame is shown
meanwhile. Queued only at the ready signal, the compute pipelines Lyra's desktop tier dispatches in its first seconds after
READY were still waiting there, and the page froze for about 3 s after the loading cover lifted. The recording says which
uses could not wait ("sync":1 on a record; the RHI records a pipeline again when such a use comes after a skippable one)
and when the run became ready and left its first map, on the records' clock ("UE_PIPELINE_READY <seconds>",
"UE_PIPELINE_MAP <seconds>", the clock of each record's "t"). A run without those lines (an engine from before them) gets
no window, and where a window applies the tool names each such run that logged pipelines after READY. The window is 10 s
for the desktop tier (SF_WEBGPU_SM5), where it was measured, and off for other shader formats unless --soon-window is
given. A line in the
start-up part only by the window carries "soon":1 (the game ignores it): such lines follow the others in that part, also
across merges and with --prune, the list keeps its {"after":"ready"} line while it has one, and a run that makes the
pipeline before its ready line clears the mark. A part's compute pipelines compile before its render pipelines (the RHI
starts every waiting compute prewarm first), so READY comes later by their compile time. A merge never moves a pipeline
out of the start-up part: a narrower window takes effect with --prune over the runs' logs or with --replace.

The RHI also logs a timing line per async pipeline under the same marker ({"compiled": <key>, "ms": ...}). Those are not
pipelines: they are left out, and dropped from an existing list too (the game's prewarm counts them as unusable lines).
"""
import argparse
import gzip
import json
import math
import os
import re
import shutil
import sys

MARKER = re.compile(r"UE_PIPELINE (SF_[A-Z0-9_]+) (\{.*\})\s*$")
RECORD = re.compile(r"\bUE_PIPELINE\b")   # any part of a record, also one cut off anywhere after the marker
READY = re.compile(r"\bUE_RUN READY\b")
BOOT_PAGE = re.compile(r"\bUE_RUN BOOT page\b")   # a page load: an engine run starts, with its own clock
READY_AT = re.compile(r"\bUE_PIPELINE_READY (-?[0-9]+(?:\.[0-9]+)?)")   # the ready signal on the records' clock
MAP_AT = re.compile(r"\bUE_PIPELINE_MAP (-?[0-9]+(?:\.[0-9]+)?)")   # a map change starts, on that clock
SOON_WINDOW = {"SF_WEBGPU_SM5": 10.0}   # --soon-window's default per shader format, where it was measured; others 0
AFTER_READY = {"after": "ready"}
REPLACED = "\ufffd"   # what a byte that is not UTF-8 decodes to: a line holding one is treated as unreadable


def ms(seconds):
    """Seconds on the engine's clock as integer milliseconds: it prints "t", UE_PIPELINE_READY and UE_PIPELINE_MAP to 1 ms,
    and the window's ends must compare exactly (8.100 + 10 is not 18.100 in binary). None for anything that is not a
    finite number of milliseconds: a value cut off or made up in a log (a JSON true, a number too large for a float)
    counts as no clock"""
    if isinstance(seconds, bool) or not isinstance(seconds, (int, float)):
        return None
    try:
        scaled = float(seconds) * 1000
    except OverflowError:
        return None
    return round(scaled) if math.isfinite(scaled) else None


def identity(line):
    """The RHI's key, per kind: a render and a compute pipeline may share a key value"""
    return ("compute" if "cs" in line else "render", line.get("key"))


def is_pipeline(line):
    """A pipeline line has the RHI's key and its shaders; a timing line ({"compiled": <key>, "ms": ...}) has neither"""
    return "key" in line and ("vs" in line or "cs" in line)


def is_timing(line):
    """The RHI's timing line for an async pipeline: {"compiled": <key>, "ms": ...}, and no pipeline fields"""
    return "compiled" in line and not any(name in line for name in ("key", "vs", "cs"))


def read_list(path):
    """The list's pipelines and, for each, whether it is in the after-ready part and whether it is in the start-up part only
    by the soon window ("soon":1, taken off the line). An unreadable line (a list cut off by an interrupted run of an older
    version of this tool, or bytes that are not UTF-8) is skipped with a warning instead of stopping the merge, so a
    damaged pipeline is never written back."""
    entries = []
    after = False
    if os.path.exists(path):
        with open(path, encoding="utf-8", errors="replace") as f:
            for number, text in enumerate(f, 1):
                text = text.strip()
                if text:
                    try:
                        if REPLACED in text:
                            raise ValueError("not UTF-8")
                        line = json.loads(text)
                    except ValueError:   # JSONDecodeError is a ValueError
                        print(f"warning: {path}:{number}: an unreadable line skipped", file=sys.stderr)
                        continue
                    if not isinstance(line, dict):
                        print(f"warning: {path}:{number}: not a pipeline line, skipped", file=sys.stderr)
                        continue
                    if line == AFTER_READY:
                        after = True
                    elif is_pipeline(line):
                        entries.append((line, after, line.pop("soon", None) == 1 and not after))
    return entries


def window_seconds(text):
    """--soon-window: seconds, 0 or more, that count as a finite number of milliseconds"""
    try:
        value = float(text)
    except ValueError:
        raise argparse.ArgumentTypeError(f"not a number of seconds: {text}")
    if ms(value) is None or value < 0:
        raise argparse.ArgumentTypeError(f"seconds must be 0 or more and count as a finite number of milliseconds, not {text}")
    return value


def open_log(path):
    if path.endswith(".gz"):
        return gzip.open(path, "rt", encoding="utf-8", errors="replace")
    return open(path, encoding="utf-8", errors="replace")


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("logs", nargs="+", help="console logs of -WebGPUPipelineRecord runs")
    parser.add_argument("--out", required=True, help="the project's Build/Wasm/PipelinePrewarm folder")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--replace", action="store_true", help="drop the existing lists instead of merging into them")
    modes.add_argument("--prune", action="store_true",
                       help="merge, then drop the pipelines none of the given logs recorded (keeps the list's order)")
    parser.add_argument("--no-split", action="store_true", help="one part: the game queues every pipeline at engine init")
    parser.add_argument("--soon-window", type=window_seconds, default=None,
                        help="seconds after a run's ready signal within which a pipeline whose use could not wait stays in "
                             "the start-up part; default 10 for SF_WEBGPU_SM5 and 0 (none) for other shader formats. A merge "
                             "never moves a pipeline out of the start-up part: a narrower window needs --prune or --replace")
    args = parser.parse_args(argv)

    # shader format -> list of (line, in the after-ready part by its run, in the start-up part only by the soon window)
    recorded = {}
    timing = 0
    unreadable = 0

    def window_for(shader_format):
        return args.soon_window if args.soon_window is not None else SOON_WINDOW.get(shader_format, 0.0)

    def new_run(load=0):
        # its records (shader format, line, logged after its ready line); whether it logged its first ready-signal and
        # map-change lines and their times on the records' clock (integer ms; None where the value is no clock); which
        # page load of its log it is (0: before the first)
        return {"records": [], "ready": False, "ready_seen": False, "ready_at": None, "map_seen": False,
                "map_at": None, "load": load}

    # shader format -> [the runs the window could have placed differently (a record of it after READY once the clock is
    # applied), the names of those that logged no UE_PIPELINE_READY]
    runs = {}

    def place(run, log):
        """Places one engine run's records against its own ready signal (a log can hold several page loads)"""
        after_ready = set()   # shader formats with a record after READY once the clock is applied
        for shader_format, line, after in run["records"]:
            # when the recorded use came (the pipeline's first, or a later one it was recorded again for) and whether it
            # could not wait: per run, not part of the pipeline
            used = line.pop("t", None)
            waits = line.pop("sync", None) == 1
            soon = False
            window = window_for(shader_format)
            used = ms(used)
            clocked = run["ready_at"] is not None and used is not None
            if after and clocked and used < run["ready_at"]:
                after = False   # made before the ready signal: the ready line reached the console first
            elif after and not args.no_split and window > 0 and waits and clocked \
                    and used <= run["ready_at"] + ms(window) \
                    and (not run["map_seen"] or (run["map_at"] is not None and used < run["map_at"])):
                # the window: a use that could not wait, at most the window after the ready signal (it is at or after
                # it here) and before the run's first map change after READY (one whose time is no clock closes it)
                after, soon = False, True
            if after or soon:
                after_ready.add(shader_format)
            recorded.setdefault(shader_format, []).append((line, after and not args.no_split, soon))
        if not args.no_split:
            for shader_format in sorted(after_ready):
                count = runs.setdefault(shader_format, [0, []])
                count[0] += 1
                if run["ready_at"] is None:
                    count[1].append(log + (f" (page load {run['load']})" if run["load"] else ""))

    for log in args.logs:
        run = new_run()
        with open_log(log) as f:
            for text in f:
                if BOOT_PAGE.search(text):
                    place(run, log)
                    run = new_run(run["load"] + 1)
                if READY.search(text):
                    run["ready"] = True
                ready_line = READY_AT.search(text)
                if ready_line and not run["ready_seen"]:   # the first one only, also where its value is no clock
                    run["ready_seen"], run["ready_at"] = True, ms(float(ready_line.group(1)))
                map_line = MAP_AT.search(text)
                if map_line and not run["map_seen"]:   # the first map change after READY, logged before or after its line
                    run["map_seen"], run["map_at"] = True, ms(float(map_line.group(1)))
                match = MARKER.search(text)
                if not match:
                    if RECORD.search(text):   # a record cut off after its marker: unreadable, not absent
                        print(f"warning: {log}: an unreadable UE_PIPELINE line skipped", file=sys.stderr)
                        unreadable += 1
                    continue
                try:
                    if REPLACED in match.group(2):
                        raise ValueError("not UTF-8")
                    line = json.loads(match.group(2))
                    if not isinstance(line, dict):
                        raise ValueError("not an object")
                except ValueError:   # JSONDecodeError is a ValueError
                    print(f"warning: {log}: an unreadable UE_PIPELINE line skipped", file=sys.stderr)
                    unreadable += 1
                    continue
                if not is_pipeline(line):
                    if is_timing(line):
                        timing += 1
                    else:   # a record missing its pipeline fields: it may be one of the list's pipelines
                        print(f"warning: {log}: an incomplete UE_PIPELINE record skipped", file=sys.stderr)
                        unreadable += 1
                    continue
                run["records"].append((match.group(1), line, run["ready"]))
        place(run, log)
    if not recorded:
        print("no UE_PIPELINE lines found: was the run made with -WebGPUPipelineRecord?", file=sys.stderr)
        return 1
    if args.prune and unreadable:
        # a pipeline whose line could not be read would look unrecorded and be pruned: change nothing instead
        print(f"--prune: {unreadable} unreadable UE_PIPELINE line(s) in the logs, so no list was changed; fix or drop "
              "those logs, or merge without --prune", file=sys.stderr)
        return 1

    os.makedirs(args.out, exist_ok=True)
    if args.prune and os.path.isdir(args.out):
        # pruning only applies to the tiers these logs recorded: another tier's list is left as it is, with a note
        for name in sorted(os.listdir(args.out)):
            match = re.fullmatch(r"PipelinePrewarm-(SF_[A-Z0-9_]+)\.jsonl", name)
            if match and match.group(1) not in recorded:
                print(f"{os.path.join(args.out, name)}: not pruned, the logs recorded no {match.group(1)} pipelines")
    for shader_format, lines in sorted(recorded.items()):
        path = os.path.join(args.out, f"PipelinePrewarm-{shader_format}.jsonl")
        existing = [] if args.replace else read_list(path)
        before = {identity(line) for line, _, _ in existing}
        merged = {}   # identity -> [line, after ready, in the start-up part only by the soon window], in first-seen order
        for line, after, soon in existing + lines:
            key = identity(line)
            if key not in merged:
                merged[key] = [line, after and not args.no_split, soon and not args.no_split]
                continue
            if "bb" in line:
                # the targets any record of it marked as the back buffer (the RHI records a pipeline again when a later use
                # draws to a back buffer its record did not mark). The union loses which targets were marked together; the
                # replay (WasmPipelinePrewarm.cpp PrewarmRender) prewarms every combination of the marked targets, so each
                # recorded combination is still prewarmed
                merged[key][0] = dict(merged[key][0], bb=merged[key][0].get("bb", 0) | line["bb"])
            if not after:
                entry = merged[key]
                if entry[1]:
                    entry[1], entry[2] = False, soon   # it moves to the start-up part, marked when only the window moved it
                elif not soon:
                    entry[2] = False   # a run made it before its ready line: a start-up pipeline like the others
        pruned = 0
        if args.prune:
            # the list's order stays, but only the pipelines these runs made are kept, each in the part these runs put it in
            seen = {}   # identity -> [made after ready in every run that made it, start-up only by the soon window]
            for line, after, soon in lines:
                key = identity(line)
                state = seen.setdefault(key, [True, True])
                state[0] = state[0] and after and not args.no_split
                state[1] = state[1] and (after or soon)
            pruned = sum(1 for key in merged if key not in seen)
            merged = {key: [entry[0], seen[key][0], not seen[key][0] and seen[key][1]] for key, entry in merged.items()
                      if key in seen}
        start_up = [line for line, after, soon in merged.values() if not after and not soon]
        by_window = [dict(line, soon=1) for line, after, soon in merged.values() if not after and soon]
        start_up += by_window
        after_ready = [line for line, after, _ in merged.values() if after]
        # written beside the list and swapped in once complete: an interrupted run (Ctrl+C, a full disk) leaves the old list
        # as it was, never a cut-off one
        temp = path + f".{os.getpid()}.tmp"
        try:
            with open(temp, "w", encoding="utf-8", newline="\n") as f:
                for line in start_up:
                    f.write(json.dumps(line, separators=(",", ":")) + "\n")
                if after_ready or by_window:
                    f.write(json.dumps(AFTER_READY, separators=(",", ":")) + "\n")
                    for line in after_ready:
                        f.write(json.dumps(line, separators=(",", ":")) + "\n")
            if os.path.exists(path):
                shutil.copymode(path, temp)   # the replaced list keeps its permissions
            os.replace(temp, path)
        finally:
            if os.path.exists(temp):
                os.remove(temp)
        render = sum(1 for line, _, _ in merged.values() if "cs" not in line)
        added = sum(1 for key in merged if key not in before)
        window = window_for(shader_format)
        print(f"{path}: {len(merged)} pipelines ({render} render, {len(merged) - render} compute; {len(start_up)} start-up, "
              f"{len(after_ready)} after ready), {added} new" + (f", {pruned} pruned" if args.prune else "")
              + (f"; {len(by_window)} start-up only by a soon window" + (f" (these logs': {window:g} s)" if window > 0 else "")
                 if not args.no_split and (window > 0 or by_window) else ""))
        total, unclocked = runs.get(shader_format, [0, []])
        if window > 0 and unclocked:
            print(f"note: {len(unclocked)} of {total} {shader_format} runs with pipelines after READY logged no "
                  f"UE_PIPELINE_READY (an engine from before it, or a run that ended at READY), so the soon window did not "
                  f"apply to them: {', '.join(unclocked)}")
    if timing:
        print(f"{timing} timing lines left out (not pipelines)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
