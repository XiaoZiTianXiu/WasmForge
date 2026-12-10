"""UE-414229 regression test: a JavaScript exception that escapes a WebGPU call on the browser main thread stops the program.

Runs a staged WebGPUHello (webrun.py stage-program --program WebGPUHello) with fault_gpucall.js, which makes one call of the
page's WebGPU objects throw (default: the 3rd GPUCommandEncoder.beginRenderPass, a RangeError), once per exception kind. Each
run passes when it ends as an abort whose text is the web RHI's stop for it ("WebGPU: a JavaScript exception escaped a WebGPU
call on the browser main thread: <the exception>"), and fails when the program passes (the throw never came), times out, or
ends for any other reason. (Before the fix the exception reached only the window's error event: the page did not stop and the
program waited for work that never ran; run_page.py ends such a run at once as a "wasm trap", which this test does not count.)

Usage:
  python gpucall_throw_test.py --stage <WebGPUHello program stage> --out <dir> [--call GPUQueue.writeBuffer] [--nth 1]
                               [--kinds range,type,operation,invalidstate,string,object]
Exit code: 0 when every kind passed, 1 otherwise, 2 on a setup error.
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
STOP_TEXT = "a JavaScript exception escaped a WebGPU call on the browser main thread"
# what fault_gpucall.js throws per kind, as the stop's text names it
EXPECT = {"range": "RangeError: injected", "type": "TypeError: injected", "operation": "OperationError: injected",
          "invalidstate": "InvalidStateError: injected", "string": "a thrown string injected", "object": "a thrown object"}


def run_kind(args, kind: str) -> tuple[bool, str]:
    out = Path(args.out) / kind
    query = f"failGpuCall=call:{args.call},nth:{args.nth},kind:{kind}"
    cmd = [sys.executable, str(HERE / "webrun.py"), "run", "--stage", args.stage, "--fixture", "smoke", "--timeout",
           str(args.timeout), "--out", str(out), "--args=-log", "--query", query, "--init-script", "fault_gpucall.js"]
    subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
    result = out / "cold" / "result.json"
    if not result.is_file():
        result = out / "result.json"
    if not result.is_file():
        return False, f"no result.json under {out}"
    data = json.loads(result.read_text(encoding="utf-8"))
    console = (result.parent / "console.log").read_text(encoding="utf-8", errors="replace") if (result.parent / "console.log").is_file() else ""
    abort = str(data.get("abort") or "")
    if "FAULT gpucall injected" not in console:
        return False, "the fault was never injected (" + (data.get("reasons") or ["?"])[0] + ")"
    if data.get("pass"):
        return False, "the program passed after the throw"
    if data.get("timed_out"):
        return False, "timed out: the program did not stop"
    stop_lines = [line for line in console.splitlines() if STOP_TEXT in line and "Fatal error: WebGPU:" in line]
    if not stop_lines:
        return False, f"no RHI stop line; abort: {abort[:200]}"
    if EXPECT[kind] not in stop_lines[0]:
        return False, f"the stop does not name the exception ({EXPECT[kind]}): {stop_lines[0][:240]}"
    return True, stop_lines[0].split("Fatal error: ", 1)[-1][:240]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--stage", required=True, help="a WebGPUHello program stage (webrun.py stage-program)")
    parser.add_argument("--out", required=True)
    parser.add_argument("--call", default="GPUCommandEncoder.beginRenderPass")
    parser.add_argument("--nth", type=int, default=3)
    parser.add_argument("--kinds", default=",".join(EXPECT))
    parser.add_argument("--timeout", type=int, default=60)
    args = parser.parse_args()
    if not (Path(args.stage) / "program-stage.json").is_file():
        print(f"gpucall_throw_test: {args.stage} is not a program stage (webrun.py stage-program --program WebGPUHello)", file=sys.stderr)
        return 2
    kinds = [k for k in args.kinds.split(",") if k]
    unknown = [k for k in kinds if k not in EXPECT]
    if unknown:
        print(f"gpucall_throw_test: unknown kinds {unknown} (known: {', '.join(EXPECT)})", file=sys.stderr)
        return 2
    failed = 0
    for kind in kinds:
        ok, note = run_kind(args, kind)
        failed += not ok
        print(f"{'pass' if ok else 'FAIL'} {args.call} kind={kind}: {note}")
    print("all passed" if not failed else f"{failed} of {len(kinds)} failed")
    return 0 if not failed else 1


if __name__ == "__main__":
    sys.exit(main())
