"""Linux and Mac: the proxy and the daemon create a missing state directory private (0700), and never change one that
exists: one that others can open is refused and keeps its mode. A build that made an existing directory private
before it checked the owner would, run as root, have done that to /tmp. A new directory that the umask leaves without
the user's own access (0300 under umask 0477) is refused too, instead of being reported as private: a check of the
group and other bits alone accepted it, and the state file failed later."""
import os
import stat

from common import EXE, Proxy, check, env_for, fresh_state, report, require_exe, require_platform, run_exe, section, stop_daemons

require_platform("Linux", "Mac")
require_exe()

section("a missing state directory is created private")
state = fresh_state("state_dir_new")
p = Proxy(env_for(state, "state-dir-new"))
answer = p.rpc(1, "ping", timeout=60)
p.close()
check(answer is not None and "result" in answer, f"a daemon answered ({str(answer)[:80]})")
mode = stat.S_IMODE(os.stat(state).st_mode) if os.path.isdir(state) else None
check(mode == 0o700, f"created with mode 0700 (got {oct(mode) if mode is not None else None})")
stop_daemons(state)

section("an existing state directory that others can open is refused, and left as it is")
state = fresh_state("state_dir_open")
os.makedirs(state)
os.chmod(state, 0o755)
p = Proxy(env_for(state, "state-dir-open"))
answer = p.rpc(1, "ping", timeout=60)
p.close(30)
check(answer is not None and answer.get("error", {}).get("code") == -32000
      and any("must be a directory of this user" in line for line in p.err),
      f"the proxy refused it ({str(answer)[:80]}; {p.err[-1:]})")
daemon = run_exe([EXE, "-mcp-daemon"], env=env_for(state, None), timeout=30)
check(daemon.returncode == 1 and b"must be a directory of this user" in daemon.stderr,
      f"the daemon refused it (exit {daemon.returncode})")
mode = stat.S_IMODE(os.stat(state).st_mode)
check(mode == 0o755, f"its mode is still 0755 (got {oct(mode)})")
check(not os.listdir(state), f"nothing was written in it ({sorted(os.listdir(state))})")
# A daemon that a build which accepted it started there.
stop_daemons(state)

section("a new directory that the umask leaves without the user's own access is refused, not reported as private")
# mkdir(0700) under a umask of 0477 gives 0300: a directory its owner cannot read, so the open that would fix its mode
# fails. A build that checked only the group and other bits accepted it, and failed on the state file later.
state = fresh_state("state_dir_umask_daemon")
daemon = run_exe([EXE, "-mcp-daemon"], env=env_for(state, None), timeout=30, umask=0o477)
mode = stat.S_IMODE(os.stat(state).st_mode) if os.path.isdir(state) else None
if mode is not None:
    os.chmod(state, 0o700)  # so that it can be listed and removed
check(daemon.returncode == 1 and b"must be a directory of this user" in daemon.stderr,
      f"the daemon refused the directory it created (exit {daemon.returncode})")
check(mode == 0o300, f"the directory was left as the umask made it, 0300 (got {oct(mode) if mode is not None else None})")
check(not os.listdir(state), f"nothing was written in it ({sorted(os.listdir(state))})")
state = fresh_state("state_dir_umask_proxy")
old_umask = os.umask(0o477)  # inherited by the proxy, and by the daemon a build without the check would start
try:
    p = Proxy(env_for(state, "state-dir-umask"))
finally:
    os.umask(old_umask)
answer = p.rpc(1, "ping", timeout=60)
p.close(30)
mode = stat.S_IMODE(os.stat(state).st_mode) if os.path.isdir(state) else None
if mode is not None:
    os.chmod(state, 0o700)
check(answer is not None and answer.get("error", {}).get("code") == -32000
      and any("must be a directory of this user" in line for line in p.err),
      f"the proxy refused the directory it created ({str(answer)[:80]}; {p.err[-1:]})")
check(mode == 0o300, f"the directory was left as the umask made it, 0300 (got {oct(mode) if mode is not None else None})")
stop_daemons(state)

report()
