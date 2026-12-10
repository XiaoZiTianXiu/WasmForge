"""The daemon log is shared by the daemons of every build. A daemon that loses the start race leaves it alone, and a
daemon of another build that rotates it (a log over 8 MB) does not move it away from the daemon writing to it. Any
platform. Copies the executable next to itself for the second build, and deletes the copy afterwards."""
import os
import shutil
import stat
import time

from common import (EXE, IS_WINDOWS, Proxy, check, delete_at_exit, delete_file, env_for, fresh_state, info, report,
                    require_exe, run_exe, section, stop_daemons, wait_until)

require_exe()
state = fresh_state("log_rotation")
LOG, PREV = os.path.join(state, "daemon.log"), os.path.join(state, "daemon.prev.log")
EXE_B = "-rotation-test".join(os.path.splitext(EXE))
# Every proxy started, closed in the finally block before the copy of the executable is deleted.
proxies = []


class Abort(Exception):
    """A failed check that the rest of the script needs. Unlike fatal(), it lets the finally block below delete the
    copy of the executable, and check that, before the summary."""


def copy_exe():
    """The copy of the executable for "another build": its content and its permission bits, writable, so that it can
    be deleted also when EXE is read-only (as Perforce syncs checked-in files). It is in the Binaries folder, so it is
    deleted also if the script does not get to its finally block (run_tests.py stopped it, say). False if the folder
    of the executable cannot take it."""
    # delete_file leaves alone a link or a file of another user at the name, which the copy must not write through.
    if not delete_file(EXE_B) or os.path.lexists(EXE_B):
        check(False, f"{EXE_B}, left by an earlier run, deleted (its daemon may still run; or it is not a regular "
                     "file of this user)")
        raise Abort
    try:
        mode = stat.S_IMODE(os.stat(EXE).st_mode) | stat.S_IWRITE
        # The source opened first, so that the copy's file is always closed. The copy is created here (O_EXCL), never
        # through a link put at the name since the check above.
        with open(EXE, "rb") as source:
            fd = os.open(EXE_B, os.O_WRONLY | os.O_CREAT | os.O_EXCL | getattr(os, "O_BINARY", 0), mode)
            with os.fdopen(fd, "wb") as copy:
                # Only once this script has created the file: one that another run put at the name is that run's.
                delete_at_exit(EXE_B)
                shutil.copyfileobj(source, copy, 16 * 1024 * 1024)
                if not IS_WINDOWS:
                    os.fchmod(copy.fileno(), mode)  # the bits that the umask took
    except FileExistsError:
        check(False, f"{EXE_B} is still free when the copy is made")
        raise Abort
    except OSError as e:
        # A part of the copy, which the finally block below does not delete when there is no copy.
        delete_file(EXE_B)
        info(f"skipped: a daemon of another build, which needs a copy of the executable next to it ({e})")
        return False
    return True


def read(path):
    try:
        with open(path, errors="replace") as f:
            return f.read()
    except OSError:
        return ""


def read_bytes(path):
    try:
        with open(path, "rb") as f:
            return f.read()
    except OSError:
        return b""


def pad_log():
    with open(LOG, "a") as f:
        f.write(("x" * 1023 + "\n") * (9 * 1024))


def size(path):
    return os.path.getsize(path) if os.path.exists(path) else 0


def connect(conversation, exe=EXE):
    """A proxy whose ping was answered; Abort otherwise, since the rotation checks need its daemon."""
    p = Proxy(env_for(state, conversation, grace=5), exe=exe)
    proxies.append(p)
    # A proxy that reaches no daemon answers with an error of its own.
    answer = p.rpc(1, "ping", timeout=60)
    if answer is None or "result" not in answer:
        check(False, f"a ping through a proxy of {os.path.basename(exe)} was answered by a daemon ({str(answer)[:80]}; {'; '.join(p.err[-2:])})")
        raise Abort
    return p


copied = False
try:
    # Stays connected, so that the first daemon runs through both sections.
    connect("rotation-a")

    section("a daemon of the same build that loses the start race leaves the log alone")
    pad_log()
    loser = run_exe([EXE, "-mcp-daemon"], env=env_for(state, "rotation-loser"), timeout=60)
    check(loser.returncode == 0 and "is running; exiting" in read(LOG),
          f"the daemon that lost the start race found the running one and exited 0 (exit {loser.returncode})")
    check(not os.path.exists(PREV) and size(LOG) > 8 * 1024 * 1024,
          f"it did not rotate the log of the running daemon (daemon.log {size(LOG)} bytes, daemon.prev.log {size(PREV)} bytes)")
    pb = connect("rotation-b")
    time.sleep(0.5)
    check(f"pid {pb.proc.pid}] Connected" in read(LOG), "the running daemon's next line is in daemon.log")
    pb.close()

    section("a daemon of another build")
    copied = copy_exe()
    if copied:
        pad_log()
        # Stays connected, so that the other build's daemon runs while the first daemon writes.
        connect("rotation-c", exe=EXE_B)
        time.sleep(0.5)
        check(size(LOG) < 1024 * 1024 and size(PREV) > 8 * 1024 * 1024,
              f"the other build's daemon rotated the log (daemon.log {size(LOG)} bytes, daemon.prev.log {size(PREV)} bytes)")
        pd = connect("rotation-d")
        time.sleep(0.5)
        marker = f"pid {pd.proc.pid}] Connected"
        check(marker in read(LOG), "the first daemon's next line is in daemon.log")
        check(marker not in read(PREV), "and not in daemon.prev.log")
        data = read_bytes(LOG)
        check(0 < len(data) < 1024 * 1024 and bytes([0]) not in data, f"it appended at the end of the emptied log ({len(data)} bytes, no gap)")
except Abort:
    pass
finally:
    for p in proxies:
        p.close()
    # The daemons of both builds. On Windows the copy cannot be deleted while its daemon runs, nor for a moment after the
    # daemon was killed.
    stop_daemons(state)
    if copied:
        check(wait_until(lambda: delete_file(EXE_B) and not os.path.lexists(EXE_B), 15, 0.5), f"the copy {EXE_B} deleted")

report()
