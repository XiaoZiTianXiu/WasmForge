"""The hello exchange authenticates both sides: exact tokens, the daemon token in the welcome, and the hello size and
time limits on both sides (an oversized or endless hello to the daemon, a welcome without an end to the proxy). Any
platform (the memory check needs Windows or Linux)."""
import socket
import time

from common import (IS_LINUX, IS_WINDOWS, FakeDaemon, Proxy, check, daemon_state, env_for, fresh_state, info, need,
                    need_daemon_state, parse_line, peak_working_set_mb, raw_connection, report, require_exe, section,
                    stop_daemons, wait_until, write_state_file)

require_exe()
# The daemon's limit for a hello, and the proxy's for the reply to its hello.
HELLO_SECONDS = 10

section("the token must match exactly")
state_token = state = fresh_state("auth_token")
p = Proxy(env_for(state, "auth-token"))
need(p.rpc(1, "ping"), "proxy answered")
st = need_daemon_state(state)
s, reply = raw_connection(st, "auth-lower", token=st["token"].lower())
s.close()
check(parse_line(reply).get("uimcp") == "rejected", f"hello with the token in lower case rejected (reply: {reply[:80]!r})")
s, reply = raw_connection(st, "auth-exact")
s.close()
welcome = parse_line(reply)
check(welcome.get("uimcp") == "welcome", f"hello with the exact token welcomed (reply: {reply[:80]!r})")
check(welcome.get("daemon_token") == st.get("daemon_token"), "the welcome carries the daemon token of the state file")
build = st["build"]

section("a hello over 64 KB is rejected, also when its newline arrives in the last chunk")
# The daemon closes the connection with part of the hello unread, so the close is a reset, which on Windows can
# discard the reply before it is read. An empty reply is tried again; the daemon must reject explicitly at least once,
# and never welcome: a crash or a reply-less close every time fails.
replies = []
for attempt in range(3):
    s, reply = raw_connection(st, f"auth-big-{attempt}", workspace="w" * (80 * 1024))
    s.close()
    replies.append(reply)
    if reply:
        break
info(f"replies to the 80 KB hello: {[r[:40] for r in replies]}")
kinds = [parse_line(r).get("uimcp") for r in replies]
check("rejected" in kinds and "welcome" not in kinds, f"80 KB hello rejected ({kinds})")

section(f"the {HELLO_SECONDS} s hello limits of the daemon and of the proxy, tested at the same time")
# The two limits are independent, so their waits overlap: a proxy reads a welcome that never ends, one byte every 0.5 s,
# from a listener that plays its daemon, while this script sends the real daemon a hello that never ends, one byte a
# second.
state_drip = fresh_state("auth_drip")
drip = FakeDaemon("drip", build=build)
write_state_file(state_drip, drip.state())
t_drip = time.monotonic()
p_drip = Proxy(env_for(state_drip, "auth-drip"))
p_drip.request(1, "ping")
s = socket.create_connection(("127.0.0.1", st["port"]), timeout=15)
t0 = time.monotonic()
closed_after, reply = None, b""
while closed_after is None and time.monotonic() - t0 < 2 * HELLO_SECONDS:
    try:
        s.sendall(b"x")
        s.settimeout(1.0)
        data = s.recv(4096)
    except socket.timeout:
        continue
    except OSError:
        data = b""
    reply += data
    if not data or reply.endswith(b"\n"):
        closed_after = time.monotonic() - t0
s.close()
check(closed_after is not None and HELLO_SECONDS - 1 <= closed_after < HELLO_SECONDS + 3 and parse_line(reply).get("uimcp") != "welcome",
      f"the daemon closed the hello that never ends after {closed_after if closed_after is None else round(closed_after, 1)} s, "
      f"not welcomed (reply: {reply[:60]!r})")
p.close()
# The listener sees the proxy close the connection; a proxy without the limit would read on for ever. What the proxy
# does next is not checked here.
wait_until(lambda: drip.dropped_at, 2 * HELLO_SECONDS, 0.2)
dropped = round(drip.dropped_at[0] - t_drip, 1) if drip.dropped_at else None
check(any(drip.hellos), "the dripping listener received the proxy's hello")
check(dropped is not None and HELLO_SECONDS - 1 <= dropped < HELLO_SECONDS + 4,
      f"the proxy closed its connection to the welcome that never ends after its limit ({dropped} s after it started)")
drip.close()
p_drip.close()

section("the proxy does not trust a listener that cannot prove it is the daemon")
state_fake = state = fresh_state("auth_fake_listener")
fake = FakeDaemon("welcome", build=build, daemon_token="B" * 64)
# A stale state file whose pid is alive (this test) and whose port now belongs to someone else.
write_state_file(state, fake.state(daemon_token="C" * 64))
p = Proxy(env_for(state, "auth-fake"))
answer = p.rpc(1, "ping", timeout=30)
time.sleep(1)
check(any(fake.hellos), "the fake listener received the proxy's hello")
check(not fake.received, f"no request was forwarded to the fake listener (got {fake.received[:2]})")
check(answer is not None and "result" in answer, "the ping was answered by a real daemon the proxy started")
st = daemon_state(state)
check(st is not None and st["port"] != fake.port, "the state file now names the real daemon")
p.close()
fake.close()
# The daemon token must match exactly: the same token in lower case does not prove anything either.
state_case = state = fresh_state("auth_fake_case")
fake = FakeDaemon("welcome", build=build, daemon_token="c" * 64)
write_state_file(state, fake.state(daemon_token="C" * 64))
p = Proxy(env_for(state, "auth-fake-case"))
answer = p.rpc(1, "ping", timeout=30)
time.sleep(1)
check(any(fake.hellos) and not fake.received and answer is not None and "result" in answer,
      f"a welcome with the daemon token in lower case is not trusted either (forwarded: {fake.received[:1]})")
p.close()
fake.close()

section("a welcome that never ends does not keep the proxy reading")
state_flood = state = fresh_state("auth_flood")
fake = FakeDaemon("flood", build=build, flood_mb=300)
write_state_file(state, fake.state())
p = Proxy(env_for(state, "auth-flood"))
t0 = time.monotonic()
answer = p.rpc(1, "ping", timeout=25)
elapsed = time.monotonic() - t0
# Well before the time limit: the 64 KB limit ended the read. Also where memory cannot be measured (Mac).
check(answer is not None and "result" in answer and elapsed < HELLO_SECONDS - 2,
      f"ping answered by a real daemon before the {HELLO_SECONDS} s limit ({round(elapsed, 1)} s)")
# Otherwise the proxy never read the welcome without an end, and the checks around this one test nothing.
check(any(fake.hellos), "the flooding listener received the proxy's hello")
peak = peak_working_set_mb(p.proc.pid)
if peak is not None:
    check(peak < 200, f"proxy peak working set stayed small ({round(peak)} MB)")
elif IS_WINDOWS or IS_LINUX:
    check(False, f"the proxy's peak working set read (pid {p.proc.pid})")
else:
    info("skipped: the proxy's peak working set; it is read on Windows and Linux only")
fake.close()
p.close()
# The real daemons the proxies started.
stop_daemons(state_token, state_fake, state_case, state_drip, state_flood)

report()
