"""Request handling details: unsent responses are reported, conversation keys match exactly, and request ids that are
neither strings nor numbers are not tracked by the proxy. The conversation-key check needs UIMCP_TEST_TRACE. Any platform."""
import json
import subprocess
import threading
import time

from common import (EXE, SMALL_TRACE, Proxy, check, env_for, fresh_state, have_trace, info, need, report, require_exe,
                    section, session_info, stop_daemons)

require_exe()

section("single process: a response to a closed stdout is reported")
state = fresh_state("requests_stdout")
p = subprocess.Popen([EXE], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env_for(state, "requests-stdout"))
p.stdout.close()
# stderr is read on a thread, so a server that does not exit cannot block the test.
stderr = []
reader = threading.Thread(target=lambda: stderr.append(p.stderr.read()), daemon=True)
reader.start()
try:
    p.stdin.write(b'{"jsonrpc":"2.0","id":1,"method":"ping"}\n')
    p.stdin.flush()
    time.sleep(1.5)
    p.stdin.close()
    p.wait(30)
except subprocess.TimeoutExpired:
    pass
except OSError as e:
    # A broken pipe: the server exited before it read the request.
    check(False, f"the request was written to the server ({e!r})")
exited = p.poll() is not None
if not exited:
    p.kill()
    p.wait(10)
reader.join(5)
check(exited, "the server exited after stdin EOF")
err = b"".join(stderr).decode(errors="replace")
check("Response not sent" in err, "stderr reports the response that could not be written")

section("conversation keys that differ only in case get separate sessions")
if not have_trace(SMALL_TRACE):
    info("skipped: set UIMCP_TEST_TRACE to a small trace file")
else:
    state = fresh_state("requests_case")
    upper = Proxy(env_for(state, "Case-Conversation"))
    lower = Proxy(env_for(state, "case-conversation"))
    opened = upper.tool_result(1, "trace_open", {"file_path": SMALL_TRACE}, timeout=300)
    check(isinstance(opened, dict) and "error" not in opened, "'Case-Conversation' opened a trace")
    check("No trace loaded" in json.dumps(session_info(lower, 1)), "'case-conversation' sees no trace")
    upper.close()
    lower.close()
    stop_daemons(state)

section("a request id that is neither a string nor a number gets one response")
state = fresh_state("requests_bool_id")
p = Proxy(env_for(state, "requests-bool-id"))
# A proxy without a daemon answers with an error of its own, which would fail the check below for another reason.
need(p.ping_latency(1, timeout=60) is not None, "a daemon answered the proxy's ping")
p.send({"jsonrpc": "2.0", "id": True, "method": "ping"})
time.sleep(2)
p.close()
time.sleep(0.5)
responses = [msg for _, msg in list(p.out.queue)] + p.others
for_true = [m for m in responses if m.get("id") is True]
check(len(for_true) == 1 and "result" in for_true[0],
      f"exactly one response for id true, the daemon's result (got {len(for_true)}: {[json.dumps(m)[:90] for m in for_true]})")
stop_daemons(state)

report()
