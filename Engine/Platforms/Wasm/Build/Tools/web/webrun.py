"""One browser measurement of a staged Wasm build, the same on a desktop and in the cloud (the engine's run harness).

Usage:
  python webrun.py run --stage <staged Wasm dir> --fixture <fixture> --out <dir> [--fixtures <project fixtures.json>]
         [--profile cold|warm|pair] [--net none|300mbit|50mbit|10mbit|<Mbit>/<ms>] [--cpus N] [--headless] [--trace]
         [--args "<more UE args>"] [--query "<page query>"] [--timeout <s>] [--pull <opfs path> <dest>]
         [--insights [--trace-server <ip>:<port>]] [--expect-tier forward|mobile|deferred|desktop] ...
  python webrun.py run --url http://127.0.0.1:8800/index.html --fixture <fixture> --out <dir> ...
         (a page served elsewhere: no byte log, so no bytes in result.json)
  python webrun.py stage-program --program <Program> --out <dir> [--binaries <dir>]
         (a Wasm test program, WasmSmoke, WasmRuntimeTest or WebGPUHello, with a page: then `run --stage <dir> --fixture smoke`)
  python webrun.py stamp --stage <dir> --tree <tree> --config Shipping|Development|Test
  python webrun.py verify --stage <dir>          (the stage, or an uploaded copy, against its stamp's hashes)
  python webrun.py upgrade <run dir> ...         (rebuild result.json v1 in place)
  python webrun.py fixtures [--fixtures <file>]  (the fixture table)

Fixtures are the engine's generic ones (Engine/Extras/AgentTools/run/fixtures.json: boot, idle, perf, soak, page,
smoke) and the project's own from --fixtures. `run` serves the stage (serve.py, with --net shaping and a byte log), drives
Chrome (run_page.py), reads the frame log and the marker file back from OPFS (the project's Saved folder is OPFS's root
with lower-case names), and writes result.json v1 (result_v1.py; markers.py) into each load's folder: <out> for cold or
warm, <out>/cold and <out>/warm for a pair. Its last line per load is the brief.

- Frame and pacing numbers need headed Chrome (a headless page runs requestAnimationFrame at about 15 Hz; a cloud host's headless
  Chrome without the Vulkan switches is SwiftShader), so every fixture runs headed (off-screen) unless --headless.
- --cpus N runs Chrome on N of this process's CPUs and reports navigator.hardwareConcurrency N: the laptop proxy.
- --net shapes on the server (serve.py), so the service worker's fetches are shaped too.
- --trace writes a DevTools trace (trace.json); it slows the run a lot, so its times are not numbers.
- --profile warm loads once to fill the caches and measures the second load; pair keeps both.
- result.json "tier" is the renderer tier the web RHI started (its "WebGPU tier:" line: asked, ran, shader_platform, reason).
  --expect-tier fails a load on which another tier ran, or none was named; without it a fallback is only recorded. Choose
  the tier with the page (--query tier=...) or the engine switches (--args "-WebGPUMobileDeferred -WebGPUNoSM5").
- --insights streams Unreal Trace from the page: ws_relay.py runs next to the server with a /tcp leg, the game gets
  -WebRelay and -tracehost (and -trace=cpu,gpu,frame,log,bookmark unless --args has -trace=), and the stream lands in
  <load dir>/session.utrace.gz (gunzip it and open it in Unreal Insights), or goes to --trace-server (a trace server).
Exit code: 0 when every measured load passed, else the first failing load's exit_code (1 error, 3 crash, 124 timeout);
2 on a setup error of this tool, or when run_page.py refused the load (its exit 2): then the load has no result.json, and
webrun.json carries run_page.py's message (setup_error, run_page_stderr). A load whose result cannot be built fails with
run_page.py's exit code (else 1) and the error as a reason (result_error).
"""

from __future__ import annotations

import argparse
import collections
import datetime
import hashlib
import ipaddress
import json
import os
import platform
import re
import shutil
import socket
import subprocess
import sys
import threading
import time
import urllib.parse
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent


def _core() -> Path:
    """The platform-neutral run core (markers.py, result_v1.py, fixtures.py): Engine/Extras/AgentTools/run in the engine,
    ../run in a job bundle, UE_RUN_CORE to override. Scripts may run under `python -I`, so the path is added by hand."""
    engine = HERE.parents[4] if len(HERE.parents) > 4 else HERE
    for candidate in (os.environ.get("UE_RUN_CORE"), HERE.parent / "run", engine / "Extras" / "AgentTools" / "run", HERE):
        if candidate and (Path(candidate) / "result_v1.py").is_file():
            return Path(candidate)
    raise SystemExit("webrun: no result_v1.py (set UE_RUN_CORE to Engine/Extras/AgentTools/run)")


CORE = _core()
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(CORE))
import fixtures as F  # noqa: E402
import markers as M  # noqa: E402
import result_v1  # noqa: E402
import serve as stage_server  # noqa: E402  (one_load's `serve` is the server's command line)

LEAN_TRACE = ("-*,devtools.timeline,disabled-by-default-devtools.timeline,v8.execute,disabled-by-default-v8.cpu_profiler,"
              "blink.user_timing")  # --trace-categories lean: what a CPU profile of the start-up needs
STATIONS = {}  # host name -> short label for result files; fill locally if wanted
HARNESS = "webrun v1 (engine run harness)"


def free_port() -> int:
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


def sha1(path: Path) -> str:
    digest = hashlib.sha1()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def _run(command: list[str], cwd: str | None = None) -> str | None:
    try:
        done = subprocess.run(command, cwd=cwd, capture_output=True, text=True, timeout=20)
        return done.stdout.strip() if done.returncode == 0 else None
    except (OSError, subprocess.SubprocessError):
        return None


def git_state(root: str | Path) -> dict | None:
    root = str(root)
    head = _run(["git", "-C", root, "rev-parse", "HEAD"])
    if head is None:
        return None
    dirty = _run(["git", "-C", root, "status", "--porcelain", "--untracked-files=no"])
    return {"commit": head, "branch": _run(["git", "-C", root, "branch", "--show-current"]),
            "describe": _run(["git", "-C", root, "describe", "--tags", "--always"]),
            "dirty": None if dirty is None else bool(dirty)}  # None: git status failed or timed out (unknown, not clean)


def machine_info() -> dict:
    station = os.environ.get("UE_STATION") or STATIONS.get(socket.gethostname().upper())
    info = {"host": socket.gethostname(), "station": station, "os": platform.platform(), "cpu": platform.processor() or None,
            "logical_cpus": os.cpu_count(), "ema_pool": os.environ.get("PROBE_POOL")}
    if os.name == "nt":
        cpu = _run(["powershell", "-NoProfile", "-Command", "(Get-CimInstance Win32_Processor | Select-Object -First 1).Name"])
        info["cpu"] = cpu or info["cpu"]
    elif Path("/proc/cpuinfo").is_file():
        for line in Path("/proc/cpuinfo").read_text(errors="replace").splitlines():
            if line.startswith("model name"):
                info["cpu"] = line.split(":", 1)[1].strip()
                break
    gpu = _run(["nvidia-smi", "--query-gpu=name,driver_version,memory.total", "--format=csv,noheader"])
    if gpu:
        name, driver, memory = (part.strip() for part in gpu.splitlines()[0].split(","))
        info["gpu"], info["gpu_driver"], info["gpu_memory"] = name, driver, memory
    return info


def config_of(name: str) -> str:
    """UE's binary names: <Project>.js is Development, <Project>-Wasm-<Config>.js any other configuration."""
    match = re.search(r"-Wasm-(\w+)\.(?:js|wasm)$", name)
    return match.group(1) if match else "Development"


CONFIGS = ("Development", "Test", "Shipping", "DebugGame", "Debug")  # UBT's names, for every subcommand that takes one
PROGRAM_RECORD = "program-stage.json"  # stage-program: {"program", "config", "js", "files"} of a Wasm test program's stage
PROGRAM_STAGING = "program-stage.staging"  # present while stage-program changes the folder (never trusted, may be restaged)


def program_stage(stage: Path | None) -> dict | None:
    """The stage's program record (stage-program), only while the folder is still that program's stage: no game stage
    files (wasm-manifest.json, wasm-cache.json), the recorded .js and its .wasm there, and index.html loading that .js.
    Every reader of the record (game_binaries, project_of, stage-program's own --out check) goes through here."""
    if stage is None or any((stage / name).is_file() for name in ("wasm-manifest.json", "wasm-cache.json", PROGRAM_STAGING)):
        return None
    record = result_v1._load(stage / PROGRAM_RECORD)
    if not (isinstance(record, dict) and isinstance(record.get("program"), str) and isinstance(record.get("js"), str)
            and re.fullmatch(r"[A-Za-z0-9_]+(?:-Wasm-\w+)?\.js", record["js"])):
        return None
    js = stage / record["js"]
    try:
        page = (stage / "index.html").read_text(encoding="utf-8", errors="replace")
    except OSError:
        return None
    return record if js.is_file() and js.with_suffix(".wasm").is_file() and f'src="{record["js"]}"' in page else None


def game_binaries(stage: Path) -> list[Path]:
    """The game's .js files the page can load, in wasm-manifest.json order: wasm-loader.js loads the first one listed under
    <Project>/Binaries/Wasm/, and Emscripten then loads the .wasm of the same name. A test program's stage
    (stage-program) has its one .js (program_stage)."""
    program = program_stage(stage)
    if program is not None:
        return [stage / program["js"]]
    manifest = result_v1._load(stage / "wasm-manifest.json") or []
    listed = [stage / f["url"] for f in manifest if isinstance(f, dict)
              and re.match(r"^[^/]+/Binaries/Wasm/[^/]+\.js$", f.get("url", ""))]
    return listed or sorted(stage.glob("*/Binaries/Wasm/*.js"))


def project_of(stage: Path | None) -> str:
    """The project folder the stage's game binary lives in (OPFS holds that project's Saved folder at its root)."""
    if stage is None:
        return "UE59WebTest"
    program = program_stage(stage)
    if program is not None:
        return program["program"]  # a test program mounts /<Program>/Saved, the target name (WasmFS paths keep case)
    scripts = game_binaries(stage)
    if scripts:
        return scripts[0].relative_to(stage).parts[0]
    projects = [p.parent.name for p in stage.glob("*/*.uproject")]
    return projects[0] if projects else "UE59WebTest"


def opfs_path(ue_path: str, saved: str) -> str:
    """/Project/Saved/Web/x.csv -> web/x.csv (WasmFS: the Saved folder is OPFS's root, names lower-case)."""
    root = saved.split("/Saved/")[0] + "/Saved/"
    return ue_path.removeprefix(root).lower() if ue_path.startswith(root) else ue_path.lstrip("/").lower()


def loaded_wasm(stage: Path, config: str | None = None) -> tuple[Path | None, list[str]]:
    """The wasm the page loads (or the one of `config`), and the configurations the stage holds binaries of."""
    scripts = game_binaries(stage)
    configs = sorted({config_of(js.name) for js in scripts})
    chosen = [js for js in scripts if config is None or config_of(js.name) == config]
    wasm = chosen[0].with_suffix(".wasm") if chosen else None
    return (wasm if wasm and wasm.is_file() else None), configs


def build_info(stage: Path) -> dict:
    """The stage's build-stamp.json (webrun.py stamp) and the wasm the page loads, by its sha1."""
    stamp = result_v1._load(stage / "build-stamp.json")
    wasm, configs = loaded_wasm(stage)
    out = {"stage": str(stage), "project": project_of(stage), "stamp": stamp, "configs_in_stage": configs}
    if len(configs) > 1:
        out["mixed_stage"] = True  # the page loads whichever the manifest lists first: package into an empty stage
    if wasm:
        out["wasm"] = wasm.relative_to(stage).as_posix()
        out["config"] = config_of(wasm.name)
        out["wasm_sha1"] = sha1(wasm)
        out["wasm_bytes"] = wasm.stat().st_size
        if stamp and stamp.get("wasm_sha1") and stamp["wasm_sha1"] != out["wasm_sha1"]:
            out["stamp_stale"] = True  # binaries restaged after the stamp: its commits may not be this wasm's
    return out


def set_affinity(cpus: int | None):
    """Limit this process to its first N allowed CPUs (children inherit it); return a function that restores the old set."""
    if not cpus:
        return lambda: None
    if hasattr(os, "sched_setaffinity"):
        before = os.sched_getaffinity(0)
        os.sched_setaffinity(0, sorted(before)[:cpus])
        return lambda: os.sched_setaffinity(0, before)
    import ctypes
    kernel = ctypes.windll.kernel32
    process = kernel.GetCurrentProcess()
    current, system = ctypes.c_size_t(), ctypes.c_size_t()
    kernel.GetProcessAffinityMask(process, ctypes.byref(current), ctypes.byref(system))
    allowed = [bit for bit in range(64) if current.value >> bit & 1]
    mask = sum(1 << bit for bit in allowed[:cpus])
    kernel.SetProcessAffinityMask(process, ctypes.c_size_t(mask))
    return lambda: kernel.SetProcessAffinityMask(process, current)


class TraceRecorder:
    """--insights: a TCP listener on loopback that writes every byte of the first trace connection to a gzip file. The
    stream is what a trace server's recorder receives (handshake, then the transport), which Unreal Insights opens as a
    .utrace file. The recorder thread owns the file: it opens nothing else, writes, and closes the file when it ends."""

    def __init__(self, path: Path):
        import gzip
        self.path = path
        self.bytes = 0
        self.connections = 0
        self.error = None
        self.stop = threading.Event()
        self.file = gzip.open(path, "wb", compresslevel=6)
        try:
            self.listener = socket.socket()
            self.listener.bind(("127.0.0.1", 0))
            self.listener.listen(4)
            self.listener.settimeout(0.5)
        except OSError:
            self.file.close()
            raise
        self.port = self.listener.getsockname()[1]
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.thread.start()

    def _run(self):
        try:
            while not self.stop.is_set():
                try:
                    conn, _ = self.listener.accept()
                except socket.timeout:
                    continue
                except OSError as error:
                    self.error = f"accept: {error}"
                    return
                self.connections += 1
                if self.connections > 1:
                    conn.close()  # one trace per load
                    continue
                with conn:
                    conn.settimeout(0.5)
                    while not self.stop.is_set():
                        try:
                            data = conn.recv(1 << 20)
                        except socket.timeout:
                            continue
                        except OSError as error:
                            self.error = f"recv: {error}"
                            break
                        if not data:
                            break
                        self.file.write(data)
                        self.bytes += len(data)
        except Exception as error:  # a write error (disk full): keep what was written, report it
            self.error = f"{type(error).__name__}: {error}"
        finally:
            self.listener.close()
            self.file.close()

    def close(self, settle: float = 5.0) -> dict:
        deadline = time.time() + settle
        last = -1
        while time.time() < deadline and last != self.bytes:  # the page's last sends drain through the relay
            last = self.bytes
            time.sleep(1.0)
        self.stop.set()
        self.thread.join(timeout=10)
        info = {"file": self.path.name, "bytes": self.bytes, "connections": self.connections}
        if self.thread.is_alive():
            info["error"] = "the recorder thread did not stop within 10 s (it closes the file when it ends)"
        elif self.error:
            info["error"] = self.error
        return info


def stop_process(process: subprocess.Popen, timeout: float = 10.0) -> int | None:
    """Terminate a helper process and reap it; kill it when it does not exit in time. Returns its exit code."""
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait(timeout=timeout)
    return process.returncode


def relay_log_tail(path: Path, size: int = 600) -> str:
    try:
        return path.read_text(encoding="utf-8", errors="replace").strip()[-size:]
    except OSError:
        return ""


def wait_for_relay(relay: subprocess.Popen, log: Path, recorder: "TraceRecorder | None", timeout: float = 15.0) -> None:
    """--insights: ws_relay.py's first line is its "listening" event. A relay that exits first (a taken port, a bad
    argument) or never listens fails the load as a setup error, with its exit code and the end of its output."""
    deadline = time.time() + timeout
    while time.time() < deadline:
        if '"event": "listening"' in relay_log_tail(log, 1 << 16):
            return
        if relay.poll() is not None:
            break
        time.sleep(0.1)
    code = relay.poll()
    if code is None:
        stop_process(relay)
    if recorder is not None:
        recorder.close(settle=0)
    state = f"exited with {code}" if code is not None else f"did not start listening in {timeout:g} s"
    raise SetupError(f"ws_relay.py {state}: {relay_log_tail(log) or 'no output'}")


class SetupError(RuntimeError):
    """The harness itself could not run the load (the server never came up): exit 2, not a game failure."""


# What a load leaves in its folder; a reused --out must not leak an earlier load's files into this result
LOAD_FILES = ("console.log", "console.log.gz", "result.json", "load.json", "browser.json", "mem.jsonl", "trace.json",
              "webrun.json", "final.png", "serve.err", "session.utrace.gz", "insights.json", "relay.jsonl")


def clear_load(out: Path) -> None:
    """Remove what a load leaves in its folder (but its browser profile)."""
    for name in LOAD_FILES:
        (out / name).unlink(missing_ok=True)
    for folder in ("opfs", "video"):
        shutil.rmtree(out / folder, ignore_errors=True)


def for_stream(text: str, stream) -> str:
    """text with what the stream's encoding cannot write as backslash escapes, so printing it cannot raise."""
    encoding = getattr(stream, "encoding", None) or "utf-8"
    try:
        return text.encode(encoding, errors="backslashreplace").decode(encoding, errors="replace")
    except LookupError:   # an encoding name codecs does not know: ASCII is safe anywhere
        return text.encode("ascii", errors="backslashreplace").decode("ascii")


def unbuilt_result(out: Path, code: int, error: Exception) -> dict:
    """A load whose result result_v1 cannot build: a failed load, never a pass. It keeps run_page.py's own result.json keys
    (its never-pass fallback when its build failed too) and takes its exit code: that result's, else run_page.py's, else 1."""
    try:
        raw = json.loads((out / "result.json").read_text(encoding="utf-8"))
    except (OSError, ValueError):
        raw = {}
    raw = raw if isinstance(raw, dict) else {}
    why = f"the load's result could not be built ({type(error).__name__}: {error})"
    exit_code = next((c for c in (raw.get("exit_code"), code) if isinstance(c, int) and c != M.EXIT_OK), M.EXIT_ERROR)
    return {**raw, "pass": False, "exit_code": exit_code, "reasons": [*(raw.get("reasons") or []), why],
            "warnings": list(raw.get("warnings") or []), "result_error": why}


def one_load(args, fixture: dict, out: Path, context: dict, keep_profile: Path | None, saved: str) -> dict:
    out.mkdir(parents=True, exist_ok=True)
    clear_load(out)
    port = args.port or free_port()
    log = out / "serve.jsonl"
    log.unlink(missing_ok=True)
    serve = [sys.executable, str(HERE / "serve.py"), "--root", str(args.stage), "--port", str(port), "--log-json", str(log)]
    if args.net and args.net != "none":
        serve += ["--net", args.net]
    if args.immutable:
        serve.append("--immutable")
    # The page's ?args= decide the command line, and UE takes a map only from the first token: lead with the stage's whole
    # line (minus -project=, which the loader adds) unless --map names another map
    stage_tokens: list[str] = []
    stage_line = Path(args.stage) / "UECommandLine.txt" if args.stage else None
    if stage_line and stage_line.is_file():
        stage_tokens = [t for t in stage_line.read_text(encoding="utf-8-sig", errors="replace").split()
                        if not t.lower().startswith("-project=")]
    first_map = args.map or fixture.get("map", "")
    if first_map:
        stage_tokens = [first_map] + [t for t in stage_tokens if not t.startswith("/")]
    insights_args, recorder, relay, relay_died = "", None, None, None
    if args.insights:
        relay_port = free_port()
        if args.trace_server:
            trace_host, _, trace_port = args.trace_server.rpartition(":")
        else:
            recorder = TraceRecorder(out / "session.utrace.gz")
            trace_host, trace_port = "127.0.0.1", str(recorder.port)
        relay_cmd = insights_relay_cmd(relay_port, trace_host, trace_port, args.url)
        try:
            with open(out / "relay.jsonl", "w") as relay_out:
                relay = subprocess.Popen(relay_cmd, stdout=relay_out, stderr=subprocess.STDOUT)
        except OSError as error:
            if recorder is not None:
                recorder.close(settle=0)
            raise SetupError(f"ws_relay.py did not start: {error}")
        wait_for_relay(relay, out / "relay.jsonl", recorder)
        # The scheme is explicit: the relay serves plain ws://, and without a scheme an https page would pick wss://
        # (loopback ws:// is allowed from an https page)
        insights_args = f"-WebRelay=ws://127.0.0.1:{relay_port} -tracehost={trace_host}:{trace_port}"
        if "-trace=" not in f"{fixture['args']} {args.args}".lower():
            insights_args += " -trace=cpu,gpu,frame,log,bookmark"
    ue_args = " ".join(filter(None, [*stage_tokens, fixture["args"], args.args, insights_args]))
    if args.url:
        url = args.url + (("&" if "?" in args.url else "?") + args.query if args.query else "")
    else:
        url = f"http://127.0.0.1:{port}/index.html" + (f"?{args.query}" if args.query else "")
    context = {**context, "ue_args": ue_args, "url": url, "started_utc": datetime.datetime.now(datetime.timezone.utc).isoformat()}
    try:
        (out / "context.json").write_text(json.dumps(context, indent=1), encoding="utf-8")
        server = None if args.url else subprocess.Popen(serve, stderr=open(out / "serve.err", "w"))
    except BaseException:
        if relay is not None:  # --insights helpers started above: never leave them running
            stop_process(relay)
            if recorder is not None:
                recorder.close(settle=0)
        raise
    try:
        up = server is None
        for _ in range(0 if args.url else 50):
            if server.poll() is not None:
                break  # serve.py exited (a busy port, a bad --root): no point waiting
            # stage_server.http_get: one 1 s deadline over the whole exchange, no proxy, no redirect (a 3xx is not this server)
            answer = stage_server.http_get(f"http://127.0.0.1:{port}/index.html", 1.0, method="HEAD")
            if answer is not None and answer[0] == 200:
                up = True
                break
            time.sleep(0.2)
        if not up:
            code = server.poll()
            server.terminate()
            err = (out / "serve.err").read_text(encoding="utf-8", errors="replace").strip()[-600:]
            raise SetupError(f"serve.py on port {port} did not come up (exit {code}): {err or 'no output'}")
        if server is not None:
            log.write_text("", encoding="utf-8")  # drop the probe request
        timeout = args.timeout or fixture["timeout"]
        # --args=<value>: a value such as "-log" alone reads as an option to argparse (the selftest's timeout case)
        page_args = ["--no-harness"] if args.no_page_args else [f"--args={ue_args}"]
        opfs = [opfs_path(saved + name, saved) for name in (F_FRAME, F_MARKERS)] + list(fixture.get("opfs") or [])
        page = [sys.executable, str(HERE / "run_page.py"), "--url", url, *page_args, "--timeout", str(timeout),
                "--out", str(out), "--opfs", *opfs, *fixture.get("page", [])]
        if not args.headless:
            page.append("--headed")
        if args.on_screen:
            page.append("--on-screen")
        for switch in args.chrome_arg:
            page.append("--chrome-arg=" + switch)
        for feature in args.hide_gpu_feature:
            page.append("--hide-gpu-feature=" + feature)
        for script in args.init_script:   # resolved in cmd_run, before any load
            page.append("--init-script=" + script)
        steps = [f"{float(t):g}:shot=t{float(t):03.0f}s" for t in filter(None, args.shots.split(","))]
        stop_after = fixture.get("stop_after") or (args.no_page_args and min(timeout - 30, 120))
        if stop_after:
            steps.append(f"{stop_after}:stop=1")
        stop_after_ready = args.stop_after_ready if args.stop_after_ready is not None else fixture.get("stop_after_ready", 0)
        if stop_after_ready:
            page += ["--stop-after-ready", str(stop_after_ready)]
        if args.stop_on:
            page += ["--stop-on", args.stop_on]
        if args.video:
            page.append("--video")
        if steps:
            if "--input" in page:
                at = page.index("--input") + 1
                page[at] = ";".join(filter(None, [page[at], *steps]))
            else:
                page += ["--input", ";".join(steps)]
        if args.mem_every or fixture.get("mem_every"):
            page += ["--mem-every", str(args.mem_every or fixture["mem_every"])]
        if args.cpus:
            page += ["--hardware-concurrency", str(args.cpus)]
        for source, dest in args.pull:
            page += ["--pull", f"{opfs_path(source, saved) if source.startswith('/') else source}={dest}"]
        if args.trace:
            page += ["--trace-file", str(out / "trace.json")]
            if args.trace_categories:
                page.append("--trace-categories=" + (LEAN_TRACE if args.trace_categories == "lean" else args.trace_categories))
        if keep_profile is not None:
            page.append("--keep-profile")
        if (context.get("profile") in ("cold", "prime") and args.profile != "cold" and not args.url
                and args.cold_settle_max != 0):
            # the first load of a pair caches everything before the warm load (--cold-settle-max 0: leave at once)
            # this run started that serve.py, so its status page is known to exist: an unread count is busy, not quiet
            page += ["--settle-log", str(log), "--settle-status", f"http://127.0.0.1:{port}/__ue/inflight",
                     "--settle-max", str(args.cold_settle_max if args.cold_settle_max else 180)]
        restore = set_affinity(args.cpus)
        try:
            # stderr still reaches the console as it comes; its tail is kept for a refused run (exit 2), which says why there
            # only. A piped child writes its locale's code page, so it is asked for UTF-8: its bytes are then known, and they
            # are decoded and written as text in this process's own stderr encoding
            child = subprocess.Popen(page, stderr=subprocess.PIPE, env={**os.environ, "PYTHONIOENCODING": "utf-8"})
        finally:
            restore()
        stderr_tail = collections.deque(maxlen=40)

        def tee_stderr():
            for line in child.stderr:
                stderr_tail.append(line)
                text = line.decode("utf-8", errors="backslashreplace")
                if text.endswith("\r\n"):
                    text = text[:-2] + "\n"   # the text stream writes its own line ending
                try:
                    sys.stderr.write(for_stream(text, sys.stderr))
                    sys.stderr.flush()
                except (OSError, ValueError):
                    pass   # keep draining the pipe, or run_page.py could block on a full one

        tee = threading.Thread(target=tee_stderr, daemon=True)
        tee.start()
        code = child.wait()
        # a refusal comes before the browser, so nothing else holds the pipe: read it to its end for the whole message. Otherwise
        # a process run_page.py left behind may still hold it, so do not wait long
        refused = code == M.EXIT_SETUP and not (out / "result.json").is_file()
        tee.join(None if refused else 10)
    finally:
        try:
            if server is not None:
                stop_process(server)  # killed if it does not exit
        finally:
            if relay is not None:  # stopped even when stopping the server failed
                relay_died = relay.poll()  # it should still be listening; if not, the trace may be cut short
                insights = recorder.close() if recorder else {"trace_server": args.trace_server}
                if relay_died is not None:
                    insights["relay_died"] = {"exit": relay_died, "output": relay_log_tail(out / "relay.jsonl")}
                stop_process(relay)
                (out / "insights.json").write_text(json.dumps(insights, indent=1), encoding="utf-8")
                print(f"webrun insights: {json.dumps(insights)}", flush=True)
    if refused:
        # run_page.py refused the run before it opened the page (bad arguments): a harness setup error, not a game result
        # (bytes that are not UTF-8, such as a non-ASCII option in a legacy code page, are kept as \x.. escapes, not guessed at)
        text = b"".join(stderr_tail).decode("utf-8", errors="backslashreplace").strip()
        message = next((line for line in reversed(text.splitlines()) if line.strip()), "no message")
        print(for_stream(f"webrun {out.name}: SETUP({M.EXIT_SETUP}) run_page.py refused the run: {message}", sys.stdout),
              flush=True)
        return {"pass": False, "exit_code": M.EXIT_SETUP, "run_page_exit": code, "setup_error": message,
                "run_page_stderr": text, "reasons": [f"run_page.py refused the run: {message}"]}
    if server is not None:
        subprocess.call([sys.executable, str(HERE / "load_report.py"), "--serve-log", str(log), "--run", str(out), "--stage",
                         str(args.stage), "--json", str(out / "load.json")], stdout=subprocess.DEVNULL)
    try:
        result = result_v1.build(out, context=context, fixture=context["fixture"])
    except Exception as error:   # noqa: BLE001 (a result that cannot be built is a failed load, not a traceback)
        result = unbuilt_result(out, code, error)
    if args.headless and fixture.get("frames"):
        result["warnings"].append("headless: requestAnimationFrame runs at about 15 Hz, so the frame numbers do not count")
    result["run_page_exit"] = code
    if relay is not None and relay_died is not None:
        result["pass"] = False
        result["reasons"].append(f"the trace relay (ws_relay.py) died during the load (exit {relay_died})")
        result["exit_code"] = result.get("exit_code") or M.EXIT_ERROR
    (out / "result.json").write_text(json.dumps(result, indent=1), encoding="utf-8")
    print(f"webrun {out.name}: {result_v1.brief(result)}", flush=True)
    return result


F_FRAME, F_MARKERS = "framelog.csv", "markers.txt"


def is_ipv4(host: str) -> bool:
    """An IPv4 address literal (the relay's --allow takes networks, never names)"""
    try:
        return isinstance(ipaddress.ip_address(host), ipaddress.IPv4Address)
    except ValueError:
        return False


def insights_relay_cmd(relay_port: int, trace_host: str, trace_port: str, page_url: str | None) -> list[str]:
    """--insights: ws_relay.py for the trace stream only (ISEC-11867): /tcp to the trace server's address and port, no /udp or
    /beacon (the relay's defaults reach loopback and every private range on any UDP port, which a page on the allowed origin
    could use as a UDP proxy into the network)."""
    cmd = [sys.executable, "-I", str(HERE / "ws_relay.py"), "--port", str(relay_port), "--tcp-only",
           "--allow", f"{trace_host}/32", "--tcp-port", str(trace_port)]
    if page_url:
        # a page served elsewhere: the relay accepts pages from its own address only, unless the origin is listed
        page = urllib.parse.urlsplit(page_url)
        cmd += ["--origin", f"{page.scheme}://{page.netloc}"]
    return cmd


def cmd_run(args) -> int:
    data = F.load(args.fixtures)
    if args.fixture not in data["fixtures"]:
        print(f"webrun: no fixture {args.fixture} (have: {', '.join(F.names(data))})", file=sys.stderr)
        return 2
    if args.insights and args.no_page_args:
        print("webrun: --insights passes -WebRelay and -tracehost in the page's ?args=, so it cannot run with --no-page-args",
              file=sys.stderr)
        return 2
    if args.trace_server:
        host, _, port = args.trace_server.rpartition(":")
        if not args.insights or not is_ipv4(host) or not port.isdigit() or not 0 < int(port) < 65536:
            print("webrun: --trace-server takes <ipv4>:<port> and needs --insights", file=sys.stderr)
            return 2
    out = Path(args.out).resolve()
    stage = None
    if not args.url:
        if not args.stage:
            print("webrun: --stage or --url", file=sys.stderr)
            return 2
        stage = Path(args.stage).resolve()
        if not (stage / "index.html").is_file():
            print(f"webrun: no index.html in {stage}", file=sys.stderr)
            return 2
        if (stage / PROGRAM_STAGING).is_file():
            print(f"webrun: {stage} is a test program stage that stage-program did not finish; stage it again", file=sys.stderr)
            return 2
        args.stage = str(stage)
    # --init-script: a path; else a name next to this tool, else in the stage (a cloud job carries only the harness's own
    # files). Resolved before any load folder is touched or a server started
    scripts = []
    for script in args.init_script:
        found = next((p for p in (Path(script), HERE / script, *([stage / script] if stage else [])) if p.is_file()), None)
        if found is None:
            print(f"webrun: no init script {script} (a path, next to webrun.py, or in the stage)", file=sys.stderr)
            return 2
        scripts.append(str(found.resolve()))
    args.init_script = scripts
    project = args.project or project_of(stage)
    saved = F.saved_web(data, project)
    global F_FRAME, F_MARKERS
    F_FRAME = (data.get("saved") or {}).get("frame_log", F_FRAME)
    F_MARKERS = (data.get("saved") or {}).get("marker_log", F_MARKERS)
    fixture = F.expand(data, args.fixture, saved + F_FRAME, saved + F_MARKERS)
    if args.url:
        args.net = "none"  # a page served elsewhere is not shaped by this harness: do not label it with a profile
    elif args.net is None:
        args.net = fixture.get("net") or "none"
    context = {"fixture": args.fixture, "profile": args.profile, "net": args.net or "none", "cpus": args.cpus,
               "headed": not args.headless, "machine": machine_info(), "project": project,
               "fixtures_file": data.get("project_file"),
               "build": build_info(stage) if stage else {"url": args.url},
               "expect": {**(fixture.get("expect") or {}),
                          **({"max_missing": args.fail_on_missing_content} if args.fail_on_missing_content is not None else {}),
                          **({"allow_missing": args.allow_missing} if args.allow_missing else {}),
                          **({"tier": M.tier_name(args.expect_tier)} if args.expect_tier else {})},
               "harness": HARNESS}
    # One port for every load of this run: the service worker and its Cache Storage belong to the origin, so a warm load on
    # a fresh port finds an empty cache and downloads everything again
    args.port = args.port or free_port()
    try:
        return finish(args, fixture, out, context, saved)
    except SetupError as error:
        print(f"webrun: setup error: {error}", file=sys.stderr)
        return M.EXIT_SETUP


def finish(args, fixture: dict, out: Path, context: dict, saved: str) -> int:
    results = {}
    if args.profile == "cold":
        results["cold"] = one_load(args, fixture, out, context, None, saved)
    else:
        first = out / ("cold" if args.profile == "pair" else "prime")
        results["cold" if args.profile == "pair" else "prime"] = one_load(
            args, fixture, first, {**context, "profile": "cold" if args.profile == "pair" else "prime"}, None, saved)
        second = out / "warm" if args.profile == "pair" else out
        shutil.rmtree(second / "profile", ignore_errors=True)
        if any("setup_error" in r for r in results.values()):
            clear_load(second)   # a refused first load: no warm load, and nothing of an earlier run's warm load in its folder
            for name in ("context.json", "serve.jsonl"):
                (second / name).unlink(missing_ok=True)
        else:
            if not (first / "profile").is_dir():
                raise SetupError(f"the first load left no Chrome profile in {first} (see its console.log): no warm load")
            shutil.copytree(first / "profile", second / "profile", ignore=shutil.ignore_patterns("Singleton*", "*.lock"))
            results["warm"] = one_load(args, fixture, second, {**context, "profile": "warm"}, second / "profile", saved)
    # a load run_page.py refused has no game result: its entry carries run_page.py's message instead of a brief
    (out / "webrun.json").write_text(json.dumps({k: {"pass": v["pass"], "exit_code": v.get("exit_code"), "reasons": v["reasons"],
                                                     **({"setup_error": v["setup_error"], "run_page_stderr": v["run_page_stderr"]}
                                                        if "setup_error" in v else {"brief": result_v1.brief(v)})}
                                                 for k, v in results.items()}, indent=1),
                                     encoding="utf-8")
    error = next((v["setup_error"] for v in results.values() if "setup_error" in v), None)
    if error is not None:
        print(for_stream(f"webrun: setup error: run_page.py refused the run: {error}", sys.stderr), file=sys.stderr)
        return M.EXIT_SETUP
    measured = {k: v for k, v in results.items() if k != "prime"}
    failing = [r for r in measured.values() if not r["pass"]]
    return int(failing[0].get("exit_code") or M.EXIT_ERROR) if failing else 0


def stage_hashes(stage: Path) -> dict[str, str]:
    """sha1 of every staged file but the stamp itself, by its path with forward slashes."""
    return {path.relative_to(stage).as_posix(): sha1(path) for path in sorted(stage.rglob("*"))
            if path.is_file() and path.name != "build-stamp.json"}


def stage_digest(files: dict[str, str]) -> str:
    """One sha1 for a whole stage: of its sorted 'path sha1' lines (so a runner can compare an upload in one value)."""
    return hashlib.sha1("".join(f"{path} {digest}\n" for path, digest in sorted(files.items())).encode()).hexdigest()


# The page of a Wasm test program (stage-program). UAT writes a game's page from Build/Template, but programs have no
# project to stage. A program linked with bNodeSmoke (WasmSmoke, WasmRuntimeTest) reads the global Module; one linked for
# the browser (WebGPUHello) exports createUEModule, which takes it. The page's ?args= is the command line, and
# Module.wasmManifest lists the fetch-backed files (WasmSmoke's file check reads /WasmSmoke/Content/Paks/test.bin). A
# script that does not load ends the run at once (UE_RUN ERROR) instead of at the fixture's timeout.
PROGRAM_PAGE = """<!doctype html>
<html><head><meta charset="utf-8"><title>{program}</title><link rel="icon" href="data:,"></head>
<body>
<canvas id="canvas" width="640" height="360"></canvas>
<script>
// ?args= split as the game page splits it (wasm-loader.js splitArgs): spaces outside double quotes end a token, the quotes
// go, and the engine's command line quotes a value with a space again
function splitArgs(text) {{
  const out = [];
  let current = '', quoted = false, started = false;
  for (const ch of String(text || '')) {{
    if (ch === '"') {{ quoted = !quoted; started = true; continue; }}
    if (!quoted && /\\s/.test(ch)) {{ if (started) out.push(current); current = ''; started = false; continue; }}
    current += ch;
    started = true;
  }}
  if (started) out.push(current);
  return out;
}}
var Module = {{
  arguments: splitArgs(new URLSearchParams(location.search).get('args') || '-log'),
  canvas: document.getElementById('canvas'),
  wasmManifest: {manifest},
  print: function (text) {{ console.log(text); }},
  printErr: function (text) {{ console.error(text); }}
}};
</script>
<script src="{js}" onerror="console.log('UE_RUN ERROR could not load {js}')"></script>
<script>if (typeof createUEModule === 'function') createUEModule(Module);</script>
</body></html>
"""


FETCH_TEST_PROGRAMS = {"WasmSmoke"}  # programs whose file check reads <Program>/Content/Paks/test.bin through fetch


def cmd_stage_program(args) -> int:
    """Copy a built Wasm test program (its .js, .wasm and any .data, with UBT's names) into --out with a page that starts
    it and program-stage.json (program, configuration, .js: run, stamp, verify and result.json read it), and for a program
    with a fetch-backed file check, its test file (8 MiB, byte i = (i * 31 + 7) mod 251)."""
    if not re.fullmatch(r"[A-Za-z0-9_]+", args.program):
        print(f"webrun stage-program: --program takes a target name (got {args.program!r})", file=sys.stderr)
        return 2
    binaries = Path(args.binaries).resolve() if args.binaries else HERE.parents[2] / "Binaries" / "Wasm"
    out = Path(args.out).resolve()
    if out == binaries:
        print("webrun stage-program: --out must be another folder than --binaries", file=sys.stderr)
        return 2
    # an empty or new folder, an earlier program stage, or one an interrupted stage-program left (its staging marker):
    # those are restaged in place; anything else keeps its own files
    interrupted = (out / PROGRAM_STAGING).is_file() and not any(
        (out / name).is_file() for name in ("wasm-manifest.json", "wasm-cache.json"))
    if out.exists() and (not out.is_dir() or (any(out.iterdir()) and program_stage(out) is None and not interrupted)):
        print(f"webrun stage-program: {out} is not empty and not a program stage; stage the program into an empty folder",
              file=sys.stderr)
        return 2
    # UBT's name: <Program>.js for Development, <Program>-Wasm-<Config>.js otherwise. The spelling on disk is the target's,
    # and it is used for everything (the .js loads its .wasm by that name, and the program mounts /<Program>/ by it)
    wanted = (args.program if args.config == "Development" else f"{args.program}-Wasm-{args.config}") + ".js"
    try:
        found = [entry.name for entry in os.scandir(binaries) if entry.is_file() and entry.name.lower() == wanted.lower()]
    except OSError:
        found = []
    js = binaries / found[0] if found else None
    if js is None or not js.with_suffix(".wasm").is_file():
        print(f"webrun stage-program: no {wanted} and .wasm in {binaries} (build it first: Build.bat {args.program} Wasm "
              f"{args.config})", file=sys.stderr)
        return 2
    program = js.stem.split("-Wasm-")[0]
    previous = program_stage(out) or result_v1._load(out / PROGRAM_RECORD) or {}
    old_js = previous.get("js") if isinstance(previous.get("js"), str) else None
    earlier = [f for f in previous.get("files", []) if isinstance(f, str)] if isinstance(previous.get("files"), list) else (
        [old_js, old_js[:-3] + ".wasm", old_js[:-3] + ".data"] if old_js else [])
    marker = result_v1._load(out / PROGRAM_STAGING)  # an interrupted run's list of files that may still be here
    earlier += [f for f in (marker.get("earlier", []) if isinstance(marker, dict) else []) if isinstance(f, str)]
    out.mkdir(parents=True, exist_ok=True)
    # A staging marker goes in first (program_stage trusts no folder that has it, and stage-program may restage it, so an
    # interrupted run never leaves a folder that is refused or trusted half-made). Every new file is written as
    # <name>.partial, the stamp of what was there goes, the files move into place with the record last, the earlier
    # program's other files go, and the marker last of all
    (out / PROGRAM_STAGING).write_text(json.dumps({"note": "stage-program is changing this folder", "earlier": earlier},
                                                  indent=1), encoding="utf-8")
    for leftover in out.rglob("*.partial"):  # an interrupted run's
        leftover.unlink(missing_ok=True)
    writes: list[tuple[Path, Path]] = []

    def stage_file(name: str, data: bytes | None = None, source: Path | None = None) -> None:
        target = out / name
        target.parent.mkdir(parents=True, exist_ok=True)
        partial = target.with_name(target.name + ".partial")
        shutil.copyfile(source, partial) if source is not None else partial.write_bytes(data)
        writes.append((partial, target))

    new_files = [source for source in (js, js.with_suffix(".wasm"), js.with_suffix(".data")) if source.is_file()]
    for source in new_files:
        stage_file(source.name, source=source)
    manifest = []
    if program in FETCH_TEST_PROGRAMS:
        test = f"{program}/Content/Paks/test.bin"
        period = bytes((i * 31 + 7) % 251 for i in range(251))
        stage_file(test, (period * (8 * 1048576 // 251 + 1))[:8 * 1048576])
        manifest.append({"path": "/" + test, "url": test})
    stage_file("index.html", PROGRAM_PAGE.format(program=program, js=js.name, manifest=json.dumps(manifest)).encode("utf-8"))
    files = sorted(target.relative_to(out).as_posix() for _, target in writes) + [PROGRAM_RECORD]
    stage_file(PROGRAM_RECORD, json.dumps({"program": program, "config": args.config, "js": js.name, "files": files},
                                          indent=1).encode("utf-8"))
    # the marker now also lists this run's files: if it stops during the swap, the next run removes what it does not stage
    (out / PROGRAM_STAGING).write_text(json.dumps({"note": "stage-program is changing this folder",
                                                   "earlier": earlier + files}, indent=1), encoding="utf-8")
    (out / "build-stamp.json").unlink(missing_ok=True)
    for partial, target in writes:  # the record is the last of these
        os.replace(partial, target)
    # the earlier programs' files that this one does not have (records list them; older records name only the script)
    for rel in earlier:
        stale = out / rel
        if rel.casefold() not in {f.casefold() for f in files} and stale.is_file() and stale.resolve().is_relative_to(out.resolve()):
            stale.unlink()
    (out / PROGRAM_STAGING).unlink()
    print(f"webrun stage-program: {program} ({args.config}) staged in {out}; run it with: webrun.py run --stage {out} "
          "--fixture smoke --out <dir>")
    return 0


def cmd_stamp(args) -> int:
    stage = Path(args.stage).resolve()
    wasm, configs = loaded_wasm(stage, args.config)
    if len(configs) > 1:
        print(f"webrun stamp: {stage} holds {', '.join(configs)} binaries; the page loads whichever its manifest lists first. "
              "Package into an empty stage, then stamp.", file=sys.stderr)
        return 2
    if wasm is None:
        print(f"webrun stamp: no {args.config} game binary in {stage} (found: {', '.join(configs) or 'none'})", file=sys.stderr)
        return 2
    files = stage_hashes(stage)
    stamp = {"written_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(), "config": args.config,
             "tree": git_state(args.tree), "host": socket.gethostname(), "project": project_of(stage),
             "wasm": wasm.relative_to(stage).as_posix(), "wasm_sha1": sha1(wasm),
             "note": args.note, "stage_sha1": stage_digest(files), "files": files}
    (stage / "build-stamp.json").write_text(json.dumps(stamp, indent=1), encoding="utf-8")
    print(json.dumps({k: v for k, v in stamp.items() if k != "files"}, indent=1) + f"\n{len(files)} files hashed")
    return 0


def cmd_verify(args) -> int:
    """Check a stage (or an uploaded copy of one) against its build-stamp.json: every file there, unchanged, nothing extra."""
    stage = Path(args.stage).resolve()
    stamp = result_v1._load(stage / "build-stamp.json")
    if not stamp or "files" not in stamp:
        print(f"webrun verify: {stage} has no build-stamp.json with file hashes (stamp it with webrun.py stamp)")
        return 2
    now = stage_hashes(stage)
    missing = sorted(set(stamp["files"]) - set(now))
    extra = sorted(set(now) - set(stamp["files"]))
    changed = sorted(p for p in set(now) & set(stamp["files"]) if now[p] != stamp["files"][p])
    for label, paths in (("missing", missing), ("extra", extra), ("changed", changed)):
        for path in paths[:20]:
            print(f"{label}: {path}")
    ok = not (missing or extra or changed)
    print(f"webrun verify: {'match' if ok else 'MISMATCH'} ({len(now)} files, stage_sha1 {stage_digest(now)}, stamp "
          f"{stamp.get('stage_sha1')}; {len(missing)} missing, {len(extra)} extra, {len(changed)} changed)")
    return 0 if ok else 1


def cmd_upgrade(args) -> int:
    for run in args.runs:
        result = result_v1.build(Path(run), fixture=args.fixture)
        (Path(run) / "result.json").write_text(json.dumps(result, indent=1), encoding="utf-8")
        print(f"{run}: {result_v1.brief(result)}")
    return 0


def cmd_fixtures(args) -> int:
    return F.main(["--fixtures", args.fixtures] if args.fixtures else [])


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="command", required=True)
    run = sub.add_parser("run")
    run.add_argument("--stage", default="")
    run.add_argument("--fixture", required=True, help="boot, idle, perf, soak, page, smoke, or one from --fixtures")
    run.add_argument("--fixtures", default=None, help="the project's fixtures.json (same shape as the engine's; wins by key)")
    run.add_argument("--project", default="", help="the project whose Saved folder OPFS holds (default: from the stage)")
    run.add_argument("--out", required=True)
    run.add_argument("--profile", choices=["cold", "warm", "pair"], default="cold")
    run.add_argument("--net", default=None, help="none, 300mbit (20 ms), 50mbit (40 ms), 10mbit (80 ms) or <Mbit>/<ms> "
                     "(serve.py); default: the fixture's (boot: 300mbit), else none")
    run.add_argument("--cold-settle-max", type=float, default=None, help="pair/warm: how long the first load may wait for the "
                     "service worker to finish caching (default 180 s; 0 = leave as soon as the run ends)")
    run.add_argument("--stop-on", default="", help="end the run 2 s after the first console line matching this regex")
    run.add_argument("--stop-after-ready", type=float, default=None, help="override the fixture's stop_after_ready (s)")
    run.add_argument("--no-page-args", action="store_true", help="open the page with no ?args= (the stage's own "
                     "UECommandLine.txt runs); the run stops after 120 s")
    run.add_argument("--shots", default="", help="screenshots at these seconds after the page load, e.g. 30,60,90")
    run.add_argument("--map", default="", help="a map as the first UE token (overrides the stage's default map)")
    run.add_argument("--fail-on-missing-content", type=int, nargs="?", const=0, default=None, metavar="N",
                     help="fail the run when missing imports + missing exports (Missing Dependency) exceed N (default 0)")
    run.add_argument("--allow-missing", default="", metavar="REGEX", help="with --fail-on-missing-content: misses whose name "
                     "or package matches REGEX (or @file) are not counted")
    run.add_argument("--url", default="", help="a page served elsewhere, in place of --stage (no byte log)")
    run.add_argument("--video", action="store_true", help="record the page (Playwright, 1920x1080 webm) into <load dir>/video")
    run.add_argument("--cpus", type=int, default=0)
    run.add_argument("--headless", action="store_true", help="headless Chrome (no frame or pacing numbers)")
    run.add_argument("--headed", action="store_true", help="the default (off-screen); accepted for the plan's spelling")
    run.add_argument("--on-screen", action="store_true", help="show the headed window (default off-screen)")
    run.add_argument("--chrome-arg", action="append", default=[], help="an extra Chrome switch for run_page.py (repeatable)")
    run.add_argument("--hide-gpu-feature", action="append", default=[], help="a WebGPU adapter feature run_page.py hides from "
                     "the page (repeatable)")
    run.add_argument("--init-script", action="append", default=[], help="a script run_page.py runs in the page before the page's "
                     "own (repeatable); a name that is not a file is looked up next to this tool, then in the stage, e.g. fault_createbuffer.js")
    run.add_argument("--trace", action="store_true")
    run.add_argument("--trace-categories", help="Chrome trace categories for --trace (default: run_page's full set; 'lean')")
    run.add_argument("--mem-every", type=float, default=0, help="sample the page's memory every this many seconds")
    run.add_argument("--pull", nargs=2, action="append", default=[], metavar=("OPFS", "DEST"),
                     help="copy an OPFS file (or its /<Project>/Saved/... path) byte for byte to DEST; repeatable")
    run.add_argument("--insights", action="store_true",
                     help="stream Unreal Trace through ws_relay.py's /tcp leg into <load dir>/session.utrace.gz")
    run.add_argument("--trace-server", help="with --insights: <ip>:<port> of a trace server (e.g. 127.0.0.1:1981) instead of the file")
    run.add_argument("--args", default="", help="UE arguments after the fixture's")
    run.add_argument("--query", default="", help="page query, for example sw=0")
    run.add_argument("--expect-tier", default="", choices=["", "forward", "mobile", "deferred", "desktop"],
                     help="fail a load unless the web RHI's tier line names this tier (mobile is forward); off by default")
    run.add_argument("--timeout", type=float, default=0)
    run.add_argument("--port", type=int, default=0, help="default: a free port")
    run.add_argument("--immutable", action="store_true")
    program = sub.add_parser("stage-program")
    program.add_argument("--program", required=True, help="WasmSmoke, WasmRuntimeTest or WebGPUHello")
    program.add_argument("--binaries", default="", help="where the build put it (default: this engine's "
                         "Engine/Platforms/Wasm/Binaries/Wasm)")
    program.add_argument("--out", required=True)
    program.add_argument("--config", default="Development", choices=CONFIGS)
    stamp = sub.add_parser("stamp")
    stamp.add_argument("--stage", required=True)
    stamp.add_argument("--tree", required=True, help="the tree the stage was built from")
    stamp.add_argument("--config", required=True, choices=CONFIGS)
    stamp.add_argument("--note", default="")
    verify = sub.add_parser("verify")
    verify.add_argument("--stage", required=True)
    upgrade = sub.add_parser("upgrade")
    upgrade.add_argument("runs", nargs="+")
    upgrade.add_argument("--fixture", default=None)
    table = sub.add_parser("fixtures")
    table.add_argument("--fixtures", default=None)
    args = parser.parse_args(argv)
    return {"run": cmd_run, "stage-program": cmd_stage_program, "stamp": cmd_stamp, "verify": cmd_verify, "upgrade": cmd_upgrade, "fixtures": cmd_fixtures}[args.command](args)


if __name__ == "__main__":
    sys.exit(main())
