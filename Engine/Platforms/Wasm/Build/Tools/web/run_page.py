"""Drive one page in Chrome (headed off-screen, or headless) and collect the run markers (the engine's run harness).

Usage:
  python run_page.py --url http://127.0.0.1:8800/index.html [--args "<UE command line>"] [--timeout 300] --out <run folder>
                     [--headed] [--opfs <project>/saved/web/framelog.csv ...] [--stop-after-ready <s>] [--input "T:action;..."]

Waits for `UE_RUN DONE <code>` (or the legacy `HARNESS EXIT <code>`), `HARNESS ABORT <msg>`, a wasm trap, the
--stop-after-ready / --stop-on end, or the timeout (markers: Engine/Extras/AgentTools/run/markers.py). Screenshots on
`HARNESS SHOT <name>`, --input shot= steps and at the end. Headed Chrome opens off-screen (--window-position=-32000,-32000;
--on-screen to see it). Writes console.log, browser.json (Chrome's version and the WebGPU adapter) and result.json v1
(result_v1.py, which keeps the raw keys at the top level and reads <out>/context.json when webrun.py wrote one).
Exit code: the result's exit_code (0 ok, 1 error, 3 crash or abort, 124 timeout: the deadline came before the run's
earliest end, 126 hang: the run ended, then the harness hung until its watchdog, 130 interrupted by Ctrl+C).
"""

from __future__ import annotations

import argparse
import collections
import json
import re
import shutil
import subprocess
import os
import sys
import threading
import time
import urllib.parse
from pathlib import Path

HERE = Path(__file__).resolve().parent


def _core() -> Path:
    """The platform-neutral run core (markers.py, result_v1.py): Engine/Extras/AgentTools/run in the engine, ../run in an
    job bundle, UE_RUN_CORE to override. Scripts may run under `python -I`, so the path is added by hand."""
    engine = HERE.parents[4] if len(HERE.parents) > 4 else HERE
    for candidate in (os.environ.get("UE_RUN_CORE"), HERE.parent / "run", engine / "Extras" / "AgentTools" / "run", HERE):
        if candidate and (Path(candidate) / "markers.py").is_file():
            return Path(candidate)
    raise SystemExit("run_page: no markers.py (set UE_RUN_CORE to Engine/Extras/AgentTools/run)")


sys.path.insert(0, str(HERE))
sys.path.insert(0, str(_core()))
import markers as M  # noqa: E402

# PROBE_CHROME names Chrome for a run off Windows (cloud runners set it); otherwise the platform's usual install
CHROME = os.environ.get("PROBE_CHROME") or (
    r"C:\Program Files\Google\Chrome\Application\chrome.exe" if os.name == "nt"
    else "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome" if sys.platform == "darwin"
    else "/usr/bin/google-chrome")
STATUS_MAX_BYTES = 4096  # serve.py's /__ue/inflight answer is about 80 bytes


def read_status(url: str, limit_s: float) -> dict | None:
    """serve.py's in-flight counts ({"in_flight", "started", "ended", "peak"}), or None when no whole answer came within
    limit_s seconds in all (serve.http_get: one deadline over resolution, connect, send and every read; no proxy, no
    redirect), the status was not 200, or the body is not the counts."""
    try:
        import serve
        answer = serve.http_get(url, limit_s, STATUS_MAX_BYTES)
        if answer is None or answer[0] != 200:
            return None
        status = json.loads(answer[1])
    except Exception:  # never an error for the settle wait: no counts this time
        return None
    if not isinstance(status, dict) or not all(type(status.get(key)) is int for key in ("in_flight", "started", "ended")):
        return None
    return status


def settle_poll(status: dict | None, log_stamp, sw_lines: int) -> tuple[bool, tuple]:
    """One poll of the settle wait: (busy, activity). busy: responses are in flight, or the counts could not be read, so
    the wait goes on (--settle-max bounds it). activity: what must stay the same for --settle-s: the byte log's size and
    time, the service worker's message count and the server's begun and ended counts."""
    busy = status["in_flight"] > 0 if status is not None else True
    return busy, (log_stamp, sw_lines, (status["started"], status["ended"]) if status is not None else None)


# One page-side memory sample. performance.memory is the main thread's JS heap; the wasm memory is the
# module's buffer when the build exports HEAP8, else the memory WASM_MEMORY_JS saw the page create (no export or link flag
# needed), else the game's HEAP_PEAK line; measureUserAgentSpecificMemory (cross-origin isolated pages only; Chrome measures it at the next GC unless
# --enable-blink-features=ForceEagerMeasureMemory) resolves later, so each sample starts one and reports the last result.
MEM_JS = """() => {
  const m = performance.memory || {};
  const mod = window.Module || {};
  // Read only data properties: an assertions build defines HEAP8 and others as getters that abort() the game when they are
  // not exported
  const plain = (name) => { const d = Object.getOwnPropertyDescriptor(mod, name); return d && 'value' in d ? d.value : null; };
  const heap = plain('HEAP8'), memory = plain('wasmMemory');
  const buf = (heap && heap.buffer) || (memory && memory.buffer);
  const seen = (window.__harnessWasmMemories || []).map(w => w.buffer.byteLength);
  const out = {js_used: m.usedJSHeapSize ?? null, js_total: m.totalJSHeapSize ?? null,
               wasm: buf ? buf.byteLength : (seen.length ? Math.max(...seen) : null),
               ua: window.__harnessUaMemory || null};
  if (window.crossOriginIsolated && performance.measureUserAgentSpecificMemory && !window.__harnessUaPending) {
    window.__harnessUaPending = true;
    performance.measureUserAgentSpecificMemory().then(r => {
      // per agent: a shared wasm memory counts once in every agent that maps it (the main window and each pthread worker)
      const parts = r.breakdown.filter(b => b.bytes >= 1048576).map(b => ({mb: Math.round(b.bytes / 1048576), types: b.types.join('+'),
        scope: b.attribution.map(a => a.scope || '?').join('+')}));
      window.__harnessUaMemory = {mb: Math.round(r.bytes / 1048576), parts, at: performance.now()};
    }).catch(e => { window.__harnessUaMemory = {error: String(e)}; }).finally(() => { window.__harnessUaPending = false; });
  }
  return out;
}"""
# --input exec=<console command>: hands the command to the page's window.ueExec once it exists (true ends the wait).
# EXEC_TIMEOUT_S bounds each step (and the run's deadline does too). The page checks the same deadline (wall clock, same
# machine), so a call that only gets to run after the step gave up, once a busy main thread frees, does not send the
# command late.
EXEC_JS = "a => Date.now() <= a.until && typeof window.ueExec === 'function' && (window.ueExec(a.command), true)"
EXEC_TIMEOUT_S = 5.0
# --input mouse=<dx>,<dy>[,<n>]: n mousemove events (default 1), each with movementX/Y = dx,dy, on the pointer-lock element
# (document.pointerLockElement) or, unlocked, on the element under the pointer, whose position then moves by dx,dy (kept in
# the viewport) as a real mouse's does; locked it stays where the lock was taken, as Chrome keeps it. A relative move that
# Playwright's mouse (CDP Input.dispatchMouseEvent: absolute positions only) cannot give under pointer lock: with Xvfb, Chrome
# computes a locked CDP move's movementX/Y against its own cursor warps (hundreds of pixels). The events are the page's own
# (isTrusted false), which the engine's listeners do not check. Returns the lock state and where the pointer is.
MOUSE_JS = """([dx, dy, n, x, y]) => { const locked = document.pointerLockElement; let px = x, py = y, target = null;
  for (let i = 0; i < n; i++) {
    if (!locked) { px = Math.max(0, Math.min(innerWidth - 1, px + dx)); py = Math.max(0, Math.min(innerHeight - 1, py + dy)); }
    target = locked || document.elementFromPoint(px, py) || document.body;
    target.dispatchEvent(new MouseEvent('mousemove', { bubbles: true, cancelable: true, composed: true, view: window,
      clientX: px, clientY: py, screenX: px, screenY: py, movementX: dx, movementY: dy }));
  }
  return { locked: !!locked, x: px, y: py, target: target ? (target.id || target.tagName) : null }; }"""
# --input unlock=1: the page ends pointer lock (document.exitPointerLock()) as the browser does on Escape, which a CDP key
# press does not do (the browser keeps Escape for itself only for a key from the OS); the page's lock-loss watch sees a lock
# the game did not end
UNLOCK_JS = """() => { const was = !!document.pointerLockElement; if (was) document.exitPointerLock(); return { was_locked: was }; }"""
PROBE_SETTLE_S = 3.0  # how long a checked probe waits for the canvas to follow a resize before it fails the run
# probe=<label>: the canvas's drawing buffer against its CSS box and the scale the page sized it with (wasm-loader.js
# Module.canvasScale; for a page that does not publish it, the template's rule min(devicePixelRatio, ue-max-dpr meta, default 1)),
# after a viewport=<W>x<H> step (a phone turned to landscape, a browser window resized). probe=<label>! also checks it, once the
# page reported READY (the engine handles a turn at its first message pump, before READY): a buffer that is not the size the
# page and the engine give it (Math.max(1, Math.round(CSS size x scale)), the engine's test for a usable Module.canvasScale) ends
# the run as an abort (exit 3)
PROBE_JS = """() => { const c = document.getElementById('canvas'); const page = window.Module ? Module.canvasScale : undefined;
  const usable = typeof page === 'number' && isFinite(page) && page > 0;
  const meta = document.querySelector('meta[name="ue-max-dpr"]');
  const s = usable ? page : Math.min(window.devicePixelRatio || 1, Number(meta && meta.content) || 1);
  return { inner: [innerWidth, innerHeight], dpr: devicePixelRatio, scale: s, scale_from: usable ? 'page' : 'rule',
    canvas: c ? [c.width, c.height] : null, css: c ? [c.clientWidth, c.clientHeight] : null,
    want: c ? [Math.max(1, Math.round(c.clientWidth * s)), Math.max(1, Math.round(c.clientHeight * s))] : null }; }"""


def probe_mismatch(probe: dict) -> str:
    """Why a probe's drawing buffer is not its CSS box at the page's scale, or "" when it is."""
    canvas, css, want = probe.get("canvas"), probe.get("css"), probe.get("want")
    if not canvas or not want:
        return "no canvas"
    return "" if canvas == want else f"drawing buffer {canvas[0]}x{canvas[1]}, want {want[0]}x{want[1]} (CSS {css[0]}x{css[1]} x {probe.get('scale')})"

# bounded_evaluate: page.evaluate has no timeout, so a page whose main thread is busy (a streaming hold, a GC, a long
# pipeline compile) hung the harness until its watchdog. This runs FN(arg) (sync or async) in the page and polls for its
# JSON result through wait_for_function, whose timeout Playwright's driver enforces whatever the page does. The result
# comes back as a string, a primitive the driver keeps, so reading it does not go back to the page. The page starts the
# call only before the deadline (wall clock, same machine).
PAGE_CALL_JS = """a => {
  const calls = window.__harnessCalls || (window.__harnessCalls = {});
  if (!(a.id in calls)) {
    if (Date.now() > a.until) return false;
    calls[a.id] = null;
    Promise.resolve().then(() => (FN)(a.arg)).then(
      v => { calls[a.id] = JSON.stringify({ok: v === undefined ? null : v}); },
      e => { calls[a.id] = JSON.stringify({error: String(e && e.message || e)}); });
  }
  const done = calls[a.id];
  if (done === null) return false;
  delete calls[a.id];
  return done;
}"""
_page_calls = iter(range(1, 1 << 62))


def opfs_target(out: Path, name) -> Path | None:
    """Where a file the page reported from its OPFS is written: inside <out>/opfs only. The names come back from the page's own
    JavaScript, which a measured page (a deployed host, a third-party script) can replace, so an absolute path, a drive or a
    '..' that leaves the folder is refused (None)"""
    root = (out / "opfs").resolve()
    rel = str(name).replace("\\", "/").strip("/")
    if not rel or ":" in rel:
        return None
    target = (root / rel).resolve()
    return target if target != root and root in target.parents else None


def bounded_evaluate(page, expression: str, arg=None, timeout_s: float = 5.0):
    """page.evaluate(expression, arg) for a function expression, bounded by timeout_s: raises TimeoutError (Playwright's)
    when the page does not answer in time, or RuntimeError when the function threw; the value goes through JSON."""
    timeout_s = max(0.5, timeout_s)
    handle = page.wait_for_function(PAGE_CALL_JS.replace("FN", expression, 1),
                                    arg={"id": f"c{next(_page_calls)}", "arg": arg, "until": time.time() * 1000 + timeout_s * 1000 - 250},
                                    timeout=timeout_s * 1000, polling=50)
    result = json.loads(handle.json_value())
    if "error" in result:
        raise RuntimeError(result["error"])
    return result["ok"]

# Init script (every run; it only keeps references): keep every WebAssembly.Memory the page makes (a threaded build creates its shared memory in
# JS) or gets from an instance's exports, so MEM_JS can read the linear memory's size without the build exporting HEAP8 or
# wasmMemory. A Proxy keeps instanceof and the prototype; the module itself is not changed.
WASM_MEMORY_JS = """(() => {
  const W = window.WebAssembly;
  if (!W || window.__harnessWasmMemories) return;
  const seen = window.__harnessWasmMemories = [];
  const keep = (m) => { if (m instanceof W.Memory && !seen.includes(m)) seen.push(m); return m; };
  const fromInstance = (r) => { const i = r && (r.instance || r); try { keep(i && i.exports && i.exports.memory); } catch (e) {} return r; };
  W.Memory = new Proxy(W.Memory, {construct: (t, a, n) => keep(Reflect.construct(t, a, n))});
  W.Instance = new Proxy(W.Instance, {construct: (t, a, n) => fromInstance(Reflect.construct(t, a, n))});
  for (const name of ['instantiate', 'instantiateStreaming']) {
    const f = W[name];
    if (f) W[name] = function (...a) { return f.apply(this, a).then(fromInstance); };
  }
})();"""
MARKER = M.LIVE  # UE_RUN READY/DONE/ERROR/BOOT and the legacy and page lines the run loop acts on
DONE_KINDS = ("UE_RUN DONE", "HARNESS EXIT")
READY_KINDS = ("UE_RUN READY", "HARNESS READY", "LOADING_READY")

# What result.json v1 names as the browser: the full version and the adapter this page gets (the game's own is the same
# default adapter). Run before the game or after it ends: a running game blocks evaluate.
BROWSER_INFO_JS = """async () => {
  const out = {userAgent: navigator.userAgent, hardwareConcurrency: navigator.hardwareConcurrency};
  try { out.uaData = await navigator.userAgentData.getHighEntropyValues(['fullVersionList', 'platform', 'platformVersion', 'architecture']); }
  catch (e) { out.uaData = String(e); }
  try {
    const adapter = navigator.gpu ? await navigator.gpu.requestAdapter() : null;
    const info = adapter ? (adapter.info || (adapter.requestAdapterInfo ? await adapter.requestAdapterInfo() : {})) : null;
    out.adapter = info ? {vendor: info.vendor, architecture: info.architecture, device: info.device, description: info.description,
                          isFallbackAdapter: adapter.isFallbackAdapter || info.isFallbackAdapter || false} : null;
  } catch (e) { out.adapter = String(e); }
  return out;
}"""

OPFS_LIST_JS = """async () => {
  const out = [];
  async function walk(dir, prefix) {
    for await (const [name, handle] of dir.entries()) {
      if (handle.kind === 'directory') { await walk(handle, prefix + name + '/'); }
      else { out.push(prefix + name + ' ' + (await handle.getFile()).size); }
    }
  }
  await walk(await navigator.storage.getDirectory(), '');
  return out;
}"""

# The page's OPFS images (screenshots the engine wrote), base64: at most OPFS_IMAGE_COUNT, each at most OPFS_IMAGE_BYTES, all at most
# OPFS_IMAGES_BYTES (a page that writes without bound must not make the harness hold it all); a skipped image is null
OPFS_IMAGE_BYTES, OPFS_IMAGES_BYTES, OPFS_IMAGE_COUNT = 32 << 20, 256 << 20, 200
OPFS_IMAGES_JS = """async (limits) => {
  const out = {};
  let total = 0, count = 0;
  async function walk(dir, prefix) {
    for await (const [name, handle] of dir.entries()) {
      if (handle.kind === 'directory') { await walk(handle, prefix + name + '/'); }
      else if (/[.](png|jpg)$/i.test(name)) {
        const file = await handle.getFile();
        if (count >= limits[2] || file.size > limits[0] || total + file.size > limits[1]) { out[prefix + name] = null; continue; }
        count++;
        total += file.size;
        const bytes = new Uint8Array(await file.arrayBuffer());
        let text = '';
        for (let i = 0; i < bytes.length; i += 32768) { text += String.fromCharCode.apply(null, bytes.subarray(i, i + 32768)); }
        out[prefix + name] = btoa(text);
      }
    }
  }
  await walk(await navigator.storage.getDirectory(), '');
  return out;
}"""

# --opfs text files and --pull files: one larger than these is not read (null; console.log says so)
OPFS_TEXT_BYTES, OPFS_PULL_BYTES = 256 << 20, 1 << 30
OPFS_READ_JS = """async ([paths, limit]) => {
  const out = {};
  const root = await navigator.storage.getDirectory();
  for (const p of paths) {
    try {
      let dir = root; const parts = p.split('/').filter(Boolean); const name = parts.pop();
      for (const part of parts) dir = await dir.getDirectoryHandle(part);
      const file = await (await dir.getFileHandle(name)).getFile();
      if (file.size > limit) { out[p] = null; console.log('HARNESS OPFS ' + p + ' not read: ' + file.size + ' bytes'); continue; }
      out[p] = await file.text();
    } catch (e) { out[p] = null; }
  }
  return out;
}"""

# Binary files (base64) for --pull, such as audio captures
OPFS_PULL_JS = """async ([paths, limit]) => {
  const out = {};
  const root = await navigator.storage.getDirectory();
  for (const p of paths) {
    try {
      let dir = root; const parts = p.split('/').filter(Boolean); const name = parts.pop();
      for (const part of parts) dir = await dir.getDirectoryHandle(part);
      const file = await (await dir.getFileHandle(name)).getFile();
      if (file.size > limit) { out[p] = null; continue; }
      const bytes = new Uint8Array(await file.arrayBuffer());
      let text = '';
      for (let i = 0; i < bytes.length; i += 32768) { text += String.fromCharCode.apply(null, bytes.subarray(i, i + 32768)); }
      out[p] = btoa(text);
    } catch (e) { out[p] = null; }
  }
  return out;
}"""

# A synthetic standard gamepad in slot 0 for --pad-id. --input's pad=b<n>:<value> sets button n, pad=a<n>:<value> axis n
# (browser convention: right and down positive), pad=off disconnects it. navigator.getGamepads() then returns it like a real pad.
# pad=cycle:<s> runs a 12 s cycle in the page until <s> seconds after the step, then disconnects the pad: left stick forward
# 0-3 s, right stick right 4-7 s, right trigger 8-11 s, a View tap at 11.0-11.3 s. The cycle needs no timing against the game:
# UE's log can reach the console tens of seconds late, so a step anchored on a log line may fire after the run.
# --hide-gpu-feature: the adapter's feature set without the hidden names, and requestDevice without them, so the page and the
# engine see the adapter as one that lacks them (a phone GPU's texture formats on a desktop or software adapter)
HIDE_GPU_FEATURES_JS = """(hidden) => {
  if (typeof GPUAdapter === 'undefined') return;
  const features = Object.getOwnPropertyDescriptor(GPUAdapter.prototype, 'features');
  Object.defineProperty(GPUAdapter.prototype, 'features', { configurable: true, get() {
    return new Set([...features.get.call(this)].filter((f) => !hidden.includes(f)));
  } });
  const requestDevice = GPUAdapter.prototype.requestDevice;
  GPUAdapter.prototype.requestDevice = function (desc) {
    const d = Object.assign({}, desc || {});
    if (d.requiredFeatures) d.requiredFeatures = [...d.requiredFeatures].filter((f) => !hidden.includes(f));
    return requestDevice.call(this, d);
  };
  console.log('HARNESS hidden GPU features: ' + hidden.join(', '));
}"""


FAKE_PAD_JS = """(id) => {
  const pad = { id, index: 0, connected: true, mapping: 'standard', timestamp: 0, axes: [0, 0, 0, 0],
    buttons: Array.from({ length: 18 }, () => ({ pressed: false, touched: false, value: 0 })) };
  const button = (index, value) => { pad.buttons[index] = { pressed: value > 0.5, touched: value > 0, value }; };
  window.__harnessPad = {
    set(kind, index, value) {
      if (kind === 'off') { pad.connected = false; }
      else if (kind === 'a') { pad.axes[index] = value; }
      else if (kind === 'cycle') { cycle = { start: performance.now(), end: value }; }
      else { button(index, value); }
      pad.timestamp = performance.now();
    }
  };
  // The cycle's state is worked out on each read: a page timer can run only every few seconds in the harness.
  let cycle = null;
  const update = () => {
    if (!cycle) return;
    const t = (performance.now() - cycle.start) / 1000, phase = t % 12;
    if (t > cycle.end) { pad.connected = false; cycle = null; return; }
    pad.axes[1] = phase < 3 ? -1 : 0;
    pad.axes[2] = phase >= 4 && phase < 7 ? 1 : 0;
    button(7, phase >= 8 && phase < 11 ? 1 : 0);
    button(8, phase >= 11 && phase < 11.3 ? 1 : 0);
    pad.timestamp = performance.now();
  };
  navigator.getGamepads = () => { update(); return [pad.connected ? pad : null, null, null, null]; };
}"""

# --touch: Chrome emulates a touch screen (DevTools touch emulation: navigator.maxTouchPoints, a coarse primary pointer and
# touch events), so the page sees a phone or tablet and the engine shows its touch interface. --input's touch= steps then
# touch the page: touch=<id>:start:<x>,<y>, touch=<id>:move:<x>,<y> and touch=<id>:end, with <id> a small integer naming one
# finger (several fingers may be down at once) and x, y in CSS pixels of the 1920x1080 viewport. TOUCH_SEND_JS dispatches
# the TouchEvent on the element under the finger's first point, with every finger still down in touches, inside a bounded
# page call: a busy page skips the step (logged) instead of holding the step loop, which a DevTools input event (it waits
# for the page) could. TOUCH_COUNT_JS counts the touch events the page receives (a passive listener), so each step's console
# line shows whether it arrived.
TOUCH_SEND_JS = """a => {
  const state = window.__harnessTouch || (window.__harnessTouch = { down: new Map() });
  const at = (target, id, x, y) => new Touch({ identifier: id, target, clientX: x, clientY: y, pageX: x, pageY: y,
    screenX: x, screenY: y, radiusX: 8, radiusY: 8, force: 1 });
  const send = (type, finger) => finger.target.dispatchEvent(new TouchEvent(type, {
    bubbles: true, cancelable: true, composed: true, touches: [...state.down.values()].map(f => f.touch),
    changedTouches: [finger.touch],
    targetTouches: [...state.down.values()].filter(f => f.target === finger.target).map(f => f.touch) }));
  let finger = state.down.get(a.id);
  let note = '';
  if (a.phase === 'start') {
    if (finger) {  // an earlier contact of this finger id whose end never arrived: end it before the new one
      state.down.delete(a.id);
      send('touchend', finger);
      note = 'ended an earlier contact of this finger first; ';
    }
    const target = document.elementFromPoint(a.x, a.y) || document.getElementById('canvas') || document.body;
    finger = { target, touch: at(target, a.id, a.x, a.y) };
    state.down.set(a.id, finger);
    send('touchstart', finger);
  } else if (!finger) {
    return { error: 'finger ' + a.id + ' is not down' };
  } else if (a.phase === 'move') {
    finger.touch = at(finger.target, a.id, a.x, a.y);
    send('touchmove', finger);
  } else {
    state.down.delete(a.id);
    send('touchend', finger);
  }
  return { counts: window.__harnessTouches || null, down: [...state.down.keys()], note };
}"""
TOUCH_RELEASE_ALL_JS = """() => {
  const state = window.__harnessTouch;
  if (!state) return [];
  const ids = [...state.down.keys()];
  for (const id of ids) {
    const finger = state.down.get(id);
    state.down.delete(id);
    finger.target.dispatchEvent(new TouchEvent('touchend', { bubbles: true, cancelable: true, composed: true,
      touches: [...state.down.values()].map(f => f.touch), changedTouches: [finger.touch],
      targetTouches: [...state.down.values()].filter(f => f.target === finger.target).map(f => f.touch) }));
  }
  return ids;
}"""
TOUCH_COUNT_JS = """(() => {
  const counts = window.__harnessTouches = { start: 0, move: 0, end: 0 };
  for (const [type, key] of [['touchstart', 'start'], ['touchmove', 'move'], ['touchend', 'end'], ['touchcancel', 'end']]) {
    window.addEventListener(type, () => { counts[key]++; }, { capture: true, passive: true });
  }
})()"""
TOUCH_STATE_JS = ("() => ({maxTouchPoints: navigator.maxTouchPoints, coarse: matchMedia('(pointer: coarse)').matches, "
                  "touches: window.__harnessTouches || null})")


def parse_touch(value: str) -> dict:
    """touch=<id>:start:<x>,<y> | <id>:move:<x>,<y> | <id>:end, checked in full before anything is sent."""
    finger, _, rest = value.partition(":")
    phase, _, where = rest.partition(":")
    if phase not in ("start", "move", "end"):
        raise ValueError(f"unknown phase {phase!r}")
    step = {"id": int(finger), "phase": phase, "x": 0.0, "y": 0.0}
    if phase != "end":
        x, y = (float(v) for v in where.split(","))
        step.update(x=x, y=y)
    elif where:
        raise ValueError("touch=<id>:end takes no point")
    return step


def kill_profile_processes(profile: Path) -> None:
    """On a timeout, kill only Chrome processes whose command line holds this run's profile folder."""
    if os.name != "nt":  # Linux: no PowerShell
        subprocess.run(["pkill", "-f", str(profile)], check=False, capture_output=True)
        return
    needle = str(profile).replace("'", "''")
    script = ("Get-CimInstance Win32_Process -Filter \"Name='chrome.exe'\" | Where-Object { $_.CommandLine -like '*"
              + needle + "*' } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }")
    subprocess.run(["powershell", "-NoProfile", "-Command", script], check=False, capture_output=True)


class BoundedLines:
    """console.log's lines, bounded (ISEC-11867): each line at most MAX_LINE characters; the first HEAD_CHARS characters of
    lines are kept, then only the last TAIL_LINES lines, with one line in between that says how many were left out. Markers are
    read from every line as it arrives (on_console), so only console.log loses the middle of a page that logs without bound.
    Thread-safe: the watchdog may write console.log while the run's thread appends."""
    MAX_LINE, HEAD_CHARS, TAIL_LINES = 64 << 10, 128 << 20, 20000

    def __init__(self):
        self.head: list[str] = []
        self.tail = collections.deque(maxlen=self.TAIL_LINES)
        self.chars = 0
        self.dropped = 0
        self.lock = threading.Lock()

    def append(self, line: str) -> None:
        # one console message of many lines: each is bounded on its own, so a long one keeps the rest. Walked in place, and each
        # line copied only up to MAX_LINE, so a huge message is never split into copies of itself
        start = 0
        while True:
            end = line.find("\n", start)
            stop = len(line) if end < 0 else end
            over = stop - start - self.MAX_LINE
            self._keep(line[start:min(stop, start + self.MAX_LINE)] + (f" [harness: {over} more characters not kept]" if over > 0 else ""))
            if end < 0:
                return
            start = end + 1

    def _keep(self, line: str) -> None:
        with self.lock:
            if self.chars + len(line) <= self.HEAD_CHARS and not self.tail:
                self.head.append(line)
                self.chars += len(line)
                return
            if len(self.tail) == self.tail.maxlen:
                self.dropped += 1
            self.tail.append(line)

    def __iter__(self):
        with self.lock:
            lines = list(self.head)
            if self.dropped:
                lines.append(f"[harness] console.log: {self.dropped} lines left out here (over {self.HEAD_CHARS >> 20} MB of "
                             f"console text; the last {self.TAIL_LINES} lines follow)")
            lines += list(self.tail)
        return iter(lines)


def build_url(url: str, ue_args: str | None, harness: bool) -> str:
    parts = urllib.parse.urlsplit(url)
    query = urllib.parse.parse_qsl(parts.query, keep_blank_values=True)
    if ue_args is not None:
        query.append(("args", ue_args))
    if harness:
        query.append(("harness", "1"))
    return urllib.parse.urlunsplit(parts._replace(query=urllib.parse.urlencode(query, quote_via=urllib.parse.quote)))


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--url", required=True)
    parser.add_argument("--args", dest="ue_args", default=None)
    parser.add_argument("--timeout", type=float, default=300)
    parser.add_argument("--out", required=True)
    parser.add_argument("--opfs", nargs="*", default=[], help="OPFS paths to read back at the end")
    parser.add_argument("--no-harness", action="store_true")
    parser.add_argument("--headed", action="store_true")
    parser.add_argument("--on-screen", action="store_true", help="headed Chrome on the desktop (default: off-screen at "
                        "-32000,-32000, so nothing shows on the desktop)")
    parser.add_argument("--stop-after-ready", type=float, default=0.0, help="end the run (as stopped, not failed) this many "
                        "seconds after the first READY marker: the fixture's exit for builds without an exit switch")
    parser.add_argument("--chrome", default=CHROME)
    parser.add_argument("--cdp-trace", type=float, default=0, help="A DevTools trace of the page (CPU samples of the page "
                        "and its workers) for this many seconds from the navigation, into <out>/trace.json")
    parser.add_argument("--trace-file", help="a DevTools trace of the whole browser from before the navigation to the end of "
                        "the run, ended by the harness and streamed to this file before Chrome closes (E1, 2026-10-31: "
                        "--trace-startup files were cut off by the close and unreadable)")
    parser.add_argument("--trace-categories", default="-*,toplevel,gpu,gpu.service,blink,v8,devtools.timeline,"
                        "disabled-by-default-devtools.timeline,disabled-by-default-v8.cpu_profiler")
    parser.add_argument("--hide-gpu-feature", action="append", default=[], help="a WebGPU adapter feature the page does not "
                        "see and cannot request (repeatable), e.g. texture-compression-bc to run an ASTC stage as on a phone's GPU "
                        "in an adapter that has both (SwiftShader)")
    parser.add_argument("--chrome-arg", action="append", default=[], help="An extra Chrome switch (repeatable), e.g. "
                        "--trace-startup=... for a CPU profile of the start-up")
    parser.add_argument("--keep-profile", action="store_true", help="reuse <out>/profile (second-visit cache tests)")
    parser.add_argument("--pull", action="append", default=[], metavar="OPFS=DEST",
                        help="copy an OPFS file byte for byte to DEST")
    parser.add_argument("--hardware-concurrency", type=int, default=0, help="report this navigator.hardwareConcurrency to the page "
                        "(webrun.py --cpus: the CPU-limited proxy, with the process affinity)")
    parser.add_argument("--video", action="store_true", help="record the page from navigation into <out>/video/*.webm "
                        "(Playwright record_video_dir, 1920x1080; it costs frame time, so no timing from such runs)")
    parser.add_argument("--settle-log", default="", help="after the run, keep the browser open until this server log "
                        "(serve.py --log-json), its status page (--settle-status) and the service worker are quiet, so the "
                        "service worker finishes caching (cold load of a pair)")
    parser.add_argument("--settle-status", default="", help="with --settle-log (required with it): the server's status page "
                        "(serve.py's http://<host>:<port>/__ue/inflight); the wait needs no response in flight there, and an "
                        "unread count counts as busy")
    parser.add_argument("--settle-s", type=float, default=5.0)
    parser.add_argument("--settle-max", type=float, default=180.0)
    parser.add_argument("--stop-on", default="", help="end the run (as stopped, not failed) --stop-delay s after the first "
                        "console line matching this regex, for pages without UE_RUN DONE")
    parser.add_argument("--stop-delay", type=float, default=2.0)
    parser.add_argument("--input-anchor", default="", help="count --input times from the first console line containing this "
                        "text (for example WEBTEST SLATE) instead of the page load; READY = the first READY marker of any spelling")
    parser.add_argument("--pad-id", default="", help="add a synthetic standard gamepad with this Gamepad.id, driven by "
                        "--input pad= steps")
    parser.add_argument("--mem-every", type=float, default=0.0, help="every this many seconds, log a HARNESS MEM line (JS heap, "
                        "wasm memory, measureUserAgentSpecificMemory by type) to console.log and mem.jsonl")
    parser.add_argument("--user-agent", default="", help="the browser's User-Agent everywhere (page, Workers, requests), e.g. "
                        "an iPhone Safari string so the page and the device-profile selector take the iOS paths")
    parser.add_argument("--viewport", default="1920x1080", help="the page's viewport in CSS pixels, WxH (e.g. 852x393)")
    parser.add_argument("--dpr", type=float, default=0.0, help="the page's devicePixelRatio (default: the browser's)")
    parser.add_argument("--init-script", action="append", default=[], help="a script file run in the page before its own "
                        "scripts (repeatable), e.g. one that hides adapter features to test the page's texture-set refusal")
    parser.add_argument("--input", default="", help="timed input steps, 'T:action;...' with T in seconds after load and action "
                        "key=<Key>, down=<Key>, up=<Key>, move=<x>,<y>, click=<x>,<y>, mouse=<dx>,<dy>[,<n>] (n mousemove events with movementX/Y dx,dy: on the pointer-lock element while locked, else on the element under the pointer, which moves by dx,dy), unlock=1 (the page ends pointer lock, as the browser does on Escape), wheel=<dy>, shot=<name>, reload=hard|soft, or stop=1 (end the run after the shots before it) (P5.6), "
                        "exec=<console command> (runs it through the page's window.ueExec, one command per game frame; "
                        "not in Shipping builds; the command cannot contain ';'; unlike console keys typed with key= steps, it "
                        "also runs while the game blocks input, for example during a loading screen that outlasts READY; "
                        "waits up to 5 s for the page; console.log records the step, the engine's 'WasmPage: exec <command>' "
                        "line when it runs and the command's reply, such as a console variable's value, or 'Command not "
                        "recognized: <command>' when nothing handles it; the start-up values are in the UE_RUN CONFIG line "
                        "(cvars_changed)), "
                        "pad=b<n>:<value>, pad=a<n>:<value>, pad=cycle:<seconds> or pad=off with --pad-id, "
                        "touch=<id>:start:<x>,<y>, touch=<id>:move:<x>,<y> or touch=<id>:end with --touch, "
                        "viewport=<W>x<H> (resizes the page's viewport, as a phone turned or a browser window resized), "
                        "probe=<label> (logs the canvas's drawing buffer, CSS size and the page's canvas scale; probe=<label>! "
                        "also ends the run as an abort when the buffer is not the CSS size at that scale)")
    parser.add_argument("--disable-cache", action="store_true", help="disable the browser's cache through CDP before the "
                        "navigation (Network.enable + Network.setCacheDisabled, as Playwright's HAR recording and cold-load "
                        "tests do); the service worker and its Cache Storage stay on")
    parser.add_argument("--touch", action="store_true", help="emulate a touch screen (a phone or tablet: maxTouchPoints, "
                        "a coarse pointer, touch events) and log what the page sees; drive it with --input touch= steps")
    args = parser.parse_args(argv)
    if bool(args.settle_log) != bool(args.settle_status) or (
            args.settle_status and urllib.parse.urlsplit(args.settle_status).scheme not in ("http", "https")):
        # the byte log alone cannot see a response before its last byte (the cut cold downloads): both, or neither
        parser.error("--settle-log and --settle-status go together; --settle-status is an http(s) URL")

    from playwright.sync_api import sync_playwright

    out = Path(args.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    profile = out / "profile"
    if profile.exists() and not args.keep_profile:
        shutil.rmtree(profile, ignore_errors=True)
    console_lines = BoundedLines()
    markers: list[dict] = []
    MAX_MARKERS = 100000   # markers kept for result.json (a page printing marker lines without bound); the rest are counted
    state = {"exit": None, "abort": None, "webgpu_errors": 0, "sw_lines": 0, "ini_held": None}
    shots: list[str] = []
    started = time.monotonic()
    browser_info = {}
    pulled: dict[str, str | None] = {}

    deadline = started + args.timeout
    # When the run ended: each end is stamped at the moment it happened (ends: how -> time.monotonic() instant; a DONE or
    # an abort line at the page's own time of the console message, a renderer crash or a harness abort when seen, a stop=1
    # step at its due time) and a --stop-after-ready / --stop-on instant (state["stop_at"]) once reached. The earliest end
    # reached decides: the run timed out only when the deadline came before it, and no input step starts after it.
    ends: dict[str, float] = {}
    END_NAMES = {"done": "DONE", "abort": "an abort", "crash": "a renderer crash", "stop": "a stop"}

    def stamp_end(how: str, at: float | None = None) -> None:
        now = time.monotonic()
        at = now if at is None else min(at, now)
        if how not in ends or at < ends[how]:
            ends[how] = at

    def run_end(now: float | None = None) -> tuple[str, float] | None:
        """(how, instant) of the run's earliest end reached by now, or None while the run goes on."""
        now = time.monotonic() if now is None else now
        found = [(at, how) for how, at in list(ends.items()) if at <= now]
        if state.get("stop_at") is not None and state["stop_at"] <= now:
            found.append((state["stop_at"], "stop"))
        return (min(found)[1], min(found)[0]) if found else None

    def timed_out_by(now: float | None = None) -> bool:
        """The deadline came before the run's earliest end (or passed with no end)."""
        now = time.monotonic() if now is None else now
        end = run_end(now)
        return now > deadline if end is None else end[1] > deadline

    def set_abort(reason: str, at: float | None = None) -> None:
        if state["abort"] is None:
            state["abort"] = reason
            stamp_end("abort", at)

    # One writer for the run's last files (console.log, result.json): the main thread at its end, the watchdog or the
    # Ctrl+C handler, whichever claims the slot first. The winner signals once result.json is written; a loser writes
    # nothing (the watchdog waits for the signal up to 5 s, then exits with the winner's code).
    final = {"owner": None, "code": None}
    final_lock = threading.Lock()
    final_written = threading.Event()

    def claim(owner: str) -> bool:
        with final_lock:
            if final["owner"] is None:
                final["owner"] = owner
                return True
            return final["owner"] == owner

    def raw_result(**keys) -> dict:
        return {"url": url, "page_args": page_args, "exit": state["exit"], "abort": state["abort"], "timed_out": False,
                "stopped": bool(state.get("stopped")), "webgpu_errors": state["webgpu_errors"], "markers": list(markers),
                "timings": {"wall_s": round(time.monotonic() - started, 3)}, **keys}

    def write_last(raw: dict, console_tail: str, fallback_code: int) -> int:
        """The claimed slot's files: console.log, then result.json (v1 built when it can be); returns the exit code."""
        code = fallback_code
        try:
            (out / "console.log").write_text("\n".join(list(console_lines)) + "\n" + console_tail, encoding="utf-8")
        except Exception:
            pass
        try:
            # the raw keys first: a caller can build v1 from them even if this process dies next
            (out / "result.json").write_text(json.dumps(raw, indent=1), encoding="utf-8")
            import result_v1
            raw = result_v1.build(out, raw=raw)
            code = int(raw.get("exit_code", code))
            (out / "result.json").write_text(json.dumps(raw, indent=1), encoding="utf-8")
        except Exception:
            pass
        final["code"] = code
        final_written.set()
        return code

    def write_provisional(raw: dict) -> None:
        """A raw result.json while the run goes on, only while no writer has claimed the slot (the lock keeps a claim
        from landing in the middle of it)."""
        with final_lock:
            if final["owner"] is None:
                try:
                    (out / "result.json").write_text(json.dumps(raw, indent=1), encoding="utf-8")
                except Exception:
                    pass

    # A hard limit the page cannot block: a frozen page can hang a Playwright call forever, and the run then holds its heavy
    # lock slot. At timeout + 60 s, kill this run's Chrome and exit: 124 (timeout) when the deadline came before the run
    # ended, else 126 (hang: the run ended before its deadline, then the harness hung).
    def watchdog():
        end = run_end()
        hung = end is not None and end[1] <= deadline
        if not claim("watchdog"):  # the main thread or the Ctrl+C handler writes the files: exit with their code
            final_written.wait(5)
            kill_profile_processes(profile)
            os._exit(final["code"] if final["code"] is not None else M.EXIT_HANG if hung else M.EXIT_TIMEOUT)
        if hung:
            stalled = f"the harness hung after the run ended (run ended by {END_NAMES[end[0]]})"
            print(f"run_page: watchdog: {stalled}, {grace:.0f} s after start; killing this run's Chrome", flush=True)
            raw = raw_result(stalled=stalled, stopped=end[0] == "stop", note="killed by the run_page watchdog")
        else:
            print(f"run_page: watchdog: no result {grace:.0f} s after start; killing this run's Chrome", flush=True)
            raw = raw_result(timed_out=True, stopped=False, note="killed by the run_page watchdog")
        code = write_last(raw, "[harness] killed by the watchdog\n", M.EXIT_HANG if hung else M.EXIT_TIMEOUT)
        kill_profile_processes(profile)
        os._exit(code)

    grace = args.timeout + 60 + (240 if args.trace_file else 0)  # ending and copying a trace takes up to ~3 min
    guard = threading.Timer(grace, watchdog)
    guard.daemon = True
    guard.start()
    url = build_url(args.url, args.ue_args, not args.no_harness)
    # every ?args= the page gets: --args and any already in --url (markers.excused_errors: the run's own arguments)
    page_args = " ".join(v for k, v in urllib.parse.parse_qsl(urllib.parse.urlsplit(url).query, keep_blank_values=True)
                         if k == "args")

    with sync_playwright() as pw:
        context_launched = {"done": False}

        vw, vh = (int(x) for x in args.viewport.lower().split("x"))

        def launch():
            return pw.chromium.launch_persistent_context(
                str(profile), executable_path=args.chrome, headless=not args.headed,
                args=["--enable-unsafe-webgpu", "--disable-background-timer-throttling", "--disable-renderer-backgrounding",
                      "--disable-backgrounding-occluded-windows", "--autoplay-policy=no-user-gesture-required",
                  # PROBE_CHROME_FEATURES joins the one --enable-features (a second copy of the switch would win over the
                  # first); PROBE_CHROME_ARGS adds switches such as --use-angle=vulkan (on Linux)
                  "--enable-features=" + ",".join(filter(None, ["SharedArrayBuffer", os.environ.get("PROBE_CHROME_FEATURES", "")])),
                  *os.environ.get("PROBE_CHROME_ARGS", "").split(), *args.chrome_arg,
                  # Headless: name the new headless mode explicitly (--headless=new). Without it the page got no WebGPU
                  # adapter on a Linux cloud host (a measured run: WEB_COMPAT "keeps WebGPU off on Linux") while a headless check with it got the L4
                  *([] if args.headed else ["--headless=new"]),
                  *(["--window-position=-32000,-32000"] if args.headed and not args.on_screen else [])],
                viewport={"width": vw, "height": vh},
                **({"user_agent": args.user_agent} if args.user_agent else {}),
                **({"device_scale_factor": args.dpr} if args.dpr else {}),
                **({"record_video_dir": str(out / "video"), "record_video_size": {"width": 1920, "height": 1080}}
                   if args.video and not context_launched["done"] else {}))

        context = launch()
        context_launched["done"] = True  # a relaunch (OPFS read after a stop) records no video
        page = context.pages[0] if context.pages else context.new_page()
        pending_shots: list[str] = []
        trace = {"cdp": None, "events": [], "done": False, "until": None}
        if args.cdp_trace:
            cdp = context.new_cdp_session(page)
            cdp.on("Tracing.dataCollected", lambda params: trace["events"].extend(params.get("value", [])))
            cdp.on("Tracing.tracingComplete", lambda params: trace.update(done=True))
            cdp.send("Tracing.start", {"transferMode": "ReportEvents", "traceConfig": {"includedCategories": [
                "v8", "v8.execute", "disabled-by-default-v8.cpu_profiler", "devtools.timeline", "blink.user_timing"]}})
            trace["cdp"] = cdp
            trace["until"] = time.monotonic() + args.cdp_trace
        full = {"cdp": None, "stream": None, "done": False}  # --trace-file
        if args.trace_file:
            full_cdp = context.new_cdp_session(page)
            full_cdp.on("Tracing.tracingComplete", lambda params: full.update(done=True, stream=params.get("stream")))
            categories = args.trace_categories.split(",")
            full_cdp.send("Tracing.start", {"transferMode": "ReturnAsStream", "streamFormat": "json", "traceConfig": {
                "recordMode": "recordUntilFull", "traceBufferSizeInKb": 1024 * 1024,
                "includedCategories": [c for c in categories if not c.startswith("-")],
                "excludedCategories": [c[1:] for c in categories if c.startswith("-")]}})
            full["cdp"] = full_cdp

        def finish_trace():
            """End --trace-file's trace and copy its stream to the file while Chrome still runs; Tracing is handled by the
            browser process, so this works with a renderer the game keeps busy."""
            if full["cdp"] is None:
                return
            cdp, full["cdp"] = full["cdp"], None
            begin = time.monotonic()
            try:
                cdp.send("Tracing.end")
                while not full["done"] and time.monotonic() - begin < 180:
                    page.wait_for_timeout(200) if not page.is_closed() else time.sleep(0.2)
                if not full["stream"]:
                    console_lines.append("[harness] trace: no stream after Tracing.end (180 s)")
                    return
                size = 0
                with open(args.trace_file, "wb") as handle:
                    while True:
                        chunk = cdp.send("IO.read", {"handle": full["stream"], "size": 8 << 20})
                        data = chunk.get("data") or ""
                        data = __import__("base64").b64decode(data) if chunk.get("base64Encoded") else data.encode("utf-8")
                        handle.write(data)
                        size += len(data)
                        if chunk.get("eof"):
                            break
                cdp.send("IO.close", {"handle": full["stream"]})
                console_lines.append(f"[harness] trace: {size / 1e6:.1f} MB to {args.trace_file} in "
                                     f"{time.monotonic() - begin:.1f} s")
            except Exception as error:
                console_lines.append(f"[harness] trace failed: {str(error).splitlines()[0]}")

        anchor = {"t": None}

        def on_console(message):
            text = message.text
            stamp = time.monotonic() - started
            # the page's own time of the message (epoch ms), so a DONE or an abort is stamped when the page printed it, not
            # when a blocked harness call let the event through
            try:  # (never before the run started: a missing or zero stamp is read as when it is seen)
                sent = float(message.timestamp) / 1000
                said = max(started, time.monotonic() - max(0.0, time.time() - sent)) if sent > 0 else None
            except Exception:  # no timestamp (an older Playwright): when it is seen
                said = None
            if args.stop_on and state.get("stop_at") is None and re.search(args.stop_on, text):
                state["stop_at"] = time.monotonic() + args.stop_delay
            if args.input_anchor and args.input_anchor != "READY" and anchor["t"] is None and args.input_anchor in text:
                anchor["t"] = time.monotonic()
            console_lines.append(f"[{stamp:9.3f}] {message.type}: {text}")
            if text.startswith("SW "):
                state["sw_lines"] += 1  # the page prints each service worker line as a whole message (the settle wait)
            if state["ini_held"] is not None and ("UE_RUN CONFIG" in text or "UE_RUN BOOT" in text):
                hit = M.parse(text, None)
                if hit and (M.is_engine_config(hit[0]) or (hit[0]["kind"] == "BOOT" and hit[0]["fields"][:1] == ["page"])):
                    # the engine's CONFIG (or a new page load) after the held error decides, as result.json decides it
                    excused = M.excused_errors(M.parse(state["ini_held"][2] + "\n" + text, None), page_args)
                    if not (excused and excused[0]):
                        set_abort(state["ini_held"][0])
                    state["ini_held"] = None
            for line in text.splitlines():
                match = MARKER.search(line)
                if not match:
                    continue
                kind, rest = match.group(1), match.group(2).strip()
                if len(markers) < MAX_MARKERS:
                    markers.append({"t": round(stamp, 3), "kind": kind, "text": rest[:4096]})
                else:
                    state["markers_dropped"] = state.get("markers_dropped", 0) + 1
                if kind in READY_KINDS and state.get("ready_at") is None:
                    state["ready_at"] = time.monotonic()
                    if args.input_anchor == "READY" and anchor["t"] is None:
                        anchor["t"] = state["ready_at"]
                    if args.stop_after_ready and state.get("stop_at") is None:
                        state["stop_at"] = time.monotonic() + args.stop_after_ready
                if kind in DONE_KINDS:
                    try:
                        state["exit"] = int(rest.split()[0])
                    except (ValueError, IndexError):
                        state["exit"] = 1
                    stamp_end("done", said)
                elif kind == "HARNESS ABORT":
                    if state["abort"] is None:
                        set_abort(rest, said)
                    else:
                        state["abort"] = rest  # the page's own abort line names the run's abort, as before
                elif kind == "UE_RUN ERROR" and M.ignored_ini(M.split_t(rest)[0]) and state["ini_held"] is None:
                    # the build prints its command line (UE_RUN CONFIG) right after: if only the page's frame cap explains
                    # it, this is a note (markers.excused_errors, as result.json decides), else the run aborts then
                    state["ini_held"] = (rest, time.monotonic(), line)
                elif kind == "UE_RUN ERROR" and state["abort"] is None:
                    # markers.py: a run-ending or run-failing error (e.g. the page could not load the game), so the
                    # run ends now as an abort instead of waiting for the timeout
                    set_abort(rest, said)
                elif kind == "WEBGPU ERROR":
                    state["webgpu_errors"] += 1
                elif kind == "HARNESS SHOT":
                    pending_shots.append(rest.split()[0] if rest else f"shot{len(shots)}")

        if args.hardware_concurrency:
            page.add_init_script(f"Object.defineProperty(Navigator.prototype, 'hardwareConcurrency', "
                                 f"{{get: () => {int(args.hardware_concurrency)}}});")
        if args.pad_id:
            page.add_init_script(f"({FAKE_PAD_JS})({json.dumps(args.pad_id)})")
        touch = {"on": args.touch}  # the page keeps every finger (TOUCH_SEND_JS); the harness keeps none
        if args.touch:
            # Browser side, before the page exists: no page call, so it cannot wait on a busy page
            context.new_cdp_session(page).send("Emulation.setTouchEmulationEnabled", {"enabled": True, "maxTouchPoints": 10})
            page.add_init_script(TOUCH_COUNT_JS)

        def send_touch(step: dict, budget: float) -> str:
            """One touch step through the bounded page call; raises on a busy page or a refused step."""
            result = bounded_evaluate(page, TOUCH_SEND_JS, step, budget)
            if result.get("error"):
                raise ValueError(result["error"])
            seen = result.get("counts") or {}
            return f"{result.get('note') or ''}page touch events start/move/end: {seen.get('start')}/{seen.get('move')}/{seen.get('end')}"

        if args.hide_gpu_feature:
            page.add_init_script(f"({HIDE_GPU_FEATURES_JS})({json.dumps(args.hide_gpu_feature)})")
        page.add_init_script(WASM_MEMORY_JS)
        if not args.no_harness:
            # the page's diagnostic switches (?harness=1, ?saved=, ?swranges=) count on a Test or Shipping page only for the
            # harness's own runs (index.html ueDiagnostics, WasmStartup.cpp): a link alone cannot turn them on
            page.add_init_script("window.__ueHarnessRun = true;")
        for script in args.init_script:
            page.add_init_script(Path(script).read_text())
        page.on("console", on_console)
        def on_page_error(error):
            console_lines.append(f"[pageerror] {error} {getattr(error, 'stack', '')}")
            # A wasm trap in any thread (null function, unreachable, out of bounds) kills the game thread while the page
            # and audio run on: end the run now instead of at the timeout
            # Playwright's str(error) is only the message ("null function"); the RuntimeError name is in the stack
            text = f"{getattr(error, 'name', '')} {error} {getattr(error, 'stack', '') or ''}"
            if state["abort"] is None and ("RuntimeError" in text or ".wasm:wasm-function[" in text):
                set_abort(f"wasm trap: {str(error).splitlines()[0][:200]}")

        page.on("pageerror", on_page_error)

        def on_crash(_page):
            # the renderer died (Chrome's "Aw, Snap"): the run ends now as an abort, with its result, instead of an exception
            # from the next page call
            state["crashed"] = True
            stamp_end("crash")
            console_lines.append(f"[{time.monotonic() - started:9.3f}] [harness] HARNESS ABORT the page's renderer crashed")
            set_abort("the page's renderer crashed")

        page.on("crash", on_crash)
        if args.disable_cache:
            # the session stays attached for the run: the override ends with the session that set it
            cache_cdp = context.new_cdp_session(page)
            cache_cdp.send("Network.enable")
            cache_cdp.send("Network.setCacheDisabled", {"cacheDisabled": True})
            console_lines.append("[harness] the browser's cache is disabled (CDP Network.setCacheDisabled)")
        timed_out = False
        harness, opfs, opfs_listing = {}, {}, []  # what the result reads, also when the run ends early below
        try:
            try:
                page.goto(url, wait_until="load", timeout=60000)
            except Exception:
                if not state.get("crashed"):  # a renderer that crashed before the load event: the run's result says so
                    raise
            loaded = time.monotonic()
            steps = []
            pointer = {"x": 0.0, "y": 0.0}  # where the harness last put the mouse (move=, click=, unlocked mouse= steps)
            for item in filter(None, (part.strip() for part in args.input.split(";"))):
                when, action = item.split(":", 1)
                steps.append((float(when), action))
            steps.sort(key=lambda step: step[0])
            mem_next = loaded + args.mem_every if args.mem_every > 0 else None

            def mem_sample(why: str, timeout_s: float) -> None:
                """One page memory sample (why: every, ready or end) as a HARNESS MEM line and a mem.jsonl row."""
                t = round(time.monotonic() - started, 3)
                try:
                    sample = {"t": t, "why": why, **bounded_evaluate(page, MEM_JS, None, timeout_s)}
                except Exception as error:  # a crashed or navigating page
                    sample = {"t": t, "why": why, "error": str(error).splitlines()[0]}
                console_lines.append(f"[{t:9.3f}] [harness] HARNESS MEM {json.dumps(sample)}")
                with (out / "mem.jsonl").open("a", encoding="utf-8") as f:
                    f.write(json.dumps(sample) + "\n")

            ready_sampled = False

            def is_waiting_probe(action: str) -> bool:
                return action.startswith("probe=") and action.endswith("!") and not state.get("ready_at")

            def reach_due_stops(origin: float) -> None:
                """A stop=1 step is an end at its due time, not a page action: the first one due by now is stamped even when
                the steps before it no longer start (after an end or past the deadline), as a --stop-after-ready instant
                is. Not behind a checked probe still waiting for READY."""
                now = time.monotonic()
                for when, action in steps:
                    if origin + when > now or is_waiting_probe(action):
                        return
                    if action.partition("=")[0] == "stop":
                        stamp_end("stop", origin + when)
                        return

            while True:
                if state["ini_held"] is not None and time.monotonic() - state["ini_held"][1] > 10:
                    set_abort(state["ini_held"][0])  # no command line came to excuse the ignored -ini:
                now = time.monotonic()
                if timed_out_by(now):  # the deadline came before the run's earliest end
                    timed_out = True
                    break
                end = run_end(now)
                if end is not None and (end[0] != "stop" or not pending_shots):
                    break  # a stop ends the run after the shots asked before it
                origin = anchor["t"] if args.input_anchor else loaded
                try:
                    while steps and origin is not None and time.monotonic() - origin >= steps[0][0]:
                        if run_end() is not None or time.monotonic() > deadline:
                            reach_due_stops(origin)
                            break  # no step starts after the run's end or its deadline
                        if is_waiting_probe(steps[0][1]):
                            break  # a checked probe waits for READY (the steps after it too); the run's deadline bounds the wait
                        when, action = steps.pop(0)
                        kind, _, value = action.partition("=")
                        if kind == "key":
                            page.keyboard.press(value)
                        elif kind == "down":
                            page.keyboard.down(value)
                        elif kind == "up":
                            page.keyboard.up(value)
                        elif kind in ("move", "click"):
                            x, y = (float(v) for v in value.split(","))
                            page.mouse.move(x, y) if kind == "move" else page.mouse.click(x, y)
                            pointer.update(x=x, y=y)
                        elif kind in ("mouse", "unlock"):
                            # bounded page calls (MOUSE_JS, UNLOCK_JS): a busy page skips the step, logged
                            budget = max(0.5, min(EXEC_TIMEOUT_S, deadline - time.monotonic()))
                            try:
                                if kind == "mouse":
                                    parts = [float(v) for v in value.split(",")]
                                    if len(parts) not in (2, 3):
                                        raise ValueError("mouse=<dx>,<dy>[,<n>]")
                                    n = int(parts[2]) if len(parts) == 3 else 1
                                    if not 1 <= n <= 10000:
                                        raise ValueError("mouse=<dx>,<dy>[,<n>]: n is 1 to 10000")
                                    seen = bounded_evaluate(page, MOUSE_JS, [parts[0], parts[1], n, pointer["x"], pointer["y"]], budget)
                                    pointer.update(x=seen["x"], y=seen["y"])
                                else:
                                    seen = bounded_evaluate(page, UNLOCK_JS, None, budget)
                                value = f"{value} ({json.dumps(seen)})"
                            except Exception as error:
                                value = f"{value} (not sent within {budget:.1f} s: {str(error).splitlines()[0][:160]})"
                        elif kind == "wheel":
                            page.mouse.wheel(0, float(value))
                        elif kind == "pad":
                            control, _, level = value.partition(":")
                            budget = max(0.5, min(EXEC_TIMEOUT_S, deadline - time.monotonic()))
                            try:
                                seen = bounded_evaluate(page, "([k, i, v]) => { if (!window.__harnessPad) return 'no fake pad'; window.__harnessPad.set(k, i, v);"
                                                     " const p = navigator.getGamepads()[0]; return p ? 'axes ' + p.axes.join(',') + ' pressed '"
                                                     " + p.buttons.map((b, n) => b.value ? n + '=' + b.value : '').filter(Boolean).join(' ') : 'none'; }",
                                                     ["off", 0, 0] if control == "off" else ["cycle", 0, float(level)] if control == "cycle"
                                                     else [control[0], int(control[1:]), float(level)],
                                                     budget)
                            except Exception as error:  # a busy or gone page: the step is logged as not applied
                                seen = f"not set within {budget:.1f} s: {str(error).splitlines()[0][:160]}"
                            value = f"{value} (getGamepads()[0]: {seen})"
                        elif kind == "touch":
                            # One bounded page call (TOUCH_SEND_JS), never past the run's deadline: a busy page skips the step,
                            # logged, and the run goes on. The step is parsed in full first and the page alone keeps the fingers,
                            # so a bad or lost step leaves no harness state behind: a start for a finger id the page still holds
                            # ends that earlier contact first, and the end of the run lifts every finger still down. A call that
                            # timed out may still have reached the page, so it is logged as not confirmed.
                            until = min(time.monotonic() + EXEC_TIMEOUT_S, deadline)
                            step = None
                            try:
                                if not touch["on"]:
                                    raise ValueError("needs --touch")
                                if until - time.monotonic() < 0.5:  # bounded_evaluate's shortest wait would pass the deadline
                                    raise ValueError("too close to the run's deadline")
                                step = parse_touch(value)
                                value = f"{value} ({send_touch(step, until - time.monotonic())})"
                            except Exception as error:  # a busy or gone page, or a bad step
                                unsure = step is not None and type(error).__name__ == "TimeoutError"
                                value = f"{value} ({'not confirmed' if unsure else 'not sent'}: {str(error).splitlines()[0][:160]})"
                        elif kind == "exec":
                            # A console command through the page's command channel (WasmPageBridge.cpp: the engine's deferred
                            # commands), so a run does not depend on typing into the console while the game takes input.
                            # Bounded: Playwright's driver enforces wait_for_function's timeout, so a page whose main thread
                            # is busy (a streaming hold, a GC) or has no window.ueExec yet cannot hang the step loop; the
                            # step logs that the command did not go out, and the run goes on.
                            budget = max(0.5, min(EXEC_TIMEOUT_S, deadline - time.monotonic()))
                            try:
                                page.wait_for_function(EXEC_JS, arg={"command": value, "until": time.time() * 1000 + budget * 1000 - 250},
                                                       timeout=budget * 1000, polling=100)
                                value = f"{value} (queued)"
                            except Exception as error:
                                value = f"{value} (not sent within {budget:.1f} s: {str(error).splitlines()[0][:160]})"
                        elif kind == "viewport":
                            w, h = (int(x) for x in value.lower().split("x"))
                            page.set_viewport_size({"width": w, "height": h})
                        elif kind == "probe":
                            label, check = value.rstrip("!"), value.endswith("!")
                            try:
                                probe = bounded_evaluate(page, PROBE_JS, None, max(0.5, min(EXEC_TIMEOUT_S, deadline - time.monotonic())))
                                why = probe_mismatch(probe) if check else ""
                                # a checked probe gives a resize in flight (the engine sizes the buffer on its next message pump)
                                # up to PROBE_SETTLE_S to land, read again every 0.1 s, before it fails the run
                                settle_until = min(time.monotonic() + PROBE_SETTLE_S, deadline)
                                while why and time.monotonic() < settle_until:
                                    time.sleep(0.1)
                                    read_at = time.monotonic()
                                    if read_at >= settle_until:
                                        break  # a read that would start after the allowance does not count
                                    probe = bounded_evaluate(page, PROBE_JS, None, max(0.5, min(EXEC_TIMEOUT_S, deadline - time.monotonic())))
                                    why = probe_mismatch(probe)
                                value = f"{label} {json.dumps(probe)}" + (f" MISMATCH {why}" if why else "")
                                if why and state["abort"] is None:
                                    set_abort(f"probe {label}: {why}")
                                    console_lines.append(f"[{time.monotonic() - started:9.3f}] [harness] HARNESS ABORT {state['abort']}")
                            except Exception as error:  # a busy or gone page: a checked probe that cannot read fails the run
                                value = f"{label} (not read: {str(error).splitlines()[0][:160]})"
                                if check and state["abort"] is None:
                                    set_abort(f"probe {label}: not read")
                                    console_lines.append(f"[{time.monotonic() - started:9.3f}] [harness] HARNESS ABORT {state['abort']}")
                        elif kind == "shot":
                            pending_shots.append(value)
                        elif kind == "stop":
                            stamp_end("stop", origin + when)  # the run ends at the step's due time
                        elif kind == "reload":
                            # reload=hard: a shift-reload (CDP Page.reload ignoreCache), so the new load is not controlled by the
                            # active service worker; reload=soft: a plain reload. The run's READY and DONE start
                            # again: a fixture then waits for the reloaded page's READY (result.json markers_s.after_reload)
                            state.update(exit=None, ready_at=None, stop_at=None, reloads=state.get("reloads", 0) + 1)
                            ends.pop("done", None)
                            console_lines.append(f"[{time.monotonic() - started:9.3f}] [harness] HARNESS RELOAD {value or 'hard'}")
                            if (value or "hard") == "hard":
                                reload_cdp = context.new_cdp_session(page)
                                reload_cdp.send("Page.reload", {"ignoreCache": True})
                                reload_cdp.detach()
                            else:
                                page.reload(wait_until="commit", timeout=60000)
                        console_lines.append(f"[{time.monotonic() - started:9.3f}] harness input: {kind} {value}")
                except Exception:
                    # a step that drives the page (a key, the mouse, a reload) raises once the page has crashed: the crash is the
                    # run's result (HARNESS ABORT, exit 3), as for the idle wait below
                    if not state.get("crashed"):
                        raise
                    break
                while pending_shots:
                    name = re.sub(r"[^A-Za-z0-9_.-]", "_", pending_shots.pop(0))
                    try:
                        page.screenshot(path=str(out / f"{name}.png"), timeout=60000)
                        shots.append(name)
                    except Exception as error:  # a page whose main thread is blocked cannot be captured
                        console_lines.append(f"[{time.monotonic() - started:9.3f}] [harness] shot {name} failed: {error}".splitlines()[0])
                if mem_next is not None and time.monotonic() >= mem_next and run_end() is None:
                    mem_next = time.monotonic() + args.mem_every
                    mem_sample("every", max(0.5, min(EXEC_TIMEOUT_S, deadline - time.monotonic())))
                elif not ready_sampled and state.get("ready_at"):
                    # every run records the memory at READY and at its end (result.json's memory peaks), not only --mem-every runs
                    ready_sampled = True
                    mem_sample("ready", max(0.5, min(EXEC_TIMEOUT_S, deadline - time.monotonic())))
                if trace["cdp"] is not None and time.monotonic() > trace["until"]:
                    trace["cdp"].send("Tracing.end")
                    for _ in range(300):
                        if trace["done"]:
                            break
                        page.wait_for_timeout(100)
                    (out / "trace.json").write_text(json.dumps({"traceEvents": trace["events"]}), encoding="utf-8")
                    console_lines.append(f"[harness] trace: {len(trace['events'])} events")
                    trace["cdp"] = None
                try:
                    page.wait_for_timeout(100)
                except Exception:
                    if not state.get("crashed"):
                        raise
                    break  # a crashed page: Playwright raises once its crash event has been handled
            end = run_end()
            state["stopped"] = not timed_out and end is not None and end[0] == "stop"  # the harness ended the run on time
            if touch["on"]:  # lift every finger the page still holds, then record what the page saw (one bounded call each)
                try:
                    lifted = bounded_evaluate(page, TOUCH_RELEASE_ALL_JS, None, EXEC_TIMEOUT_S)
                    if lifted:
                        console_lines.append(f"[{time.monotonic() - started:9.3f}] harness input: touch end of run, lifted {lifted}")
                    seen = bounded_evaluate(page, TOUCH_STATE_JS, None, EXEC_TIMEOUT_S)
                except Exception as error:
                    seen = f"not read: {str(error).splitlines()[0][:160]}"
                console_lines.append(f"[{time.monotonic() - started:9.3f}] [harness] touch screen: {json.dumps(seen)}")
            # the linear memory never shrinks, so its size at the end is the run's peak; a game that exited keeps it readable
            # (the init script holds the memory objects). Timed-out runs too: the call is bounded on the driver side, so a
            # hung page costs at most EXEC_TIMEOUT_S and the sample records the error (result.json marks the peak partial)
            mem_sample("end", EXEC_TIMEOUT_S)
            if args.settle_log and not timed_out and not state.get("crashed"):
                # Keep the browser open until the server has sent nothing for --settle-s (at most --settle-max s), so the
                # service worker finishes caching the late packs before a warm visit reuses this profile (T1a, a measured run:
                # a cold visit cut short left the warm visit fetching 18-24 MB again)
                log_path, quiet_since, settle_start = Path(args.settle_log), time.monotonic(), time.monotonic()
                # the run itself finished: the watchdog restarts for the settle wait (a slow link takes most of
                # --settle-max), so a finished run that settles slowly is not killed as a hang, and a hang before here
                # still meets the run's own limit
                guard.cancel()
                # (the settle wait plus the run's whole allowance again, for the screenshot, pulls and trace that follow)
                guard = threading.Timer(args.settle_max + grace, watchdog)
                guard.daemon = True
                guard.start()
                # Quiet means, for --settle-s: no response in flight on the server (--settle-status, serve.py's
                # /__ue/inflight: the log gets a response's line only after its last byte, and a whole container at
                # 50 Mbit/s outlasts --settle-s), no response begun or ended, no new log line and no new service worker
                # message (it stores a file after checking it). Each poll takes at most 2 s and no more than what is
                # left of --settle-max (0.1 s at the least). Nothing here ends the run: a failure is logged and the run's
                # result is written as usual
                try:
                    stamp = lambda: (log_path.stat().st_size, log_path.stat().st_mtime_ns) if log_path.is_file() else (0, 0)

                    def poll():
                        limit = min(2.0, max(0.1, args.settle_max - (time.monotonic() - settle_start)))
                        status = read_status(args.settle_status, limit)
                        return (*settle_poll(status, stamp(), state["sw_lines"]), status)

                    busy, last, status = poll()
                    seen, ended, quiet_since = status, "max", time.monotonic()  # quiet counts from the first observation
                    while time.monotonic() - settle_start < args.settle_max:
                        try:
                            page.wait_for_timeout(500)
                        except Exception:
                            if not state.get("crashed"):
                                raise
                            ended = "crash"
                            break  # the page crashed while settling: the crash is the run's result, as in the run loop above
                        busy, now, status = poll()
                        seen = status or seen
                        if busy or now != last:
                            last, quiet_since = now, time.monotonic()
                        elif time.monotonic() - quiet_since >= args.settle_s:
                            # a console message queued during the last (blocking) poll is delivered by the next wait:
                            # quiet only if a full poll after it still finds nothing in flight and nothing changed
                            page.wait_for_timeout(100)
                            busy, now, status = poll()
                            seen = status or seen
                            page.wait_for_timeout(50)  # and what that poll's blocking read held back
                            if busy or now != last or state["sw_lines"] != now[1]:
                                last, quiet_since = now, time.monotonic()
                                continue
                            ended = "quiet"
                            break
                    verdict = {"quiet": f"settled: no server traffic for {args.settle_s:g} s",
                               "crash": "the page crashed while settling",
                               "max": f"not settled within --settle-max {args.settle_max:g} s"}[ended]
                    flight = ("never read" if seen is None else f"{seen['in_flight'] if status else 'unknown'} at the end, "
                              f"{seen.get('peak', '?')} at most at once (the server's count)")
                    console_lines.append(f"[{time.monotonic() - started:9.3f}] [harness] {verdict} (waited "
                                         f"{time.monotonic() - settle_start:.1f} s; responses in flight: {flight})")
                except Exception as error:
                    console_lines.append(f"[{time.monotonic() - started:9.3f}] [harness] settle failed after "
                                         f"{time.monotonic() - settle_start:.1f} s: {str(error).splitlines()[0][:200] if str(error) else type(error).__name__}")
            try:
                # a page the harness stopped is usually still busy and cannot be captured: do not wait long
                page.screenshot(path=str(out / "final.png"), timeout=5000 if state.get("stopped") else 20000)
                shots.append("final")
            except Exception as error:  # a crashed page cannot be captured
                console_lines.append(f"[harness] final screenshot failed: {error}")
            harness = {}
            if not timed_out:
                finish_trace()  # before any kill or close below
            else:
                write_provisional(raw_result(timed_out=True, note="timed out; reading OPFS from a fresh browser"))
            # A stopped or timed-out page is usually still busy: page.evaluate has no timeout and would hang on it, so
            # both read OPFS and the adapter from a fresh browser on the same profile
            if state.get("stopped") or timed_out or state.get("crashed"):
                # (a crashed page answers no call: the same fresh browser reads OPFS and the adapter)
                # A running game (Shipping ignores -seconds) blocks its renderer, so evaluate (no timeout) and even a new
                # page of the same origin hang: end this browser and read OPFS from a new one on the same profile
                kill_profile_processes(profile)  # context.close() itself can hang on the blocked renderer
                try:
                    context.close()
                except Exception:
                    pass
                try:
                    context = launch()
                    page = context.pages[0] if context.pages else context.new_page()
                    try:
                        response = page.goto(urllib.parse.urljoin(url, "wasm-manifest.json"), timeout=30000)
                    except Exception:  # a 404 can fail the navigation itself (ERR_HTTP_RESPONSE_CODE_FAILURE)
                        response = None
                    if response is None or response.status >= 400:
                        # a test program's stage (stage-program) has its record, a document that runs nothing
                        try:
                            response = page.goto(urllib.parse.urljoin(url, "program-stage.json"), timeout=30000)
                        except Exception:
                            response = None
                    if response is None or response.status >= 400:
                        # No manifest (a page that is not a game stage, e.g. a host's shell page): an error page has no WebGPU, so
                        # the adapter would read as missing; reopen the page itself (it is not a game that would block)
                        page.goto(urllib.parse.urljoin(url, "index.html"), timeout=30000)
                except Exception as error:
                    console_lines.append(f"[harness] fresh browser for OPFS failed: {error}")
            if True:
                # A relaunched profile may still be restoring or navigating its last tab ("Execution context was destroyed",
                # a cloud host's shell page): settle and retry, so the adapter (the harness's hardware check) is known
                for attempt in range(4):
                    try:
                        page.wait_for_load_state("load", timeout=10000)
                        browser_info = bounded_evaluate(page, BROWSER_INFO_JS, None, 10)
                        break
                    except Exception as error:  # the page may be gone or still navigating
                        browser_info = {"error": str(error).splitlines()[0]}
                        page.wait_for_timeout(1000)
            opfs = {}
            if args.opfs:
                try:
                    opfs = bounded_evaluate(page, OPFS_READ_JS, [args.opfs, OPFS_TEXT_BYTES], 60)
                except Exception as error:
                    console_lines.append(f"[harness] OPFS read failed: {error}")
            try:
                import base64
                for name, data in (bounded_evaluate(page, OPFS_IMAGES_JS, [OPFS_IMAGE_BYTES, OPFS_IMAGES_BYTES, OPFS_IMAGE_COUNT], 60) or {}).items():
                    if data is None:
                        console_lines.append(f"[harness] OPFS image not read: {str(name)[:120]!r} (over the harness's image limits)")
                        continue
                    target = opfs_target(out, name)
                    if target is None:
                        console_lines.append(f"[harness] OPFS image not written: {str(name)[:120]!r} is not a path inside opfs/")
                        continue
                    target.parent.mkdir(parents=True, exist_ok=True)
                    target.write_bytes(base64.b64decode(data))
            except Exception as error:  # the page may be gone
                console_lines.append(f"[harness] OPFS images failed: {error}".splitlines()[0])
            for item in args.pull:
                source, _, dest = item.partition("=")
                try:
                    data = (bounded_evaluate(page, OPFS_PULL_JS, [[source], OPFS_PULL_BYTES], 60) or {}).get(source)
                except Exception as error:  # the page may be gone
                    data, pull_error = None, str(error).splitlines()[0]
                else:
                    pull_error = f"not in OPFS, or over {OPFS_PULL_BYTES >> 20} MB"
                target = Path(dest or Path(source).name)
                target = target if target.is_absolute() else out / target
                if data is None:
                    console_lines.append(f"[harness] pull {source} failed: {pull_error}")
                    pulled[source] = None
                    continue
                import base64
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(base64.b64decode(data))
                pulled[source] = str(target)
            opfs_listing = []
            try:
                opfs_listing = bounded_evaluate(page, OPFS_LIST_JS, None, 30)
            except Exception as error:  # the page may be gone
                opfs_listing = [f"listing failed: {error}"]
            try:
                if not state.get("stopped") and not timed_out:
                    harness = bounded_evaluate(page, "() => window.__harness ? JSON.parse(JSON.stringify(window.__harness)) : {}", None, 10) or {}
            except Exception:
                pass
        except KeyboardInterrupt:
            # Ctrl+C: end this run's Chrome, keep what the run collected, then exit 130 as an interrupted process does. A run
            # whose deadline had already passed before its end keeps its own verdict, the timeout (124); a run still going
            # (or ended, its harness still at work) fails as interrupted (killed, and an abort when it had none)
            if not claim("interrupt"):  # the watchdog writes the files and ends the process
                final_written.wait(5)
                raise SystemExit(final["code"] if final["code"] is not None else M.EXIT_KILLED)
            guard.cancel()
            kill_profile_processes(profile)
            timed_out = timed_out or timed_out_by()
            end = run_end()
            if not timed_out and state["abort"] is None:
                state["abort"] = "interrupted (Ctrl+C)"
            raw = raw_result(timed_out=timed_out, stopped=not timed_out and end is not None and end[0] == "stop",
                             killed="interrupted (Ctrl+C)", note="interrupted (Ctrl+C)")
            code = write_last(raw, f"[{time.monotonic() - started:9.3f}] [harness] interrupted\n",
                              M.EXIT_TIMEOUT if timed_out else M.EXIT_KILLED)
            raise SystemExit(code)
        except Exception as error:
            # Anything that ends the run outside a step's own guard, most often the browser or its page going away (Chrome
            # closed, crashed or was killed: Playwright's TargetClosedError from the next page call): the run ends as an
            # abort (exit 3) with its result.json and the console collected so far, instead of a traceback and an empty
            # output folder
            closed = type(error).__name__ == "TargetClosedError" or "has been closed" in str(error)
            reason = (f"browser closed: {type(error).__name__}: " if closed else f"harness error: {type(error).__name__}: ") \
                + (str(error).splitlines() or [""])[0][:200]
            console_lines.append(f"[{time.monotonic() - started:9.3f}] [harness] HARNESS ABORT {reason}")
            set_abort(reason)
        finally:
            if not timed_out:
                finish_trace()  # a run that ended early through an exception (the stop path ended it already)
            try:
                context.close()
            except Exception:
                pass
            if timed_out:
                kill_profile_processes(profile)

    guard.cancel()  # webrun.py may call main() in its own process: a late watchdog would end it
    if not claim("main"):
        # the watchdog claimed the run's last files (it fired while this thread was still at the run): write nothing,
        # wait for its exit
        final_written.wait(10)
        time.sleep(10)
        return final["code"] if final["code"] is not None else M.EXIT_HANG
    (out / "browser.json").write_text(json.dumps(browser_info, indent=1), encoding="utf-8")
    for path, text in (opfs or {}).items():
        if text is not None:
            target = opfs_target(out, path)
            if target is None:
                console_lines.append(f"[harness] OPFS file not written: {str(path)[:120]!r} is not a path inside opfs/")
                continue
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text(text, encoding="utf-8")
    (out / "console.log").write_text("\n".join(console_lines) + "\n", encoding="utf-8")
    result = {
        "url": url,
        "page_args": page_args,  # what ?args= carried (result_v1: an ignored -ini: the page's cap explains)
        "exit": state["exit"],
        "abort": state["abort"],
        "timed_out": timed_out,
        "stopped": bool(state.get("stopped")),
        "ready_s": round(state["ready_at"] - started, 3) if state.get("ready_at") else None,
        "reloads": state.get("reloads", 0),
        "markers": markers,
        **({"markers_dropped": state["markers_dropped"]} if state.get("markers_dropped") else {}),
        "webgpu_errors": max(state["webgpu_errors"], int(harness.get("webgpuErrors", 0) or 0)),
        "frames": harness.get("frames"),
        "heap_peak_bytes": harness.get("heapPeak"),
        "opfs_files": {path: (text is not None) for path, text in (opfs or {}).items()},
        "opfs_listing": opfs_listing,
        "timings": {"wall_s": round(time.monotonic() - started, 3), **(harness.get("timings") or {})},
        "shots": shots,
        "pulled": pulled,
    }
    try:  # v1 next to the raw keys; a failure here must not lose the run's raw result
        import result_v1
        result = result_v1.build(out, raw=result)
    except Exception as error:
        result["v1_error"] = f"{type(error).__name__}: {error}"
    (out / "result.json").write_text(json.dumps(result, indent=1), encoding="utf-8")
    final["code"] = int(result.get("exit_code", M.EXIT_TIMEOUT if timed_out else M.EXIT_CRASH if state["abort"] is not None
                                   else int(state["exit"] or 0)))
    final_written.set()
    print(json.dumps({k: result.get(k) for k in ("exit", "abort", "timed_out", "webgpu_errors", "pass", "exit_code", "reasons")}))
    if "exit_code" in result:
        return int(result["exit_code"])
    if timed_out:
        return M.EXIT_TIMEOUT
    if state["abort"] is not None:
        return M.EXIT_CRASH
    return int(state["exit"] or 0)


if __name__ == "__main__":
    sys.exit(main())
