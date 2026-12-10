"""One native UE run (game, client, program or commandlet) to result.json v1.

Usage:
  python native_run.py run --exe <Binaries/Win64/<Target>.exe> --fixture <fixture> --out <dir> [--fixtures <project file>]
         [--rhi null|d3d12|d3d11|es31|es31-d3d12|vulkan|webgpu] [--map <map>] [--args "<more UE args>"] [--timeout <s>] [--res 1920x1080]
         [--windowed] [--mem-every 5] [--trace boot|frame|memory|<channels>] [--mcp-port <port>]
         [--expect-tier forward|mobile|deferred|desktop]
  python native_run.py fixtures [--fixtures <file>]
  python native_run.py upgrade <run dir> ...
  python native_run.py selftest [--out <dir>]          (fake_game.py through every path; no engine)
  python native_run.py run --exe <stage>/<Program>.js --fixture smoke --out <dir>   (an Wasm test program in Node; UE_NODE)

Ported from the large-game web port's Tools/native/native_run.py (2026-10-31), with the large-game web port's game fixtures and switches replaced by the
engine's generic fixtures (fixtures.json) and markers (markers.py). `run` starts the exe with the fixture's switches (frame log
and marker file in <out>), stamps every stdout line with the harness clock (seconds since launch) into <out>/console.log,
samples the process's memory (psutil, when installed), and stops the process (and only it) at the timeout, after a fatal
line that is not followed by an exit, after STALL_S without output (a dialog or a hang), or stop_after_ready seconds after
READY. It writes context.json and result.json v1 (result_v1.py); its last line is the brief.

RHIs: null (-nullrhi, the default: headless, no GPU gate), d3d12 (-d3d12 -sm6), d3d11, es31 (D3D11 at ES3.1, the mobile-tier
look reference), es31-d3d12 (D3D12 at ES3.1, whose screenshots are the mobile approved images, Windows/D3D12_ES3_1),
vulkan, webgpu (the web renderer on Dawn: -PlatformRHI=Wasm, needs the desktop-tier RHI in the build).
GPU RHIs render off-screen (-RenderOffscreen) unless --windowed, and need a free GPU.
The web RHI's tier line ("WebGPU tier: ...") lands in result.json "tier" (asked, ran, shader_platform, reason); with
--expect-tier the run fails when another tier ran (the tier switches go in --args: -WebGPUMobileDeferred, -WebGPUNoMobileDeferred,
-WebGPUSM5, -WebGPUNoSM5).
Exit code: the result's exit_code (0 ok, 1 error, 3 crash, 124 timeout, 126 hang); 2 on a setup error of this tool.
"""

from __future__ import annotations

import argparse
import csv
import datetime
import hashlib
import json
import os
import platform
import re
import socket
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import fixtures as F  # noqa: E402
import markers as M  # noqa: E402
import result_v1  # noqa: E402

RHIS = {"null": "-nullrhi", "d3d12": "-d3d12 -sm6", "d3d11": "-d3d11", "es31": "-d3d11 -FeatureLevelES31",
        "es31-d3d12": "-d3d12 -FeatureLevelES31",
        "vulkan": "-vulkan", "webgpu": "-PlatformRHI=Wasm"}
BASE_ARGS = "-stdout -FullStdOutLogOutput -unattended -nopause -nosplash -NoVerifyGC"
# Lines after which the process cannot get anywhere: it gets FATAL_GRACE_S to exit on its own, then it is stopped (the large-game web port
# once: after the ShaderCodeLibrary error the game sat on a message box despite -unattended until the 300 s timeout)
FATAL = re.compile(r"Failed to initialize ShaderCodeLibrary|appError called|Fatal error:|Assertion failed:")
FATAL_GRACE_S = 10
STALL_S = 120  # default: no output and no CPU progress for this long is a dialog or a hang (fixture key stall_s)
CPU_PROGRESS_S = 1.0  # CPU seconds of the process tree per 10 s sample that count as progress (psutil; else output only)
STATIONS = {}  # host name -> short label for result files; fill locally if wanted
HARNESS = "native_run v1 (engine run harness)"
# --trace: Unreal Insights into <out>/trace.utrace. A trace slows the run, so its times are for attribution only
TRACES = {"boot": "cpu,frame,bookmark,loadtime,assetloadtime,log", "frame": "default,gpu,frame,bookmark,task",
          "memory": "memory,memalloc,callstack,module,bookmark"}


def sha1(path: Path) -> str:
    digest = hashlib.sha1()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def _run(command: list[str]) -> str | None:
    try:
        done = subprocess.run(command, capture_output=True, text=True, timeout=20)
        return done.stdout.strip() if done.returncode == 0 else None
    except (OSError, subprocess.SubprocessError):
        return None


def git_state(root: Path) -> dict | None:
    head = _run(["git", "-C", str(root), "rev-parse", "HEAD"])
    if head is None:
        return None
    dirty = _run(["git", "-C", str(root), "status", "--porcelain", "--untracked-files=no"])
    return {"commit": head, "branch": _run(["git", "-C", str(root), "branch", "--show-current"]),
            "describe": _run(["git", "-C", str(root), "describe", "--tags", "--always"]),
            "dirty": None if dirty is None else bool(dirty)}  # None: git status failed (unknown, not clean)


def machine_info() -> dict:
    info = {"host": socket.gethostname(), "station": os.environ.get("UE_STATION") or STATIONS.get(socket.gethostname().upper()),
            "os": platform.platform(), "cpu": platform.processor() or None, "logical_cpus": os.cpu_count(),
            "ema_pool": os.environ.get("PROBE_POOL")}
    gpu = _run(["nvidia-smi", "--query-gpu=name,driver_version,memory.total", "--format=csv,noheader"])
    if gpu:
        name, driver, memory = (part.strip() for part in gpu.splitlines()[0].split(","))
        info["gpu"], info["gpu_driver"], info["gpu_memory"] = name, driver, memory
    return info


def config_of(exe: Path) -> str:
    """UE's binary names: <Target>.exe is Development, <Target>-Win64-<Config>.exe any other configuration."""
    match = re.search(r"-Win64-(\w+)\.exe$", exe.name)
    return match.group(1) if match else "Development"


def build_info(exe: Path) -> dict:
    tree = next((p for p in exe.parents if (p / ".git").exists()), None)
    return {"exe": str(exe), "config": config_of(exe), "exe_bytes": exe.stat().st_size, "exe_sha1": sha1(exe),
            "exe_mtime_utc": datetime.datetime.fromtimestamp(exe.stat().st_mtime, datetime.timezone.utc).isoformat(),
            "tree": str(tree) if tree else None, "git": git_state(tree) if tree else None}


def sample_memory(proc, out: Path, every: float, stop: threading.Event) -> None:
    """mem.jsonl: the process's private bytes and working set every `every` s (result_v1 reads process_peak_bytes)."""
    try:
        import psutil
        handle = psutil.Process(proc.pid)
    except Exception:
        return
    started = time.monotonic()
    with open(out / "mem.jsonl", "a", encoding="utf-8") as log:
        while not stop.wait(every):
            try:
                info = handle.memory_info()
            except Exception:
                break
            log.write(json.dumps({"t": round(time.monotonic() - started, 3), "process_bytes": getattr(info, "private", info.rss),
                                  "working_set": info.rss}) + "\n")
            log.flush()


def hidden_startup():
    """Children start without a window and with crash dialogs off (AGENTS.md rule 11): a crash is an exit code, not a box."""
    if os.name != "nt":
        return {}
    import ctypes
    ctypes.windll.kernel32.SetErrorMode(0x0001 | 0x0002)  # SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX (inherited)
    info = subprocess.STARTUPINFO()
    info.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    info.wShowWindow = 0  # SW_HIDE
    return {"startupinfo": info, "creationflags": subprocess.CREATE_NO_WINDOW}


def one_run(exe: Path, fixture_name: str, out: Path, rhi: str, extra: str, timeout: float, res: str, mem_every: float,
            data: dict, quiet: bool = False, map_name: str = "", trace: str = "", windowed: bool = False,
            mcp_port: int = 0, max_missing: int | None = None, allow_missing: str = "", expect_tier: str = "") -> dict:
    out.mkdir(parents=True, exist_ok=True)
    for name in ("console.log", "framelog.csv", "markers.txt", "mem.jsonl", "result.json", "process.result.json", "trace.utrace"):
        (out / name).unlink(missing_ok=True)
    machine, build = machine_info(), build_info(exe)  # slow (sha1, git): before the origin, not between it and the launch
    launch_epoch_ms = int(time.time() * 1000)  # the run's origin: markers' <ms> fields count from here (-UERunTimeOrigin)
    fixture = F.expand(data, fixture_name, str(out / "framelog.csv"), str(out / "markers.txt"), str(out / "process.result.json"),
                       time_origin_ms=launch_epoch_ms)
    timeout = timeout or fixture["timeout"]
    width, _, height = res.partition("x")
    window = ""
    if rhi != "null":
        window = f"-windowed -ResX={width} -ResY={height}" + ("" if windowed else " -RenderOffscreen")
    map_name = map_name or fixture.get("map", "")
    # Git Bash (MSYS) rewrites a leading-slash argument such as /Game/... into C:/Program Files/Git/Game/...: undo it
    mangled = re.match(r"^[A-Za-z]:/.*?(/(?:Game|Engine)/.*)$", map_name or "")
    if mangled:
        map_name = mangled.group(1)
    trace_args = f"-trace={TRACES.get(trace, trace)} -tracefile={out / 'trace.utrace'}" if trace else ""
    mcp = f"-ModelContextProtocolPort={mcp_port}" if mcp_port else ""
    # UE takes a map only as the first token
    ue_args = " ".join(filter(None, [map_name, fixture["args"], RHIS[rhi], BASE_ARGS, window, trace_args, mcp, extra]))
    context = {"fixture": fixture_name, "profile": None, "net": None, "cpus": None, "headed": rhi != "null",
               "machine": machine, "build": build, "exe": str(exe), "rhi": rhi, "ue_args": ue_args,
               "fixtures_file": data.get("project_file"),
               "expect": {**(fixture.get("expect") or {}),
                          **({"max_missing": max_missing} if max_missing is not None else {}),
                          **({"allow_missing": allow_missing} if allow_missing else {}),
                          **({"tier": M.tier_name(expect_tier)} if expect_tier else {})},
               "harness": HARNESS, "started_utc": datetime.datetime.now(datetime.timezone.utc).isoformat()}
    (out / "context.json").write_text(json.dumps(context, indent=1), encoding="utf-8")
    started, launched = time.monotonic(), time.time()
    state = {"exit": None, "abort": None, "webgpu_errors": 0}
    stop_after_ready = float(fixture.get("stop_after_ready") or 0)
    stall_s = float(fixture.get("stall_s") or STALL_S)
    with open(out / "console.log", "w", encoding="utf-8") as console:
        console.write(f"[{0:9.3f}] [native] launch {exe} {ue_args}\n")
        # fake_game.py: the self-test; <Program>.js: an Wasm test program built with bNodeSmoke, run in Node (UE_NODE names
        # node.exe, e.g. the emsdk's)
        program = ([sys.executable, str(exe)] if exe.suffix == ".py" else
                   [os.environ.get("UE_NODE") or "node", str(exe)] if exe.suffix in (".js", ".mjs") else [str(exe)])
        try:
            proc = subprocess.Popen([*program, *ue_args.split()], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                    cwd=str(exe.parent), **hidden_startup())
        except OSError as error:
            print(f"native_run: cannot start {program[0]}: {error}", file=sys.stderr)
            raise SystemExit(M.EXIT_SETUP)
        stop = threading.Event()
        sampler = threading.Thread(target=sample_memory, args=(proc, out, mem_every or 5, stop), daemon=True)
        sampler.start()
        watch = {"last": time.monotonic(), "fatal": None, "fatal_at": None, "why": None, "kind": None, "stop_at": None}
        try:
            import psutil
            tree = psutil.Process(proc.pid)
        except Exception:
            tree = None
        cpu = {"total": 0.0, "at": time.monotonic()}

        def cpu_progress(now: float) -> None:
            """A quiet process that still burns CPU (a long soak, a shader compile) is not stalled."""
            if tree is None or now - cpu["at"] < 10:
                return
            try:
                total = sum(sum(p.cpu_times()[:2]) for p in [tree, *tree.children(recursive=True)])
            except Exception:
                return
            if total - cpu["total"] >= CPU_PROGRESS_S:
                watch["last"] = max(watch["last"], now)
            cpu.update(total=total, at=now)

        def watchdog():  # this process only
            while proc.poll() is None:
                now = time.monotonic()
                cpu_progress(now)
                if watch["stop_at"] and now >= watch["stop_at"]:
                    watch["why"], watch["kind"] = f"stopped {stop_after_ready:g} s after READY", "stopped"
                elif now - started >= timeout:
                    watch["why"], watch["kind"] = "timeout", "timeout"
                elif watch["fatal_at"] and now - watch["fatal_at"] >= FATAL_GRACE_S:
                    watch["why"], watch["kind"] = f"fatal line, no exit {FATAL_GRACE_S} s later: {watch['fatal']}", "fatal"
                elif now - watch["last"] >= stall_s:
                    watch["why"], watch["kind"] = f"stalled: no output and no CPU progress for {stall_s:g} s", "stalled"
                if watch["why"]:
                    proc.kill()
                    return
                time.sleep(0.5)

        timer = threading.Thread(target=watchdog, daemon=True)
        timer.start()
        try:
            for raw in iter(proc.stdout.readline, b""):
                line = raw.decode("utf-8", errors="replace").rstrip("\r\n")
                console.write(f"[{time.monotonic() - started:9.3f}] {line}\n")
                watch["last"] = time.monotonic()
                if watch["fatal_at"] is None and FATAL.search(line):
                    watch["fatal"], watch["fatal_at"] = line[-200:].strip(), time.monotonic()
                hit = M.classify(line)
                if hit:
                    kind, rest, _ = hit
                    if kind == "READY" and stop_after_ready and watch["stop_at"] is None:
                        watch["stop_at"] = time.monotonic() + stop_after_ready
                    elif kind == "DONE":
                        code = rest.split()[0] if rest.split() else "1"
                        state["exit"] = int(code) if re.fullmatch(r"-?\d+", code) else 1
                if "HARNESS ABORT" in line:
                    state["abort"] = line.split("HARNESS ABORT", 1)[1].strip()
                elif "WEBGPU ERROR" in line:
                    state["webgpu_errors"] += 1
                if not quiet and re.search(r"UE_RUN (READY|DONE|ERROR)|HARNESS (EXIT|ABORT)|WEB(SMOKE|GPUHELLO) (PASS|FAIL)", line):
                    print(f"[{time.monotonic() - started:7.1f}] {line[-160:]}", flush=True)
            code = proc.wait()
        finally:
            stop.set()
            if proc.poll() is None:
                proc.kill()
                proc.wait()
        if watch["why"]:
            console.write(f"[{time.monotonic() - started:9.3f}] [native] killed: {watch['why']}\n")
        console.write(f"[{time.monotonic() - started:9.3f}] [native] process exit {proc.returncode}\n")
    kind = watch["kind"]
    raw = {"exit": state["exit"], "abort": state["abort"], "timed_out": kind == "timeout", "stopped": kind == "stopped",
           "stalled": watch["why"] if kind == "stalled" else None, "process_exit": code,
           "webgpu_errors": state["webgpu_errors"], "timings": {"wall_s": round(time.monotonic() - started, 3)}}
    if kind == "fatal":
        raw["abort"] = raw["abort"] or f"stopped by the harness: {watch['why']}"
    elif state["exit"] is None and code not in (0, None) and kind is None:
        raw["abort"] = raw["abort"] or f"process exit {code} (0x{code & 0xFFFFFFFF:08X})"
    elif state["exit"] is None and code == 0 and kind is None:
        raw["exit"] = 0  # a clean process exit without UE_RUN DONE: the process's own code stands (a warning, not a failure)
        raw["no_done_marker"] = True
    # The minidump UE writes for a crash (Saved/Crashes/<dir>/UEMinidump.dmp under the exe's project), newest after launch
    saved = next((p / "Saved" / "Crashes" for p in exe.parents if (p / "Saved").is_dir()), None)
    dumps = [d for d in saved.rglob("*.dmp") if d.stat().st_mtime >= launched] if saved and saved.is_dir() else []
    if dumps:
        raw["minidump"] = str(max(dumps, key=lambda d: d.stat().st_mtime))
    result = result_v1.build(out, raw=raw, context=context, fixture=fixture_name)
    if raw.get("no_done_marker"):
        result["warnings"].append("the process exited 0 without UE_RUN DONE (a build without the run markers?)")
    if trace and (out / "trace.utrace").is_file():
        result["trace"] = {"file": "trace.utrace", "bytes": (out / "trace.utrace").stat().st_size}
    (out / "result.json").write_text(json.dumps(result, indent=1), encoding="utf-8")
    if not quiet:
        print(f"native_run {out.name}: {result_v1.brief(result)}", flush=True)
    return result


def cmd_run(args) -> int:
    exe = Path(args.exe).resolve()
    if not exe.is_file():
        print(f"native_run: no {exe}", file=sys.stderr)
        return M.EXIT_SETUP
    data = F.load(args.fixtures)
    if args.fixture not in data["fixtures"]:
        print(f"native_run: no fixture {args.fixture} (have: {', '.join(F.names(data))})", file=sys.stderr)
        return M.EXIT_SETUP
    result = one_run(exe, args.fixture, Path(args.out).resolve(), args.rhi, args.args, args.timeout, args.res, args.mem_every,
                     data, map_name=args.map, trace=args.trace, windowed=args.windowed, mcp_port=args.mcp_port,
                     max_missing=args.fail_on_missing_content, allow_missing=args.allow_missing, expect_tier=args.expect_tier)
    return int(result.get("exit_code") or 0)


def cmd_fixtures(args) -> int:
    code = F.main((["--fixtures", args.fixtures] if args.fixtures else []) + ["--native"])
    print("RHIs: " + ", ".join(f"{k} ({v})" for k, v in RHIS.items()))
    return code


def cmd_upgrade(args) -> int:
    for run in args.runs:
        result = result_v1.build(Path(run))
        (Path(run) / "result.json").write_text(json.dumps(result, indent=1), encoding="utf-8")
        print(f"{run}: {result_v1.brief(result)}")
    return 0


SELFTEST = [  # name, fake_game switches, fixture, expected (pass, exit_code), a reason it must give
    ("boot", "", "boot", (True, 0), None),
    ("legacy", "-FakeLegacy", "boot", (True, 0), None),
    ("stopped", "-FakeNoExit", "boot", (True, 0), None),
    ("smoke", "-FakeSmoke", "smoke", (True, 0), None),
    ("crash", "-FakeCrash", "boot", (False, 3), "abort"),
    ("done1", "-FakeDone=1", "boot", (False, 1), "UE_RUN DONE 1"),
    ("stub", "-FakeStub", "boot", (False, 1), "stub hits"),
    ("fatal", "-FakeDialog", "boot", (False, 3), "abort"),
    # A quiet process with no CPU is a hang (126); a quiet one that burns CPU is not, and runs to its timeout
    ("hang", "-FakeHang", "boot", (False, 126), "stalled"),
    ("busy", "-FakeBusy", "boot", (False, 124), "timed out"),
    # The web RHI's tier line: recorded always, a failure only with --expect-tier (and then also when the line is missing)
    ("tier-ok", "-FakeTier=deferred", "boot", (True, 0), None),
    ("tier-bad", "-FakeTier=forward", "boot", (False, 1), "the run expects deferred"),
    ("tier-free", "-FakeTier=forward", "boot", (True, 0), None),
    ("tier-none", "", "boot", (False, 1), "no WebGPU tier line"),
    ("tier-alias", "-FakeTier=forward", "boot", (True, 0), None),
]
SELFTEST_LIMITS = {"hang": {"stall_s": 12, "timeout": 40}, "busy": {"stall_s": 12, "timeout": 30}}
SELFTEST_EXPECT_TIER = {"tier-ok": "deferred", "tier-bad": "deferred", "tier-none": "deferred", "tier-alias": "mobile"}


def cmd_selftest(args) -> int:
    out = Path(args.out) if args.out else Path(tempfile.mkdtemp(prefix="ue59-native-selftest-"))
    data = F.load(None)
    exe = HERE / "fake_game.py"
    failed = 0
    lines = []
    global FATAL_GRACE_S
    FATAL_GRACE_S = 2
    for name, switches, fixture, want, reason in SELFTEST:
        limits = SELFTEST_LIMITS.get(name, {})
        case = json.loads(json.dumps(data))
        case["fixtures"][fixture].update({k: v for k, v in limits.items() if k == "stall_s"})
        result = one_run(exe, fixture, out / name, "null", switches, limits.get("timeout", 60), "1280x720", 1, case, quiet=True,
                         expect_tier=SELFTEST_EXPECT_TIER.get(name, ""))
        bad = []
        printed = switches.split("=", 1)[1] if switches.startswith("-FakeTier=") else None
        if name.startswith("tier") and (result.get("tier") or {}).get("ran") != printed:
            bad.append(f"tier {result.get('tier')} (printed {printed})")
        if result["pass"] is not want[0] or result["exit_code"] != want[1]:
            bad.append(f"pass {result['pass']} exit_code {result['exit_code']} (want {want}); reasons {result['reasons']}")
        if reason and not any(reason in r for r in result["reasons"]):
            bad.append(f"no reason with {reason!r}: {result['reasons']}")
        if want[0] and fixture == "boot" and not (result.get("frames_v1") or {}).get("count") and name != "stopped":
            bad.append("no frames from the frame log")
        failed += bool(bad)
        lines.append(f"{name:8} {'PASS' if not bad else 'FAIL ' + '; '.join(bad)} | {result_v1.brief(result)[:160]}")
        print(lines[-1], flush=True)
    (out / "selftest.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"native harness selftest: {'PASS' if not failed else f'{failed} FAILED'} ({out})")
    return 1 if failed else 0


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="command", required=True)
    p = sub.add_parser("run")
    p.add_argument("--exe", required=True)
    p.add_argument("--out", required=True)
    p.add_argument("--fixture", required=True, help="boot, idle, perf, soak, smoke, or one from --fixtures")
    p.add_argument("--fixtures", default=None, help="the project's fixtures.json (same shape as the engine's; wins by key)")
    p.add_argument("--rhi", choices=list(RHIS), default="null")
    p.add_argument("--args", default="", help="UE arguments after the fixture's")
    p.add_argument("--timeout", type=float, default=0)
    p.add_argument("--res", default="1920x1080")
    p.add_argument("--windowed", action="store_true", help="GPU RHIs: a visible window (default -RenderOffscreen)")
    p.add_argument("--mem-every", type=float, default=5)
    p.add_argument("--mcp-port", type=int, default=0, help="pass -ModelContextProtocolPort=<port> (the editor's own port)")
    p.add_argument("--trace", default="", help="Unreal Insights: boot, frame, memory or a channel list (<out>/trace.utrace)")
    p.add_argument("--fail-on-missing-content", type=int, nargs="?", const=0, default=None, metavar="N")
    p.add_argument("--allow-missing", default="", metavar="REGEX")
    p.add_argument("--map", default="", help="a map to open (the first UE token)")
    p.add_argument("--expect-tier", default="", choices=["", "forward", "mobile", "deferred", "desktop"],
                   help="fail the run unless the web RHI's tier line names this tier (mobile is forward); off by default")
    table = sub.add_parser("fixtures")
    table.add_argument("--fixtures", default=None)
    upgrade = sub.add_parser("upgrade")
    upgrade.add_argument("runs", nargs="+")
    test = sub.add_parser("selftest")
    test.add_argument("--out", default="")
    args = parser.parse_args(argv)
    return {"run": cmd_run, "fixtures": cmd_fixtures, "upgrade": cmd_upgrade, "selftest": cmd_selftest}[args.command](args)


if __name__ == "__main__":
    sys.exit(main())
