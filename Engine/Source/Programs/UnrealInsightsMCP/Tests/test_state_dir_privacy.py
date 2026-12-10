"""Linux and Mac: the proxy and the daemon only use a state directory that belongs to the user and is closed to
others, and the proxy ignores a state file that others could have written. On Windows the directory's access control
list is not checked, so this test does not run there. Uses /tmp, which belongs to root, as the shared directory; those
sections are skipped when run as root."""
import json
import os
import stat

from common import (EXE, FakeDaemon, Proxy, check, current_build_id, delete_at_exit, delete_file, env_for, fatal,
                    fresh_state, info, kill_server, process_start_time, processes_with, report, require_exe,
                    require_platform, run_exe, running_daemon_of, section, stop_daemons)

require_platform("Linux", "Mac")
require_exe()
build = current_build_id()


def ping(state, conversation):
    """(the ping's response or None, the proxy's stderr, [(pid, process_start_time)] of the daemons the proxy started).
    A proxy that forwarded the ping to the fake listener, which never answers, gets no response within 30 s."""
    p = Proxy(env_for(state, conversation))
    answer = p.rpc(1, "ping", timeout=30)
    # Children of this proxy, so the test's own: anyone of this user may run a daemon in a shared directory.
    daemons = [(pid, process_start_time(pid)) for pid in processes_with("-mcp-daemon", p.proc.pid)]
    p.close(30)
    return answer, "\n".join(p.err), daemons


def daemon_files_in_tmp():
    """{name: (size, modification time)} of the files of this user that a daemon of this build would write in /tmp as
    its state directory. A file left by an earlier run changes when a daemon writes to it; files of other users, who
    can create these names too, do not count."""
    files = {}
    for name in os.listdir("/tmp"):
        if name in ("daemon.log", "daemon.prev.log") or name.startswith(f"daemon-{build}.json"):
            try:
                file_info = os.lstat(os.path.join("/tmp", name))
            except OSError:
                continue
            if stat.S_ISREG(file_info.st_mode) and file_info.st_uid == os.getuid():
                files[name] = (file_info.st_size, file_info.st_mtime_ns)
    return files


def shared_directory_sections():
    """The sections with /tmp as the state directory; skipped, with a line that says why, where /tmp cannot play a
    directory of another user."""
    # The premise. Run as root, /tmp is this user's, and a build that changes the mode of an existing state directory
    # before it checks the owner would make /tmp private for every user.
    if os.stat("/tmp").st_uid == os.getuid():
        info("skipped: the state directory /tmp; it belongs to this user (run as root?), so it cannot play a directory "
             "of another user")
        return

    section("a state directory that another user owns (/tmp) is refused")
    fake = FakeDaemon("welcome", build=build, daemon_token="D" * 64)
    planted = f"/tmp/daemon-{build}.json"
    # Only a daemon of this build that accepted /tmp writes this file. Nothing tells whether an earlier run or another
    # client of this user started it, so it is left running.
    running = running_daemon_of(planted)
    if running:
        fatal(f"a daemon of this build runs with the state directory /tmp (pid {running[0]}), so the build accepted it; "
              "left running: stop it and run again")
    # Left by an earlier run that was killed. Only a file of this user: delete_file leaves anything else alone.
    delete_file(planted)
    # After that removal, which would count as a change.
    before = daemon_files_in_tmp()
    try:
        # Created here, never opened through a link someone else put at this name.
        fd = os.open(planted, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o600)
    except FileExistsError:
        fake.close()
        info(f"skipped: the state directory /tmp; {planted} belongs to another user or is a link (another user runs "
             "this test of the same build?), and this test cannot remove it")
        return
    # Removed below; also if the script does not get there (run_tests.py stopped it, say).
    delete_at_exit(planted)
    daemons = []
    try:
        with os.fdopen(fd, "w") as f:
            json.dump(fake.state(token="T" * 64, daemon_token="D" * 64), f)
        answer, err, daemons = ping("/tmp", "privacy-tmp")
    finally:
        # A build that accepts /tmp may start a daemon there, whose state file replaces the planted one: stop it.
        for pid, started in daemons:
            kill_server(pid, started)
        # Never raises, so it cannot hide what went wrong above; follows no link that someone puts at the name later.
        delete_file(planted)
    check(not fake.received, f"nothing forwarded to the listener of the planted state file ({fake.received[:1]})")
    check(answer is not None and "error" in answer and "must be a directory of this user" in err, "the proxy refused the state directory")
    after = daemon_files_in_tmp()
    changed = sorted(name for name in set(before) | set(after) if before.get(name) != after.get(name))
    check(not changed, f"no daemon files written to /tmp ({changed})")
    fake.close()

    section("the daemon refuses /tmp itself (above, the proxy refused first)")
    before = daemon_files_in_tmp()
    # One that accepted /tmp exits after its startup grace (10 s), or is killed after 30 s.
    daemon = run_exe([EXE, "-mcp-daemon"], env=env_for("/tmp", None), timeout=30)
    err = daemon.stderr.decode(errors="replace")
    check(daemon.returncode == 1 and "must be a directory of this user" in err,
          f"-mcp-daemon with the state directory /tmp exits 1 and says why (exit {daemon.returncode}, stderr {err.strip()[-120:]!r})")
    after = daemon_files_in_tmp()
    changed = sorted(name for name in set(before) | set(after) if before.get(name) != after.get(name))
    check(not changed, f"no daemon files written to /tmp ({changed})")
    # The state file of a killed one, unless a running daemon (another client's) writes the name now.
    if not running_daemon_of(planted):
        delete_file(planted)


shared_directory_sections()

section("a state file that others can open, in a private directory, is ignored")
# A listener of its own, so that what the first section's proxy sent cannot count here.
fake = FakeDaemon("welcome", build=build, daemon_token="D" * 64)
state = fresh_state("privacy_file")
os.makedirs(state, 0o700)
path = os.path.join(state, f"daemon-{build}.json")
with open(path, "w") as f:
    json.dump(fake.state(token="T" * 64, daemon_token="D" * 64), f)
os.chmod(path, 0o666)
answer, err, _ = ping(state, "privacy-file")
check(not fake.received, f"nothing forwarded to the listener of the 0666 state file ({fake.received[:1]})")
check(answer is not None and "result" in answer, f"answered by a real daemon instead ({json.dumps(answer)[:80]})")
fake.close()
stop_daemons(state)

report()
