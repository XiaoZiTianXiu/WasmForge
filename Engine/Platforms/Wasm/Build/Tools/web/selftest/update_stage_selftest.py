"""Self-test of update_stage_binaries.py: a fake project and stage in a temporary folder, no engine, no browser.

  python -I update_stage_selftest.py

Checks: an unchanged build is a no-op; a rebuilt module is copied, its stale .br removed and its wasm-cache.json entry
(size, sha1, no br) rewritten, with every other entry and the file's layout left alone; a second run is a no-op; a built
file of the stage's configuration that the stage does not list is exit 1 and changes nothing, even with another file
rebuilt; other configurations' files (<Game>-Wasm-Shipping.js) are ignored, and a Shipping stage updates only those; a
stage binary the build lacks is exit 1 and changes nothing; a folder with no wasm-cache.json is exit 2 and says to
package it first, and gets no lock file beside it, nor does one that does not exist or a drive root; while another
process holds the stage's lock (stage_lock.py) a run waits for it (stage_lock.WAIT_S), then is exit 3, names the lock
file and changes nothing, also when that process has removed the stage's lists (a restage), and beside a holder that
takes an exclusive lock on the same byte with the operating system's own calls, without stage_lock.py, while a holder
that lets it go within the wait does not refuse it; a failed lock is sorted as UAT sorts it (only a lock another process
holds refuses), and where the lock call fails for another reason (EACCES among them) the tools go on without the lock
and say so; a folder given by its 8.3 short name names its long name's lock file; a lock file is never written (one that
holds another program's data, or a file an open reaches through a link, is left as it was); on Windows a program that
reads the lock file and lets no one write it opens it while a tool holds the lock; UAT's StageLockByte, lock file, lock
errors and wait are stage_lock's. The page's ue-memory64 tag (UE-414177): memory_of reads a module's memory from its
memory import or memory section (shared or not, 32 or 64-bit, with or without a maximum, after a custom section; none for
a module without one, an unknown import kind, a file cut short); UAT writes the same tag text, and UAT's own IsMemory32,
compiled with the engine's dotnet (skipped without one), decides as memory_of on every fixture; a code-only update that
changes the module's memory type rewrites the page to what packaging stages for it (tag dropped or put back byte for
byte), removes index.html.br and says so in its closing line; a page already right is left alone; a stage an earlier tool
left with the old tag is put right; an entry's "memory" value is rewritten for the new module; a module with no memory
found gets no tag; a page whose ue-game names no listed module takes the only one, else is not checked and the closing
line drops "no restage needed".
"""

from __future__ import annotations

import errno
import hashlib
import io
import json
import os
import re
import stat
import subprocess
import sys
import tempfile
from contextlib import redirect_stderr
from pathlib import Path

TOOL = Path(__file__).resolve().parent.parent / "update_stage_binaries.py"
sys.path.insert(0, str(TOOL.parent))
import stage_lock  # noqa: E402


def sha1(data: bytes) -> str:
    return hashlib.sha1(data).hexdigest()


def run(*args: str) -> subprocess.CompletedProcess:
    return subprocess.run([sys.executable, "-I", "-B", str(TOOL), *args], capture_output=True, text=True, timeout=300)


def write_cache(path: Path, entries: list) -> None:
    path.write_text("[\n" + ",\n".join("  " + json.dumps(e) for e in entries) + "\n]\n", encoding="utf-8", newline="\n")


def main() -> int:
    failures = []

    def check(name: str, condition: bool, detail: str = "") -> None:
        print(("PASS " if condition else "FAIL ") + name + ("" if condition else f": {detail}"))
        if not condition:
            failures.append(name)

    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp)
        built = root / "Game" / "Binaries" / "Wasm"
        built.mkdir(parents=True)
        (root / "Game" / "Game.uproject").write_text("{}", encoding="utf-8")
        old_wasm, old_js = b"\0asm old module", b"// old glue"
        (built / "GameGame.wasm").write_bytes(old_wasm)
        (built / "GameGame.js").write_bytes(old_js)
        (built / "GameGame.target").write_text("{}", encoding="utf-8")

        stage = root / "Stage" / "Wasm"
        staged = stage / "Game" / "Binaries" / "Wasm"
        staged.mkdir(parents=True)
        (staged / "GameGame.wasm").write_bytes(old_wasm)
        (staged / "GameGame.wasm.br").write_bytes(b"compressed")
        (staged / "GameGame.js").write_bytes(old_js)
        other = {"url": "Game/Content/Paks/pakchunk0-Wasm.pak", "size": 3, "sha1": "a" * 40, "br": 0}
        entries = [other,
                   {"url": "Game/Binaries/Wasm/GameGame.js", "size": len(old_js), "sha1": sha1(old_js), "br": 5},
                   {"url": "Game/Binaries/Wasm/GameGame.wasm", "size": len(old_wasm), "sha1": sha1(old_wasm), "br": 10}]
        cache = stage / "wasm-cache.json"
        write_cache(cache, entries)
        project = str(root / "Game" / "Game.uproject")

        result = run("--project", project, "--stage", str(stage))
        check("an unchanged build is a no-op", result.returncode == 0 and "already has this build" in result.stdout, result.stdout + result.stderr)
        check("the no-op leaves the stale-candidate .br alone", (staged / "GameGame.wasm.br").exists())

        new_wasm = b"\0asm rebuilt module, longer"
        (built / "GameGame.wasm").write_bytes(new_wasm)
        result = run("--project", project, "--stage", str(stage))
        check("a rebuilt module is copied", result.returncode == 0 and (staged / "GameGame.wasm").read_bytes() == new_wasm, result.stdout + result.stderr)
        check("its stale .br is removed", not (staged / "GameGame.wasm.br").exists())
        after = json.loads(cache.read_text(encoding="utf-8"))
        wasm_entry = next(e for e in after if e["url"].endswith(".wasm"))
        check("its entry has the new size and sha1, and no br",
              wasm_entry == {"url": "Game/Binaries/Wasm/GameGame.wasm", "size": len(new_wasm), "sha1": sha1(new_wasm)}, str(wasm_entry))
        check("other entries are untouched", after[0] == other and after[1] == entries[1], str(after[:2]))
        check("the layout stays one entry per line", cache.read_text(encoding="utf-8").count("\n") == len(after) + 2)

        result = run("--project", project, "--stage", str(stage))
        check("a second run is a no-op", result.returncode == 0 and "already has this build" in result.stdout, result.stdout)

        # a holder that lets the lock go within stage_lock.WAIT_S (as Windows may show a lock a moment after its process ends)
        brief = ("import sys, time\nsys.path.insert(0, sys.argv[1])\nimport stage_lock\n"
                 "with stage_lock.hold(sys.argv[2]):\n    print('held', flush=True)\n    time.sleep(1)\n")
        holder = subprocess.Popen([sys.executable, "-I", "-B", "-c", brief, str(TOOL.parent), str(stage)], stdout=subprocess.PIPE, text=True)
        try:
            said = holder.stdout.readline().strip()
            result = run("--project", project, "--stage", str(stage))
        finally:
            holder.wait()
        check("beside a holder that lets the lock go within the wait, a run waits for it and goes on",
              said == "held" and result.returncode == 0 and "already has this build" in result.stdout,
              f"holder said {said!r}, exit {result.returncode}: {result.stderr}")

        # a holder that takes an exclusive lock on the byte UAT locks (WasmPlatform.Automation.cs HoldFolderLock), with the
        # operating system's own calls and without stage_lock.py (on Windows msvcrt.locking, which calls LockFile)
        uat_like = ("import os, sys, time\n"
                    "fd = os.open(sys.argv[1] + '.lock', os.O_RDWR | os.O_CREAT | getattr(os, 'O_BINARY', 0))\n"
                    "if os.name == 'nt':\n    import msvcrt\n    os.lseek(fd, 1 << 30, 0)\n    msvcrt.locking(fd, msvcrt.LK_NBLCK, 1)\n"
                    "else:\n    import fcntl\n    fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)\n"
                    "print('held', flush=True)\nsys.stdin.read()\n")
        holder = subprocess.Popen([sys.executable, "-I", "-B", "-c", uat_like, str(stage)], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, text=True)
        try:
            said = holder.stdout.readline().strip()
            result = run("--project", project, "--stage", str(stage))
        finally:
            holder.kill()
            holder.wait()
        check("beside a holder of an exclusive OS lock on UAT's byte (no stage_lock.py), a run is exit 3", said == "held" and result.returncode == 3,
              f"holder said {said!r}, exit {result.returncode}: {result.stderr}")

        # a folder where the lock file goes (UAT makes one for an -archive folder at that path): refused, as UAT refuses it
        os.replace(root / "Stage" / "Wasm.lock", root / "Stage" / "Wasm.lock.saved")
        (root / "Stage" / "Wasm.lock").mkdir()
        result = run("--project", project, "--stage", str(stage))
        check("a folder at the lock file's path is refused (exit 3), naming it, and changes nothing",
              result.returncode == 3 and "is a folder" in result.stderr and "remove it" in result.stderr,
              f"exit {result.returncode}: {result.stderr}")
        (root / "Stage" / "Wasm.lock").rmdir()
        os.replace(root / "Stage" / "Wasm.lock.saved", root / "Stage" / "Wasm.lock")

        listed_before = cache.read_text(encoding="utf-8")
        (built / "GameGame.wasm").write_bytes(b"\0asm built while another writer holds the stage")
        with stage_lock.hold(stage):   # this process; the tool runs as another
            result = run("--project", project, "--stage", str(stage))
        check("while another process holds the stage's lock, a run is exit 3, names the lock file and changes nothing",
              result.returncode == 3 and ".lock is held" in result.stderr
              and (staged / "GameGame.wasm").read_bytes() == new_wasm and cache.read_text(encoding="utf-8") == listed_before,
              f"exit {result.returncode}: {result.stderr}")

        listed_before = cache.read_text(encoding="utf-8")
        (built / "GameGame.wasm").write_bytes(b"\0asm a third build")
        (built / "GameGame.worker.js").write_bytes(b"// new file the stage never had")
        result = run("--project", project, "--stage", str(stage))
        check("a built file the stage does not list is exit 1", result.returncode == 1, f"exit {result.returncode}")
        check("that refusal changes nothing: no file copied, the list unchanged",
              (staged / "GameGame.wasm").read_bytes() == new_wasm and cache.read_text(encoding="utf-8") == listed_before)
        (built / "GameGame.worker.js").unlink()

        (built / "GameGame-Wasm-Shipping.wasm").write_bytes(b"\0asm shipping module")
        (built / "GameGame-Wasm-Shipping.js").write_bytes(b"// shipping glue")
        (built / "GameGame-Wasm-Test.js").write_bytes(b"// test glue")
        (built / "GameGame-Wasm-Test.worker.js").write_bytes(b"// test worker")
        result = run("--project", project, "--stage", str(stage))
        after = json.loads(cache.read_text(encoding="utf-8"))
        check("other configurations' built files are ignored", result.returncode == 0
              and (staged / "GameGame.wasm").read_bytes() == b"\0asm a third build", result.stdout + result.stderr)
        check("and are neither copied nor listed", not list(staged.glob("*-Wasm-*")) and len(after) == len(entries), str(after))

        shipping_stage = root / "Stage" / "Shipping"
        shipping_staged = shipping_stage / "Game" / "Binaries" / "Wasm"
        shipping_staged.mkdir(parents=True)
        (shipping_staged / "GameGame-Wasm-Shipping.wasm").write_bytes(b"old")
        (shipping_staged / "GameGame-Wasm-Shipping.js").write_bytes(b"// shipping glue")
        write_cache(shipping_stage / "wasm-cache.json",
                    [{"url": "Game/Binaries/Wasm/GameGame-Wasm-Shipping.js", "size": 16, "sha1": sha1(b"// shipping glue"), "br": 0},
                     {"url": "Game/Binaries/Wasm/GameGame-Wasm-Shipping.wasm", "size": 3, "sha1": sha1(b"old"), "br": 0}])
        result = run("--project", project, "--stage", str(shipping_stage))
        check("a Shipping stage updates only its own files", result.returncode == 0 and "1 file(s) updated" in result.stdout
              and (shipping_staged / "GameGame-Wasm-Shipping.wasm").read_bytes() == b"\0asm shipping module"
              and not (shipping_staged / "GameGame.wasm").exists(), result.stdout + result.stderr)

        listed_before = cache.read_text(encoding="utf-8")
        (built / "GameGame.wasm").write_bytes(b"\0asm a fourth build")
        (built / "GameGame.js").unlink()
        result = run("--project", project, "--stage", str(stage))
        check("a stage binary the build lacks is exit 1", result.returncode == 1, f"exit {result.returncode}")
        check("that refusal changes nothing either",
              (staged / "GameGame.wasm").read_bytes() == b"\0asm a third build" and cache.read_text(encoding="utf-8") == listed_before)

        unpackaged = root / "Stage" / "Unpackaged"
        unpackaged.mkdir()
        result = run("--project", project, "--stage", str(unpackaged))
        check("a folder with no wasm-cache.json is exit 2, says to package it first and gets no lock file",
              result.returncode == 2 and "package it first" in result.stderr and not (root / "Stage" / "Unpackaged.lock").exists(),
              f"exit {result.returncode}: {result.stderr}")
        with stage_lock.hold(unpackaged):   # another command restaging it: no lists, its lock file there
            result = run("--project", project, "--stage", str(unpackaged))
        check("a folder without lists whose lock another process holds is exit 3 and names its lock file (a restage)",
              result.returncode == 3 and ".lock is held" in result.stderr, f"exit {result.returncode}: {result.stderr}")
        gone = root / "Stage" / "Gone"   # a stage UAT's clean stage has removed while it restages it (its lock held)
        with stage_lock.hold(gone):
            result = run("--project", project, "--stage", str(gone))
        check("a stage whose folder is gone while another process holds its lock is exit 3 and names its lock file",
              result.returncode == 3 and ".lock is held" in result.stderr, f"exit {result.returncode}: {result.stderr}")
        locked_stage = root / "Stage" / "ReadOnlyLock"   # a lock file no one can write still locks (opened to read)
        locked_stage.mkdir()
        write_cache(locked_stage / "wasm-cache.json", [])
        read_only = root / "Stage" / "ReadOnlyLock.lock"
        read_only.write_bytes(b"")
        os.chmod(read_only, stat.S_IREAD)
        try:
            with stage_lock.hold(locked_stage):
                result = run("--project", project, "--stage", str(locked_stage))
        finally:
            os.chmod(read_only, stat.S_IREAD | stat.S_IWRITE)
        check("a lock file no one can write still locks: a run beside its holder is exit 3", result.returncode == 3,
              f"exit {result.returncode}: {result.stderr}")
        result = run("--project", project, "--stage", str(root / "Stage" / "Missing"))
        check("a folder that does not exist is exit 2, with no lock file made beside it",
              result.returncode == 2 and not (root / "Stage" / "Missing.lock").exists(), f"exit {result.returncode}: {result.stderr}")
        anchor = Path(Path(os.path.realpath(temp)).anchor)   # a drive root (of the real path: TEMP may be on a subst drive)
        result = run("--project", project, "--stage", str(anchor))
        check("a drive root that is no stage is exit 2 and gets no lock file",
              result.returncode == 2 and not os.path.exists(str(anchor) + ".lock"), f"exit {result.returncode}: {result.stderr}")

        # a failed lock is sorted as UAT sorts it (IsLockConflict): only a lock another process holds refuses; any other
        # failure is a file system that cannot lock, and the tools go on without the lock (EACCES too, which a security
        # policy gives for a lock it denies, and the Linux SMB client for a held one)
        if os.name == "nt":
            import ctypes
            held = [ctypes.WinError(stage_lock.ERROR_LOCK_VIOLATION)]
            others = [ctypes.WinError(code) for code in (1, 21, 50, 167)]   # invalid function, not ready, not supported, lock failed
        else:
            held = [BlockingIOError(errno.EWOULDBLOCK, "held")]
            others = [OSError(errno.ENOLCK, "no locks"), OSError(errno.EINVAL, "invalid"), PermissionError(errno.EACCES, "denied")]
        check("a lock another process holds is sorted as held, every other lock failure as no lock to be had",
              all(stage_lock._is_held(error) for error in held) and not any(stage_lock._is_held(other) for other in others),
              str([*held, *others]))

        def cannot_lock(fd: int) -> None:
            raise others[-1]

        real_lock, went_on, said = stage_lock._lock, False, io.StringIO()
        stage_lock._lock = cannot_lock
        try:
            with redirect_stderr(said), stage_lock.hold(root / "Stage" / "NoLocks"):
                went_on = True
        finally:
            stage_lock._lock = real_lock
        check("where the lock call fails for another reason, the tools go on without the lock and say so",
              went_on and "going on without the lock" in said.getvalue(), said.getvalue())
        # Windows: a folder given by its 8.3 short name names the lock file UAT names for it (.NET's Path.GetFullPath expands
        # short names), so a tool and UAT given that spelling share one lock
        if os.name == "nt":
            import ctypes
            from ctypes import wintypes
            long_dir = root / "Stage" / "LongFolderNameOfAStage"
            long_dir.mkdir()
            get_short = ctypes.WinDLL("kernel32", use_last_error=True).GetShortPathNameW
            get_short.argtypes, get_short.restype = [wintypes.LPCWSTR, wintypes.LPWSTR, wintypes.DWORD], wintypes.DWORD
            buffer = ctypes.create_unicode_buffer(32768)
            short = buffer.value if get_short(str(long_dir), buffer, len(buffer)) else str(long_dir)
            if os.path.basename(short) != long_dir.name:
                check("a folder given by its 8.3 short name names the lock file of its long name, as UAT names it",
                      stage_lock.lock_path(short) == stage_lock.lock_path(long_dir)
                      and stage_lock.lock_path(short).name == long_dir.name + ".lock" and "~" not in str(stage_lock.lock_path(short)),
                      f"{short}: {stage_lock.lock_path(short)} vs {stage_lock.lock_path(long_dir)}")
                taken, expected = stage_lock.stage_path(short), stage_lock.stage_path(long_dir)
                long_dir.rmdir()   # gone, as a restage's clean leaves the stage for a moment
                check("the long name a tool takes once at its start (stage_path) still names that lock file once the folder is gone, "
                      "as the short name then no longer does",
                      taken == expected and stage_lock.lock_path(taken) == stage_lock.lock_path(expected)
                      and stage_lock.lock_path(short) != stage_lock.lock_path(taken),
                      f"{taken} vs {expected}; the short name now names {stage_lock.lock_path(short)}")
            else:
                print(f"SKIP 8.3 short names: this volume makes none ({short})")
        # on Windows the holder's handle is opened to read, so a program that reads the lock file and lets no one write it
        # (a copy of the folder, .NET File.ReadAllBytes) opens it while the lock is held, as UAT's holder allows too
        if os.name == "nt":
            import ctypes
            from ctypes import wintypes
            kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
            kernel32.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p, wintypes.DWORD,
                                             wintypes.DWORD, wintypes.HANDLE]
            kernel32.CreateFileW.restype = ctypes.c_void_p
            kernel32.CloseHandle.argtypes = [ctypes.c_void_p]
            readable, error = False, 0
            with stage_lock.hold(root / "Stage" / "Readable"):
                # GENERIC_READ, FILE_SHARE_READ only, OPEN_EXISTING
                handle = kernel32.CreateFileW(str(root / "Stage" / "Readable.lock"), 0x80000000, 0x1, None, 3, 0, None)
                error = ctypes.get_last_error()
                readable = handle not in (None, ctypes.c_void_p(-1).value)
                if readable:
                    kernel32.CloseHandle(handle)
            check("a program that reads the lock file and lets no one write it opens it while a tool holds the lock",
                  readable, f"error {error}")

        # the lock file is never read or written, only locked: one that holds another program's data is left as it was
        foreign = root / "Stage" / "Foreign"
        foreign.mkdir()
        write_cache(foreign / "wasm-cache.json", [])
        (root / "Stage" / "Foreign.lock").write_bytes(b"another program's data\n")
        with stage_lock.hold(foreign):
            pass
        result = run("--project", project, "--stage", str(foreign))
        check("a lock file is left as it was (here another program's data), by a holder and by a run",
              result.returncode != 3 and (root / "Stage" / "Foreign.lock").read_bytes() == b"another program's data\n"
              and not list((root / "Stage").glob("Foreign.lock.*")), f"exit {result.returncode}: {result.stderr}")
        # an open that reaches another file (a link put at the lock path, which the open follows) leaves that file as it was
        victim = root / "victim.txt"
        victim.write_bytes(b"not a lock file\n")
        raced = root / "Stage" / "Raced"
        (root / "Stage" / "Raced.lock").write_bytes(b"")
        real_open = os.open

        def open_elsewhere(path, *args, **kwargs):
            return real_open(str(victim) if str(path).endswith("Raced.lock") else path, *args, **kwargs)

        os.open = open_elsewhere
        try:
            with stage_lock.hold(raced):
                pass
        finally:
            os.open = real_open
        check("an open that reaches another file than the lock file leaves that file as it was",
              victim.read_bytes() == b"not a lock file\n", repr(victim.read_bytes()))

    memory_checks(check)

    # UAT takes the same lock (WasmPlatform.Automation.cs HoldFolderLock): on Windows both lock one byte of the file
    uat = TOOL.parents[3] / "Source" / "Programs" / "AutomationTool" / "WasmPlatform.Automation.cs"
    if uat.is_file():
        source = uat.read_text(encoding="utf-8")
        found = re.search(r"const long StageLockByte = 1L << (\d+);", source)
        check("UAT's StageLockByte is stage_lock.OFFSET", found is not None and 1 << int(found.group(1)) == stage_lock.OFFSET, str(uat))
        lock_suffix = re.search(r'LockFileOf\(DirectoryReference Folder\) => new FileReference\(\$"\{[^"]*\}(\.[A-Za-z]+)"\);', source)
        check("UAT names the same lock file (LockFileOf, stage_lock.lock_path)", lock_suffix is not None
              and stage_lock.lock_path(Path("Stage")).name == "Stage" + lock_suffix.group(1), str(uat))
        codes = re.search(r"const int ErrorLockViolation = (\d+), EWouldBlockLinux = (\d+), EWouldBlockMac = (\d+);", source)
        own = {"linux": 2, "darwin": 3}.get(sys.platform)
        check("UAT sorts a held lock by the same errors (IsLockConflict, stage_lock._is_held)", codes is not None
              and int(codes.group(1)) == stage_lock.ERROR_LOCK_VIOLATION
              and (own is None or int(codes.group(own)) == errno.EWOULDBLOCK), str(uat))
        waits = re.search(r"const int StageLockWaitMs = (\d+), StageLockWaitStepMs = (\d+);", source)
        check("UAT waits for a held lock as long and as often as the tools (StageLockWaitMs, stage_lock.WAIT_S)", waits is not None
              and int(waits.group(1)) == round(stage_lock.WAIT_S * 1000) and int(waits.group(2)) == round(stage_lock.WAIT_STEP_S * 1000),
              str(uat))
    else:
        print(f"SKIP UAT's StageLockByte and lock file against stage_lock's: no UAT source at {uat}")

    print("ALL PASS" if not failures else f"{len(failures)} FAILED")
    return 1 if failures else 0



# --- the page's ue-memory64 tag (UE-414177) -------------------------------------------------------------------------------

def leb(value: int) -> bytes:
    out = bytearray()
    while True:
        byte = value & 0x7F
        value >>= 7
        out.append(byte | (0x80 if value else 0))
        if not value:
            return bytes(out)


def name(text: str) -> bytes:
    return leb(len(text)) + text.encode()


def section(section_id: int, body: bytes) -> bytes:
    return bytes([section_id]) + leb(len(body)) + body


def limits(flags: int, initial: int, maximum: int | None) -> bytes:
    return bytes([flags]) + leb(initial) + (leb(maximum) if maximum is not None else b"")


def module(memory_import: bytes | None = None, memory_section: bytes | None = None, before: bytes = b"", tail: bytes = b"") -> bytes:
    """A WebAssembly module: a type section, an import section (a function, a global, a table, a tag, then the memory when
    memory_import is given), a memory section when given, then a code section and a custom section after it"""
    imports = [name("env") + name("f") + b"\x00" + leb(0),                       # function
               name("env") + name("g") + b"\x03\x7f\x00",                       # global: i32, immutable
               name("env") + name("t") + b"\x01\x70" + limits(0x01, 1, 10),     # table: funcref, with maximum
               name("env") + name("x") + b"\x04\x00" + leb(0)]                   # tag
    if memory_import is not None:
        imports.append(name("env") + name("memory") + b"\x02" + memory_import)
    out = b"\0asm\x01\x00\x00\x00" + before + section(1, leb(1) + b"\x60\x00\x00") + section(2, leb(len(imports)) + b"".join(imports))
    if memory_section is not None:
        out += section(5, leb(1) + memory_section)
    return out + section(10, leb(0)) + section(0, name("name") + b"after code") + tail


def memory_fixtures() -> dict:
    """Fixture name -> (module bytes, the memory update_stage_binaries.memory_of should read; None: none)"""
    return {
        "import-i32-shared": (module(limits(0x03, 256, 65536)), {"index": "i32", "initial": 256, "maximum": 65536, "shared": True, "source": "import"}),
        "import-i64-shared": (module(limits(0x07, 1024, 262144)), {"index": "i64", "initial": 1024, "maximum": 262144, "shared": True, "source": "import"}),
        "import-i32-nomax": (module(limits(0x00, 17, None)), {"index": "i32", "initial": 17, "maximum": None, "shared": False, "source": "import"}),
        "section-i64": (module(memory_section=limits(0x05, 2, 300)), {"index": "i64", "initial": 2, "maximum": 300, "shared": False, "source": "memory section"}),
        "section-i32-after-custom": (module(memory_section=limits(0x03, 8192, 65536), before=section(0, name("producers") + b"\x00" * 300)),
                                     {"index": "i32", "initial": 8192, "maximum": 65536, "shared": True, "source": "memory section"}),
        "no-memory": (module(), None),
        "unknown-import-kind": (b"\0asm\x01\x00\x00\x00" + section(2, leb(1) + name("env") + name("q") + b"\x09"), None),
        "cut-short": (module(limits(0x03, 256, 65536))[:30], None),
        "not-a-module": (b"\0asm old module", None),
    }


def load_tool():
    import importlib.util
    spec = importlib.util.spec_from_file_location("update_stage_binaries_under_test", TOOL)
    tool = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(tool)
    return tool


def find_dotnet():
    """The engine's dotnet that runs on this host and its major version (None, None without one): one per host OS and CPU"""
    engine = TOOL.parents[5]
    for candidate in sorted(engine.glob("Binaries/ThirdParty/DotNet/*/*/dotnet*")):
        if candidate.name not in ("dotnet", "dotnet.exe"):
            continue
        try:
            ran = subprocess.run([str(candidate), "--version"], capture_output=True, text=True, timeout=120)
        except OSError:
            continue   # another CPU's or OS's
        if ran.returncode == 0 and ran.stdout.strip():
            return str(candidate), ran.stdout.strip().split(".")[0]
    return None, None


def run_uat_reader(uat_source: str, paths: list, work: Path):
    """WasmPlatform.Automation.cs IsMemory32, as it is in UAT's source, compiled with the engine's dotnet and run on each
    path: "True", "False" or "" (null) per path; None (and why) when it cannot be compiled here"""
    start = uat_source.find("static bool? IsMemory32(FileReference Wasm)")
    if start < 0:
        return None, "no IsMemory32 in UAT's source"
    depth, end = 0, uat_source.index("{", start)
    for end in range(end, len(uat_source)):
        depth += {"{": 1, "}": -1}.get(uat_source[end], 0)
        if depth == 0:
            break
    method = uat_source[start:end + 1]
    work.mkdir(parents=True, exist_ok=True)
    dotnet, version = find_dotnet()
    if dotnet is None:
        return None, "no engine dotnet under Engine/Binaries/ThirdParty/DotNet that runs here"
    (work / "UatReader.csproj").write_text(
        '<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><OutputType>Exe</OutputType>'
        f'<TargetFramework>net{version}.0</TargetFramework><Nullable>disable</Nullable><ImplicitUsings>disable</ImplicitUsings>'
        '</PropertyGroup></Project>', encoding="utf-8")
    (work / "Program.cs").write_text(
        "using System; using System.IO;\n"
        "class FileReference { public string FullName; public FileReference(string P) { FullName = P; }\n"
        "  public static FileStream Open(FileReference F, FileMode M, FileAccess A, FileShare S) => new FileStream(F.FullName, M, A, S); }\n"
        "static class Program {\n" + method + "\n"
        "  static void Main(string[] Args) { foreach (string P in Args) { bool? R; try { R = IsMemory32(new FileReference(P)); }"
        " catch (EndOfStreamException) { R = null; } Console.WriteLine(R.HasValue ? R.Value.ToString() : \"\"); } }\n}\n",
        encoding="utf-8")
    env = dict(os.environ, DOTNET_CLI_HOME=str(work), HOME=str(work), DOTNET_NOLOGO="1", DOTNET_CLI_TELEMETRY_OPTOUT="1",
               DOTNET_SKIP_FIRST_TIME_EXPERIENCE="1", MSBUILDDISABLENODEREUSE="1")
    built = subprocess.run([dotnet, "build", "-nologo", "-v", "q", "-o", str(work / "out"), str(work / "UatReader.csproj")],
                           capture_output=True, text=True, env=env, timeout=600)
    if built.returncode != 0:
        return None, "dotnet build failed: " + (built.stdout + built.stderr)[-800:]
    ran = subprocess.run([dotnet, str(work / "out" / "UatReader.dll"), *map(str, paths)], capture_output=True, text=True, env=env, timeout=120)
    if ran.returncode != 0:
        return None, "the reader failed: " + ran.stderr[-800:]
    return ran.stdout.splitlines(), ""


# the tag packaging writes (WasmPlatform.Automation.cs, where it stages index.html), checked against UAT's source below
PACKAGED_TAG = '<meta name="ue-memory64" content="lowered">\n'


def memory_checks(check) -> None:
    tool = load_tool()
    reader = getattr(tool, "memory_of", lambda path: "update_stage_binaries.py has no memory_of")
    fixtures = memory_fixtures()
    uat = TOOL.parents[3] / "Source" / "Programs" / "AutomationTool" / "WasmPlatform.Automation.cs"
    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp)
        paths = []
        for fixture, (data, want) in fixtures.items():
            path = root / (fixture + ".wasm")
            path.write_bytes(data)
            paths.append(path)
            got = reader(str(path))
            check(f"memory_of reads {fixture}", got == want, f"{got} != {want}")

        # bound to UAT's reader: the same bytes give the same tag (IsMemory32 == true: the tag; anything else: none)
        if uat.is_file():
            source = uat.read_text(encoding="utf-8")
            written = re.search(r'Page = Page\.Replace\("</head>", "(.*?)</head>"\);', source)
            uat_tag = written.group(1).replace('\\"', '"').replace("\\n", "\n") if written else None
            check("UAT writes the same ue-memory64 tag text, right before </head> (update_stage_binaries.MEMORY64_TAG)",
                  uat_tag == PACKAGED_TAG == getattr(tool, "MEMORY64_TAG", None) and "IsMemory32(GameWasm) == true" in source,
                  repr(uat_tag))
            results, why = run_uat_reader(source, paths, root / "uat")
            # (only a host without the engine's dotnet skips; a reader that is missing, does not build or fails is a failure)
            if results is None and why.startswith("no engine dotnet"):
                print(f"SKIP UAT's IsMemory32 on the fixtures: {why}")
            elif results is None:
                check("UAT's IsMemory32 builds and runs on the fixtures", False, why)
            else:
                for path, uat_result in zip(paths, results):
                    memory = reader(str(path))
                    ours = "" if memory is None else str(memory["index"] == "i32") if isinstance(memory, dict) else memory
                    check(f"UAT's IsMemory32 and memory_of agree on {path.stem} ({uat_result or 'null'})", ours == uat_result,
                          f"UAT {uat_result!r}, memory_of {ours!r}")
        else:
            print(f"SKIP UAT's tag and reader against the tool's: no UAT source at {uat}")

        # a stage packaged for a 32-bit (lowered) module, then code-only updates that change the link's Memory64 setting
        built = root / "Game" / "Binaries" / "Wasm"
        built.mkdir(parents=True)
        (root / "Game" / "Game.uproject").write_text("{}", encoding="utf-8")
        stage = root / "Stage" / "Wasm"
        staged = stage / "Game" / "Binaries" / "Wasm"
        staged.mkdir(parents=True)
        lowered, wide = fixtures["import-i32-shared"][0], fixtures["import-i64-shared"][0]
        glue = b"// glue"
        for folder in (built, staged):
            (folder / "GameGame.wasm").write_bytes(lowered)
            (folder / "GameGame.js").write_bytes(glue)
        template = ('<html><head><meta charset="utf-8"><meta name="ue-project" content="Game"><meta name="ue-game" content="GameGame">'
                    '\r\n<script src="wasm-loader.js"></script>\n</head><body>caf\u00e9</body></html>\n')
        packaged_lowered = template.replace("</head>", PACKAGED_TAG + "</head>")   # what UAT stages for a lowered module
        page = stage / "index.html"
        page.write_bytes(packaged_lowered.encode("utf-8"))
        (stage / "index.html.br").write_bytes(b"compressed page")
        write_cache(stage / "wasm-cache.json",
                    [{"url": "Game/Binaries/Wasm/GameGame.js", "size": len(glue), "sha1": sha1(glue), "br": 0},
                     {"url": "Game/Binaries/Wasm/GameGame.wasm", "size": len(lowered), "sha1": sha1(lowered), "br": 0,
                      "memory": f"i32 256/65536 {sha1(lowered)}"}])
        project = str(root / "Game" / "Game.uproject")

        result = run("--project", project, "--stage", str(stage))
        check("a page that already matches its module is left alone, with its index.html.br",
              result.returncode == 0 and page.read_bytes() == packaged_lowered.encode() and (stage / "index.html.br").exists()
              and "already has this build" in result.stdout and "rewritten" not in result.stdout, result.stdout + result.stderr)

        (built / "GameGame.wasm").write_bytes(wide)
        result = run("--project", project, "--stage", str(stage))
        entry = json.loads((stage / "wasm-cache.json").read_text(encoding="utf-8"))[1]
        check("a module rebuilt with 64-bit memory drops the page's ue-memory64 tag: the page is then what packaging stages for it",
              result.returncode == 0 and page.read_bytes() == template.encode("utf-8"), result.stdout + result.stderr)
        check("that rewrite removes index.html.br", not (stage / "index.html.br").exists())
        check("the closing line names the page's rewrite and its new state",
              "1 file(s) updated" in result.stdout and "index.html rewritten for it: no ue-memory64 tag (64-bit memory)" in result.stdout
              and "no restage needed" in result.stdout, result.stdout)
        check("the module's \"memory\" value is rewritten for the new module and its sha1",
              entry.get("memory") == f"i64 1024/262144 {sha1(wide)}" and entry["sha1"] == sha1(wide), str(entry))
        check("no .tmp is left beside the page", not list(stage.glob("*.tmp")))

        (stage / "index.html.br").write_bytes(b"compressed page")
        (built / "GameGame.wasm").write_bytes(lowered)
        result = run("--project", project, "--stage", str(stage))
        check("a module rebuilt with 32-bit memory gets the tag back, byte for byte as packaging writes it",
              result.returncode == 0 and page.read_bytes() == packaged_lowered.encode("utf-8")
              and not (stage / "index.html.br").exists() and 'ue-memory64="lowered"' in result.stdout, result.stdout + result.stderr)
        listed = stage / "wasm-cache.json"
        before = (page.read_bytes(), listed.read_bytes(), page.stat().st_mtime_ns, listed.stat().st_mtime_ns, page.stat().st_ino, listed.stat().st_ino)
        result = run("--project", project, "--stage", str(stage))
        after = (page.read_bytes(), listed.read_bytes(), page.stat().st_mtime_ns, listed.stat().st_mtime_ns, page.stat().st_ino, listed.stat().st_ino)
        check("a second run is a no-op that touches neither the page nor the list (same bytes, modification times and files)",
              result.returncode == 0 and "already has this build" in result.stdout and "rewritten" not in result.stdout and after == before, result.stdout)
        if os.name == "posix":
            os.chmod(page, 0o644)
            page.write_bytes(template.encode("utf-8"))
            old_mask = os.umask(0o077)
            try:
                result = run("--project", project, "--stage", str(stage))
            finally:
                os.umask(old_mask)
            check("a rewritten page keeps its mode (0644 under a 077 umask)",
                  result.returncode == 0 and page.read_bytes() == packaged_lowered.encode("utf-8") and (page.stat().st_mode & 0o777) == 0o644,
                  oct(page.stat().st_mode) + " " + result.stdout + result.stderr)

        # a stage an earlier version of this tool updated: new module, sha1 current, the page's tag left from the old one
        page.write_bytes(template.encode("utf-8"))
        (stage / "index.html.br").write_bytes(b"compressed page")
        result = run("--project", project, "--stage", str(stage))
        check("a stage whose module is current but whose page kept the old tag is put right, and says so",
              result.returncode == 0 and page.read_bytes() == packaged_lowered.encode("utf-8") and not (stage / "index.html.br").exists()
              and "the stage already has this build; index.html rewritten for it" in result.stdout, result.stdout + result.stderr)

        # a module whose memory is not found (no memory before the code section): no tag, as IsMemory32 == null gives none
        (built / "GameGame.wasm").write_bytes(fixtures["no-memory"][0])
        result = run("--project", project, "--stage", str(stage))
        entry = json.loads((stage / "wasm-cache.json").read_text(encoding="utf-8"))[1]
        check("a module whose memory is not found leaves the page without the tag and drops the \"memory\" value",
              result.returncode == 0 and page.read_bytes() == template.encode("utf-8") and "memory" not in entry, result.stdout + str(entry))

        # a page whose ue-game names no listed module (a page staged without it uses the project's name): with one listed
        # module that one is read; with two, the tag is not checked and the closing line says so instead of "no restage needed"
        page.write_bytes(template.replace("GameGame", "Other").encode("utf-8"))
        (built / "GameGame.wasm").write_bytes(lowered)
        result = run("--project", project, "--stage", str(stage))
        check("a page whose ue-game names no listed module takes the stage's only module",
              result.returncode == 0 and PACKAGED_TAG + "</head>" in page.read_text(encoding="utf-8"), result.stdout + result.stderr)
        two = stage / "Game" / "Binaries" / "Wasm" / "Second.wasm"
        two.write_bytes(wide)
        (built / "Second.wasm").write_bytes(wide)
        listed = json.loads((stage / "wasm-cache.json").read_text(encoding="utf-8"))
        listed.append({"url": "Game/Binaries/Wasm/Second.wasm", "size": len(wide), "sha1": sha1(wide)})
        write_cache(stage / "wasm-cache.json", listed)
        (built / "GameGame.wasm").write_bytes(wide)
        result = run("--project", project, "--stage", str(stage))
        check("with two listed modules and none named by the page, the tag is not checked and the closing line drops "
              "\"no restage needed\"", result.returncode == 0 and "NOT checked" in result.stdout and "no restage needed" not in result.stdout,
              result.stdout + result.stderr)

if __name__ == "__main__":
    sys.exit(main())
