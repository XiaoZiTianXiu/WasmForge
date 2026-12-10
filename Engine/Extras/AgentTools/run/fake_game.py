"""A stand-in for an engine executable that prints the run markers (markers.py): the native runner's self-test.

  python native_run.py run --exe fake_game.py --fixture boot --out <dir>       (or: python native_run.py selftest)

Reads the harness switches (-UERunFrameLog=, -UERunMarkerLog=, -UERunExitAfterReady=) and its own: -FakeLegacy (the older
marker spellings), -FakeNoExit (no exit switch honoured: the harness must stop it), -FakeSmoke (an Wasm test program's
WEBSMOKE PASS), -FakeCrash (a callstack and exit 3 without UE_RUN DONE), -FakeDone=<code>, -FakeStub, -FakeDialog (a fatal
line, then a hang), -FakeHang (no output, no CPU), -FakeBusy (no output, CPU), -FakeSpeed=<x> (engine seconds per wall second; default 200),
-FakeTier=<forward|deferred|desktop> (the web RHI's tier line).
"""

import json
import random
import sys
import time

args = sys.argv[1:]


def value(name, default=None):
    for a in args:
        if a.lower().startswith(f"-{name.lower()}="):
            return a.split("=", 1)[1]
    return default


def flag(name):
    return any(a.lower() == f"-{name.lower()}" for a in args)


speed = float(value("FakeSpeed", 200))
legacy = flag("FakeLegacy")
rng = random.Random(1)
marker_log = value("UERunMarkerLog")
frame_log = value("UERunFrameLog")
frames = open(frame_log, "w", encoding="utf-8") if frame_log else None
if frames:
    frames.write("frame,t_ms,phase,FrameTime,GameThread,RenderThread,RHIThread,GPU\n")
frame_no = 0
game_ms = 0.0


def emit(text, timed=True):
    line = f"{text} t={round(game_ms)}" if timed else text
    print(f"[2026.11.01-01.00.00:000][{frame_no:3}]LogRun: Display: {line}", flush=True)
    if marker_log:
        with open(marker_log, "a", encoding="utf-8") as f:
            f.write(line + "\n")


def tick(seconds, phase):
    global frame_no, game_ms
    remaining = seconds * 1000
    while remaining > 0:
        ft = 16.7 if rng.random() > 0.01 else 120.0
        frame_no += 1
        game_ms += ft
        remaining -= ft
        if frames:
            frames.write(f"{frame_no},{game_ms:.1f},{phase},{ft:.2f},{ft * 0.6:.2f},{ft * 0.5:.2f},{ft * 0.3:.2f},{ft * 0.7:.2f}\n")
            frames.flush()
    time.sleep(seconds / speed)


def boot(phase):
    emit(f"UE_BOOT {phase} {round(game_ms)}" if legacy else f"UE_RUN BOOT {phase} {round(game_ms)}")


print("LogInit: Display: Running engine for game: UE59WebTest", flush=True)
for phase, cost in (("engine_preinit", 0.8), ("engine_init", 1.5), ("map_loaded", 3.0)):
    game_ms += cost * 1000
    boot(phase)
config = {"build_config": "Development", "platform": "Win64", "rhi": "fake", "map": "/Game/Web/Web_Empty", "switches": {}, "cvars": {}}
emit("UE_RUN CONFIG " + json.dumps(config), timed=False)
fake_tier = value("FakeTier")
if fake_tier:
    platform = {"forward": "SP_WEBGPU_ES3_1", "deferred": "SP_WEBGPU_ES3_1_DEFERRED", "desktop": "SP_WEBGPU_SM5"}.get(fake_tier, "SP_UNKNOWN")
    print(f"[2026.11.01-01.00.00:000][{frame_no:3}]LogWebGPU: Display: WebGPU tier: {fake_tier} (shader platform {platform}; "
          f"asked project default; self-test)", flush=True)
tick(0.5, "loading")
boot("first_frame")
if flag("FakeHang"):
    while True:
        time.sleep(1)
if flag("FakeBusy"):  # no output, but CPU: a long quiet phase (a soak, a shader compile) that is not a hang
    while True:
        sum(i * i for i in range(200000))
if flag("FakeDialog"):
    print("LogWindows: Error: appError called: Fatal error: [self-test] a dialog would show here", flush=True)
    while True:
        time.sleep(1)
if flag("FakeCrash"):
    print("LogWindows: Error: === Critical error: ===", flush=True)
    print("LogWindows: Error: Fatal error: [File:Fake.cpp] [Line: 1] self-test crash", flush=True)
    print("LogWindows: Error: [Callstack] 0x00007ff600000000 UnrealEditor-Fake.dll!FFake::Crash() [Fake.cpp:1]", flush=True)
    sys.exit(3)
if flag("FakeSmoke"):
    print("WEBSMOKE PASS self-test", flush=True)
    emit("UE_RUN DONE 0")
    sys.exit(0)
emit(f"HARNESS READY {round(game_ms)}" if legacy else f"UE_RUN READY {round(game_ms)}")
if flag("FakeStub"):
    emit("UE_RUN STUB FFake::Stubbed")
after = value("UERunExitAfterReady")
if flag("FakeNoExit") or after is None:
    while True:
        tick(1, "play")
tick(float(after), "play")
code = int(value("FakeDone", 0))
print(f"HARNESS EXIT {code}" if legacy else f"LogRun: Display: UE_RUN DONE {code} t={round(game_ms)}", flush=True)
sys.exit(code)
