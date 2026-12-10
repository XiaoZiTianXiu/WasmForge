"""Command line: mode selection, the usage text and exit codes, and -abslog=<file>, which every mode takes and removes
before it chooses the mode. No trace file needed. Any platform."""
import os
import subprocess

from common import (EXE, check, env_for, fresh_state, json_lines, kill_at_exit, report, require_exe, run_exe, same_id,
                    section, state_files, stop_daemons)

require_exe()
state = fresh_state("cli_usage")
env = env_for(state, "cli-usage")


def run(*args, stdin=b""):
    """(exit code, stdout, stderr); the exit code is None if the process hung and was killed after 60 s."""
    p = run_exe([EXE, *args], input=stdin, env=env, timeout=60)
    return p.returncode, p.stdout.decode(errors="replace"), p.stderr.decode(errors="replace")


def lists_every_mode(text):
    return all(s in text for s in ("No arguments", "-mcp-proxy", "-mcp-daemon", "<file.utrace> [options]", "-logger=<name>"))


section("help arguments print the usage of every mode")
for arg in ("-help", "--help", "-h", "-?", "-HELP"):
    code, out, err = run(arg)
    check(code == 0 and out == "" and lists_every_mode(err), f"{arg}: exit 0, usage on stderr, nothing on stdout (exit {code})")

section("wrong mode arguments")
for args, label in [(["-mcp-bogus"], "unknown -mcp- mode"), (["-mcp-proxy", "extra"], "-mcp-proxy with another argument"),
                    (["-mcp-daemon", "x"], "-mcp-daemon with another argument")]:
    code, out, err = run(*args)
    check(code == 1 and "expected -mcp-proxy or -mcp-daemon alone" in err and lists_every_mode(err), f"{label}: exit 1, the error, then the usage (exit {code})")
code, _, _ = run("-mcp-proxy-is-not-a-trace.utrace")
check(code == 1, "a first argument starting with -mcp- never reaches the CLI")
# Starts a daemon, so in a state directory of its own; stopped below if it outlives its 1 s grace.
proxy_state = fresh_state("cli_usage_proxy")
p = run_exe([EXE, "-MCP-PROXY"], input=b'{"jsonrpc":"2.0","id":1,"method":"ping"}\n',
            env=env_for(proxy_state, "cli-usage-proxy", grace=1), timeout=60)
# The daemon's result: a proxy that cannot reach a daemon answers with an error of its own.
answers = [m for m in json_lines(p.stdout)[0] if same_id(m.get("id"), 1)]
check(p.returncode == 0 and len(answers) == 1 and "result" in answers[0],
      f"mode arguments are case-insensitive: -MCP-PROXY pinged its daemon (exit {p.returncode}, {answers})")
stop_daemons(proxy_state)

section("-help and -version take no other arguments")
# The CLI would take the option for a trace file.
for args in (["-help", "extra"], ["-h", "x", "y"], ["-version", "extra"], ["--version", "x"]):
    code, out, err = run(*args)
    check(code == 1 and out == "" and f"expected {args[0]} alone" in err and lists_every_mode(err),
          f"{' '.join(args)}: exit 1, the error, then the usage (exit {code})")

section("CLI exit codes")
missing = os.path.join(state, "no_such_file.utrace")
code, _, err = run(missing)
check(code == 2 and not lists_every_mode(err), f"missing trace file: exit 2, no usage (exit {code})")
# A daemon deletes its state file when it exits, but its log stays.
check(not state_files(state) and not os.path.exists(os.path.join(state, "daemon.log")), "no daemon started by these commands")
# One that a regressed build started.
stop_daemons(state)


def engine_log(path):
    """The text of an -abslog file; "" without it."""
    try:
        with open(path, encoding="utf-8-sig", errors="replace") as f:
            return f.read()
    except OSError:
        return ""


def is_complete_engine_log(text):
    # The engine's start lines are written at once; "Log file closed" only once the file was flushed and closed at exit.
    return text.startswith("Log file open") and "Log file closed" in text


PING = b'{"jsonrpc":"2.0","id":1,"method":"ping"}\n'

section("-abslog=<file>: the single-process server writes the engine log to the file")
abslog_state = fresh_state("cli_usage_abslog")
log = os.path.join(abslog_state, "server.log")
p = run_exe([EXE, f"-abslog={log}"], input=PING, env=env_for(abslog_state, "cli-usage-abslog"), timeout=60)
answers = [m for m in json_lines(p.stdout)[0] if same_id(m.get("id"), 1)]
check(p.returncode == 0 and len(answers) == 1 and "result" in answers[0],
      f"the server answers the ping: -abslog is not taken for a mode or a trace (exit {p.returncode}, {answers})")
check(is_complete_engine_log(engine_log(log)), f"the file has the engine log, from 'Log file open' to 'Log file closed' ({log})")

section("-abslog=<file> before a mode that must be alone: the mode is chosen without it")
# The first argument chooses the mode, and -mcp-daemon takes no other argument, so -abslog must be removed before
# both. No proxy connects, so the daemon waits 10 s for one and exits 0.
daemon_state_dir = fresh_state("cli_usage_abslog_daemon")
# The log is in the state directory: create it private first, or the engine creates it for the log with the default
# mode, and the daemon refuses a state directory that others can open (Linux, Mac).
os.makedirs(daemon_state_dir, mode=0o700)
daemon_log = os.path.join(daemon_state_dir, "engine.log")
daemon = subprocess.Popen([EXE, f"-abslog={daemon_log}", "-mcp-daemon"],
                          env=env_for(daemon_state_dir, None, grace=1), stdin=subprocess.DEVNULL,
                          stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
kill_at_exit(daemon.pid)
try:
    _, err = daemon.communicate(timeout=60)
except subprocess.TimeoutExpired:
    daemon.kill()
    _, err = daemon.communicate()
check(daemon.returncode == 0 and b"alone" not in err,
      f"-abslog=<file> -mcp-daemon: exit 0, not the error of a mode with other arguments (exit {daemon.returncode}, "
      f"{err[-100:]!r})")
# The daemon exits through its own shutdown, not the one of the other modes: the file must be closed there too.
check(is_complete_engine_log(engine_log(daemon_log)),
      f"the daemon's file has the engine log, from 'Log file open' to 'Log file closed' ({daemon_log})")
stop_daemons(daemon_state_dir)

report()
