"""The UE run marker contract: one parser for native runs, web runs and every tool that reads them.

Console lines (anywhere in a line, so a UE log prefix such as `[2026.11.01-01.02.03:456][ 12]LogRun: Display: ` or the
harness's own `[   12.345] log: ` stamp may precede them):

  UE_RUN BOOT <phase> <ms>    phases: page, wasm_compiled, runtime_ready (page, web only), engine_preinit, engine_init,
                              map_loaded, first_frame, ready; more phases are kept by name
  UE_RUN READY [<ms>]         the process is ready for its work (interactive, a commandlet's work started)
  UE_RUN DONE <code>          the run is over; <code> is the exit code (taxonomy below)
  UE_RUN CONFIG <json>        effective build and switches, one JSON object on one line (the last one wins)
  UE_RUN ERROR <json|text>    a run-ending or run-failing error the process knows about
  UE_RUN <WORD> [fields]      any other upper-case word: a project event (kept in order in result.json `events`)

Every marker may end with ` t=<ms>`: the process's own clock, ms since the run's origin (navigation start on the web,
process start natively). Without it the harness's line stamp is used.

Older spellings kept for one release, mapped onto the names above:
  UE_BOOT -> BOOT;  HARNESS READY, LOADING_READY -> READY;  HARNESS EXIT -> DONE;  LOADTIME <name> <ms> (the page's load
  marks) -> BOOT page / runtime_ready when no BOOT line names them.
Page-side lines the harness also counts: `HARNESS ABORT <text>`, `HARNESS SHOT <name>`, `WEBGPU ERROR <text>`,
`WEBSMOKE PASS|FAIL`, `WEBGPUHELLO PASS|FAIL`, `RUNTIMETEST PASS|FAIL`
(the Wasm test programs).

Exit codes (2.10): 0 ok, 1 error, 3 fatal or crash, 124 timeout, 125 no progress (dead), 126 hang, 130 killed.
The harness tools add 2 for a setup error of their own (no stage, bad arguments), which never comes from a run.
"""

from __future__ import annotations

import json
import re

EXIT_OK, EXIT_ERROR, EXIT_SETUP, EXIT_CRASH = 0, 1, 2, 3
EXIT_TIMEOUT, EXIT_DEAD, EXIT_HANG, EXIT_KILLED = 124, 125, 126, 130
EXIT_NAMES = {0: "ok", 1: "error", 2: "harness setup error", 3: "fatal or crash", 124: "timeout", 125: "no progress",
              126: "hang", 130: "killed"}

BOOT_PHASES = ("page", "wasm_compiled", "runtime_ready", "engine_preinit", "engine_init", "map_load_start", "map_loaded",
               "first_frame", "ready")
CONSOLE_TIME = re.compile(r"^\[\s*([\d.]+)\]")
T_FIELD = re.compile(r"\st=(-?[\d.]+)\s*$")
LOADTIME = re.compile(r"LOADTIME (\w+) (\d+)")

# Canonical lines: UE_RUN <KIND> <rest>
_UE_RUN = re.compile(r"\bUE_RUN ([A-Z][A-Z0-9_]*)\b ?(.*)$")
# Legacy spellings: (regex, canonical kind or None for "the captured word is the kind")
_LEGACY = [  # (regex, canonical kind, the spelling result.json's warning names)
    (re.compile(r"\b(UE_BOOT) ?(.*)$"), "BOOT", None),
    (re.compile(r"\b(HARNESS READY) ?(.*)$"), "READY", None),
    (re.compile(r"\b(LOADING_READY)\b ?(.*)$"), "READY", None),
    (re.compile(r"\b(HARNESS EXIT) ?(.*)$"), "DONE", None),
]
# Page and RHI lines that are not markers of the process but decide a run
PAGE_LINE = re.compile(r"(HARNESS (?:SHOT|ABORT|MEM)|WEBGPU ERROR|(?:WEBSMOKE|WEBGPUHELLO|RUNTIMETEST) (?:PASS|FAIL))\b ?(.*)$")
# What run_page.py and native_run.py watch live (the run ends on DONE; READY starts --stop-after-ready timers)
LIVE = re.compile(r"(UE_RUN (?:READY|DONE|ERROR|BOOT)|HARNESS (?:READY|SHOT|EXIT|ABORT)|LOADING_READY"
                  r"|WEBGPU ERROR|(?:WEBSMOKE|WEBGPUHELLO|RUNTIMETEST) (?:PASS|FAIL))\b ?(.*)")
# The web RHI's renderer tier, printed once at start (LogWebGPU, Display), in the browser and natively on Dawn:
# "WebGPU tier: <forward|deferred|desktop> (shader platform <name>; asked <forward|deferred|desktop|project default>; <why>)"
TIER_LINE = re.compile(r"WebGPU tier: (\w+) \(shader platform (\w+); asked ([^;]+); (.*)\)\s*$", re.M)
TIERS = ("forward", "deferred", "desktop")
TIER_ALIASES = {"mobile": "forward"}  # the forward tier's older name (page links, menu choices, fixtures)


def split_t(rest: str) -> tuple[str, float | None]:
    """Strip a trailing ` t=<ms>` field; return (rest, ms or None)."""
    found = T_FIELD.search(" " + rest)
    if not found:
        return rest.strip(), None
    return rest[: len(rest) - len(found.group(0)) + 1].strip(), float(found.group(1))


def classify(line: str) -> tuple[str, str, str] | None:
    """(kind, rest, spelling) for a marker line, else None. spelling is 'ue_run' or the legacy name that matched."""
    found = _UE_RUN.search(line)
    if found:
        return found.group(1), found.group(2), "ue_run"
    for pattern, kind, _ in _LEGACY:
        found = pattern.search(line)
        if found:
            return kind, found.group(2), found.group(1)  # the spelling is the legacy name itself
    return None


def _number(text: str) -> float | None:
    try:
        return float(text)
    except (TypeError, ValueError):
        return None


def parse(text: str, offset: float | None) -> list[dict]:
    """Every marker in order: {kind, fields, t, spelling}. t is seconds since the run's origin: the marker's t= field, else
    the BOOT/READY <ms> field, else the harness line stamp minus `offset` (None when neither is known)."""
    out = []
    for line in text.splitlines():
        hit = classify(line)
        if hit is None:
            continue
        kind, rest, spelling = hit
        rest, game_ms = split_t(rest)
        fields: list = rest.split() if rest else []
        when = None
        if kind == "BOOT":
            if len(fields) < 2 or _number(fields[1]) is None:
                continue  # malformed: the line stays in console.log, it is not counted
            fields = [fields[0], float(fields[1])]
            when = fields[1] / 1000
        elif kind == "READY":
            ms = _number(fields[0]) if fields else None
            fields = [ms] if ms is not None else []
            when = ms / 1000 if ms is not None else None
        elif kind == "DONE":
            code = _number(fields[0]) if fields else None
            fields = [int(code) if code is not None else 1]
        elif kind in ("CONFIG", "ERROR"):
            try:
                fields = [json.loads(rest)] if rest.startswith(("{", "[")) else [rest]
            except json.JSONDecodeError:
                fields = [{"unparsed": rest[:2000]}]
        if game_ms is not None:
            when = game_ms / 1000
        if when is None:
            stamp = CONSOLE_TIME.match(line)
            if stamp and offset is not None:
                when = float(stamp.group(1)) - offset
        out.append({"kind": kind, "fields": fields, "t": None if when is None else round(when, 3), "spelling": spelling})
    return out


def console_origin(console: str) -> float | None:
    """The harness clock (s) at the run's origin: the page's `BOOT page` mark (or the older LOADTIME page) on the web;
    native consoles start with a `[native]` launch line stamped 0."""
    for line in console.splitlines():
        stamp = CONSOLE_TIME.match(line)
        if not stamp:
            continue
        found = LOADTIME.search(line)
        if found and found.group(1) == "page":
            return float(stamp.group(1)) - int(found.group(2)) / 1000
        hit = classify(line)
        if hit and hit[0] == "BOOT":
            rest, _ = split_t(hit[1])
            parts = rest.split()
            if len(parts) >= 2 and parts[0] == "page" and _number(parts[1]) is not None:
                return float(stamp.group(1)) - float(parts[1]) / 1000
    return 0.0 if "[native]" in console[:4000] else None


def milestones(found: list[dict], console: str) -> dict:
    """markers_s for result.json: boot phases (s), ready, done, the page's LOADTIME marks, and every event's first time."""
    loadtime = {name: int(ms) for name, ms in LOADTIME.findall(console)}
    ready = next((m["t"] for m in found if m["kind"] == "READY"), None)
    boot: dict = {}
    # A run can load several maps (an entry map, then the real one): each phase is its last mark before READY
    for m in found:
        if m["kind"] != "BOOT":
            continue
        phase = m["fields"][0]
        if phase not in boot or ready is None or (m["t"] is not None and m["t"] <= ready):
            boot[phase] = m["t"]
    for name, page_name in (("page", "page"), ("runtime_ready", "runtime")):  # the page's LOADTIME marks stand in
        if boot.get(name) is None and page_name in loadtime:
            boot[name] = loadtime[page_name] / 1000
    if ready is None and boot.get("ready") is not None:
        ready = boot["ready"]
    done = next((m for m in found if m["kind"] == "DONE"), None)
    events: dict = {}
    for m in found:
        if m["kind"] not in ("BOOT", "READY", "DONE", "CONFIG", "ERROR"):
            events.setdefault(m["kind"].lower(), m["t"])
    return {"boot": {phase: boot.get(phase) for phase in BOOT_PHASES} | {k: v for k, v in boot.items() if k not in BOOT_PHASES},
            "ready": ready, "interactive": ready,  # interactive: an older name for READY, kept for its readers
            "done": done["t"] if done else None, "done_code": done["fields"][0] if done else None,
            "first_event_s": events, "loadtime_ms": loadtime}


def last_config(found: list[dict]) -> dict | None:
    configs = [m["fields"][0] for m in found if m["kind"] == "CONFIG" and m["fields"]]
    if not configs:
        return None
    return configs[-1] if isinstance(configs[-1], dict) else {"unparsed": str(configs[-1])[:2000]}


def errors(found: list[dict]) -> list:
    return [m["fields"][0] if m["fields"] else None for m in found if m["kind"] == "ERROR"]


PAGE_FRAME_CAP = re.compile(r"-ini:Engine:\[ConsoleVariables\]:t\.MaxFPS=\d+", re.I)  # the web page's own frame cap


def ignored_ini(error) -> bool:
    """True for the build's `UE_RUN ERROR {"kind": "ignored_switch", "switch": "-ini:"}` (error: the marker's field, parsed
    JSON or its text): a dict whose kind is ignored_switch and whose switch is -ini:, ignoring case."""
    if isinstance(error, str):
        try:
            error = json.loads(error)
        except ValueError:
            return False
    return isinstance(error, dict) and error.get("kind") == "ignored_switch" and str(error.get("switch", "")).lower() == "-ini:"


def page_frame_cap_only(command_line) -> bool:
    """True when every -ini: on the build's own command line (its UE_RUN CONFIG command_line, printed right after the
    ignored_switch marker) is the web page's frame cap, -ini:Engine:[ConsoleVariables]:t.MaxFPS=<display rate>, which the
    page adds to every start. Then an ignored_switch -ini: is about that cap only: a note, not a failure. Any other -ini:,
    from the run's arguments or a page or project setting, keeps it an error; so does an unknown command line."""
    if not isinstance(command_line, str):
        return False
    # quotes do not hide a token: "-ini:..." counts as -ini:..., and a quoted value is never the bare cap
    tokens = [t for t in command_line.split() if t.lstrip('"').lower().startswith("-ini:")]
    return bool(tokens) and all(PAGE_FRAME_CAP.fullmatch(t) for t in tokens)


def is_engine_config(marker: dict) -> bool:
    """The engine's UE_RUN CONFIG (ConfigProvenance: build, command line, frame cvars), not one the web page prints."""
    return (marker["kind"] == "CONFIG" and bool(marker["fields"]) and isinstance(marker["fields"][0], dict)
            and "build" in marker["fields"][0])


def excused_errors(found: list[dict], page_args) -> list[bool]:
    """One flag per ERROR marker, in order: True for an ignored -ini: that only the web page's frame cap explains. That
    boot's own command line (the engine's UE_RUN CONFIG right after it, before any new page load) has the cap as its
    only -ini: (page_frame_cap_only), and
    the run's own arguments, page_args (what the harness put in the page's ?args=, "" for none; None for a run without
    the web page, e.g. a native run), hold no -ini:, so the cap is the page's and not the run's. run_page's live check and
    result.json both decide through here."""
    flags = []
    for at, m in enumerate(found):
        if m["kind"] != "ERROR":
            continue
        excused = False
        if isinstance(page_args, str) and "-ini:" not in page_args.lower() and m["fields"] and ignored_ini(m["fields"][0]):
            # the engine's own CONFIG (it has "build"; the page prints others) right after the marker; a new page load
            # (BOOT page) first means that boot printed none: not excused
            config = next((n for n in found[at + 1:] if is_engine_config(n) or (n["kind"] == "BOOT" and n["fields"][:1] == ["page"])),
                          None)
            if config is not None and config["kind"] == "CONFIG":
                excused = page_frame_cap_only(config["fields"][0].get("command_line"))
        flags.append(excused)
    return flags


def stub_hits(found: list[dict]) -> dict[str, int]:
    stubs: dict[str, int] = {}
    for m in found:
        if m["kind"] == "STUB":
            name = m["fields"][0] if m["fields"] else "?"
            stubs[name] = stubs.get(name, 0) + 1
    return stubs


def tier(console: str) -> dict | None:
    """The renderer tier the run started on, from the web RHI's tier line: {asked, ran, shader_platform, reason}, or None
    when the run printed none (a native RHI other than WebGPU, a build without the line). The last line wins (a page that
    reloaded starts again)."""
    found = TIER_LINE.findall(console)
    if not found:
        return None
    ran, platform, asked, reason = found[-1]
    return {"asked": asked.strip(), "ran": ran, "shader_platform": platform, "reason": reason.strip()}


def tier_name(name: str | None) -> str | None:
    """A tier as the RHI names it (mobile is the forward tier)."""
    return TIER_ALIASES.get(name, name) if name else None


def selftest() -> int:
    text = "\n".join([
        "[    0.100] log: LOADTIME page 40",
        "[    0.500] log: UE_RUN BOOT wasm_compiled 480",
        "[    1.000] log: LogRun: Display: UE_BOOT engine_init 900 t=905",
        '[    1.100] log: UE_RUN CONFIG {"build_config": "Development", "map": "/Game/Web/Web_Empty"}',
        "[    2.000] log: UE_RUN READY 1950",
        "[    2.500] log: UE_RUN STUB FFoo::Bar",
        "[    2.600] log: UE_RUN STUB FFoo::Bar",
        "[    3.000] log: UE_RUN DONE 0",
        "[    3.100] log: HARNESS EXIT 0",
    ])
    origin = console_origin(text)
    found = parse(text, origin)
    marks = milestones(found, text)
    checks = [
        (abs(origin - 0.06) < 1e-6, f"origin {origin}"),
        (marks["boot"]["wasm_compiled"] == 0.48, f"wasm_compiled {marks['boot']['wasm_compiled']}"),
        (marks["boot"]["engine_init"] == 0.905, f"engine_init (t= wins) {marks['boot']['engine_init']}"),
        (marks["boot"]["page"] == 0.04, f"page from LOADTIME {marks['boot']['page']}"),
        (marks["ready"] == 1.95, f"ready {marks['ready']}"),
        (marks["done_code"] == 0, f"done {marks['done_code']}"),
        (last_config(found)["map"] == "/Game/Web/Web_Empty", "config"),
        (stub_hits(found) == {"FFoo::Bar": 2}, f"stubs {stub_hits(found)}"),
        (sum(1 for m in found if m["kind"] == "DONE") == 2, "DONE and HARNESS EXIT both parsed"),
    ]
    lines = ("[    1.200] log: LogWebGPU: Display: WebGPU tier: forward (shader platform SP_WEBGPU_ES3_1; asked deferred; "
             "device fallback: no maxColorAttachments (4))\n"
             "[    9.000] log: LogWebGPU: Display: WebGPU tier: deferred (shader platform SP_WEBGPU_ES3_1_DEFERRED; asked "
             "project default; project setting)\n")
    got = tier(lines)
    first = tier(lines.splitlines()[0])
    checks += [
        (tier(text) is None, "no tier line: None"),
        (got == {"asked": "project default", "ran": "deferred", "shader_platform": "SP_WEBGPU_ES3_1_DEFERRED",
                 "reason": "project setting"}, f"the last tier line wins {got}"),
        (first["reason"] == "device fallback: no maxColorAttachments (4)" and first["asked"] == "deferred",
         f"a reason with parentheses {first}"),
        (tier_name("mobile") == "forward" and tier_name("deferred") == "deferred", "mobile is the forward tier"),
    ]
    bad = [why for ok, why in checks if not ok]
    print("markers selftest: " + ("PASS" if not bad else "FAIL " + "; ".join(bad)))
    return 1 if bad else 0


if __name__ == "__main__":
    raise SystemExit(selftest())
