"""Round trips through the proxy, and idle CPU of the proxy and the daemon. Prints the numbers; fails only well above
normal (median round trip over 5 ms, idle CPU over 0.2 s in 10 s). Any platform (CPU times need Windows or Linux)."""
import time

from common import (IS_LINUX, IS_WINDOWS, Proxy, check, cpu_seconds, env_for, fatal, fresh_state, info, is_running, need,
                    need_daemon_state, process_start_time, report, require_exe, section, stop_daemons)

require_exe()
state = fresh_state("performance")
p = Proxy(env_for(state, "performance"))
need(p.rpc(0, "ping", timeout=60), "the proxy answered a first ping (daemon cold start)")

section("ping round trips through the proxy")
times = []
for i in range(1, 501):
    t0 = time.perf_counter()
    answer = p.rpc(i, "ping", timeout=10)
    # An error from the proxy (no daemon) is an answer too, but not a round trip to the daemon.
    if answer is None or "result" not in answer:
        fatal(f"ping {i} of 500 answered by the daemon within 10 s (got {str(answer)[:100]})")
    times.append(time.perf_counter() - t0)
times.sort()
# Nearest rank: the 99th percentile of 500 values is the 495th.
info(f"500 pings: median {times[250] * 1000:.2f} ms, p99 {times[494] * 1000:.2f} ms, max {times[-1] * 1000:.2f} ms")
check(times[250] < 0.005, "median round trip under 5 ms")

section("idle CPU over 10 s")
daemon_pid = need_daemon_state(state)["pid"]
started = {pid: need(process_start_time(pid), f"the start time of process {pid}") for pid in (p.proc.pid, daemon_pid)}
time.sleep(2)
before = cpu_seconds(p.proc.pid), cpu_seconds(daemon_pid)
time.sleep(10)
after = cpu_seconds(p.proc.pid), cpu_seconds(daemon_pid)
# A process that exited in the window has no CPU time either: that is a failure, not a platform without CPU times.
check(all(is_running(pid, start) for pid, start in started.items()), "the proxy and the daemon still run after the idle window")
if None not in before + after:
    proxy_cpu, daemon_cpu = after[0] - before[0], after[1] - before[1]
    info(f"proxy {proxy_cpu:.3f} s, daemon {daemon_cpu:.3f} s")
    check(proxy_cpu < 0.2 and daemon_cpu < 0.2, "idle CPU under 0.2 s for each")
elif IS_WINDOWS or IS_LINUX:
    check(False, f"CPU times of the proxy and the daemon read (before {before}, after {after})")
else:
    info("skipped: idle CPU; CPU times are read on Windows and Linux only")
p.close()
stop_daemons(state)

report()
