#!/usr/bin/env python3
"""WasmForge One-Click WebGPU PSO Prewarm Capture & Auto-Writeback Tool.

Serves a staged Wasm build with full cross-origin isolation (COOP/COEP/CORP) via serve.py,
opens the browser in `?prewarm=capture&prewarm_upload=/__wasmforge/prewarm-save` mode,
receives the captured WebGPU pipeline creation stream from the browser, automatically runs
`prewarm_pack.py` to build `WebGPUPrewarm-<ShaderFormat>.json`, installs it into the staged
folder (updating wasm-manifest.json, wasm-cache.json, and .br siblings), and optionally writes
it directly back to `<Project>/Build/Wasm/PipelinePrewarm/` (and/or `--out-dir`).

Usage:
  python WasmPrewarmCapture.py --stage <staged_wasm_dir> [--project-dir <ProjectDir>]
                               [--out-dir <PipelinePrewarmDir>] [--port 8910]
                               [--tier auto|desktop|deferred|forward] [--capture-seconds 15]
                               [--after-ready 4.0] [--no-browser] [--auto-exit]
  python WasmPrewarmCapture.py --self-test
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import sys
import tempfile
import threading
import time
import urllib.request
import webbrowser
from http import HTTPStatus
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import prewarm_pack  # noqa: E402
import serve  # noqa: E402

UPLOAD_PATH = "/__wasmforge/prewarm-save"
MAX_CAPTURE_BYTES = 64 * 1024 * 1024  # 64 MB safety cap


def _write_json_response(handler: serve.Handler, status: HTTPStatus, payload: dict) -> None:
    body = json.dumps(payload, ensure_ascii=False).encode("utf-8")
    handler.send_response(status)
    handler._common_headers(Path("prewarm.json"))
    handler.send_header("Content-Type", "application/json")
    handler.send_header("Cache-Control", "no-store")
    handler.send_header("Content-Length", str(len(body)))
    handler.end_headers()
    handler.wfile.write(body)


def process_capture_bytes(
    raw_bytes: bytes,
    stage: Path,
    project_dir: Path | None = None,
    out_dir: Path | None = None,
    after_ready: float = 4.0,
    in_flight: int = 8,
    module_kb_per_frame: int = 512,
    install_to_stage: bool = True,
) -> dict:
    """Packs raw WebGPU capture JSON bytes, installs the pack into stage, and writes it back."""
    try:
        capture = json.loads(raw_bytes.decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError) as exc:
        raise ValueError(f"invalid capture JSON: {exc}") from exc

    if not isinstance(capture, dict) or not isinstance(capture.get("calls"), list):
        raise ValueError("capture JSON must contain a 'calls' array")

    tier = prewarm_pack.tier_id(capture.get("tier") or "")
    if tier not in prewarm_pack.FORMAT:
        # Infer from shader format if tier was omitted
        fmt_in = capture.get("format") or ""
        tier = next((k for k, v in prewarm_pack.FORMAT.items() if v == fmt_in), "desktop")

    listing = prewarm_pack.read_listing(stage)
    stamp = prewarm_pack.stamp_of(listing, tier)
    pack, summary = prewarm_pack.build(
        [capture],
        stamp,
        after_ready=after_ready,
        in_flight=in_flight,
        module_kb_per_frame=module_kb_per_frame,
    )
    fmt = pack["format"]
    pack_filename = f"WebGPUPrewarm-{fmt}.json"
    pack_text = json.dumps(pack, ensure_ascii=False, separators=(",", ":"))

    written_paths: list[str] = []
    with tempfile.TemporaryDirectory(prefix="wasmforge_prewarm_") as tmp:
        tmp_pack = Path(tmp) / pack_filename
        tmp_pack.write_text(pack_text, encoding="utf-8")

        if install_to_stage:
            prewarm_pack.install(stage, [tmp_pack])

        if project_dir is not None:
            dest_dir = project_dir / "Build" / "Wasm" / "PipelinePrewarm"
            dest_dir.mkdir(parents=True, exist_ok=True)
            dest_file = dest_dir / pack_filename
            shutil.copy2(tmp_pack, dest_file)
            written_paths.append(str(dest_file))

        if out_dir is not None:
            out_dir.mkdir(parents=True, exist_ok=True)
            dest_file = out_dir / pack_filename
            shutil.copy2(tmp_pack, dest_file)
            written_paths.append(str(dest_file))

    return {
        "ok": True,
        "tier": tier,
        "format": fmt,
        "stamp": stamp,
        "pack_file": pack_filename,
        "pack_bytes": len(pack_text.encode("utf-8")),
        "modules": summary.get("modules", len(pack.get("modules", []))),
        "pipelines": summary.get("pipelines", len(pack.get("pipelines", []))),
        "installed_to_stage": install_to_stage,
        "written_paths": written_paths,
    }


def make_capture_handler(
    root: Path,
    project_dir: Path | None,
    out_dir: Path | None,
    after_ready: float,
    auto_exit_event: threading.Event | None = None,
    state: dict | None = None,
):
    lock = threading.Lock()

    class CaptureHandler(serve.Handler):
        def do_POST(self):
            path_only = self.path.split("?", 1)[0]
            if path_only != UPLOAD_PATH:
                super().do_POST()
                return

            try:
                length = int(self.headers.get("Content-Length") or 0)
            except ValueError:
                _write_json_response(self, HTTPStatus.BAD_REQUEST, {"ok": False, "error": "invalid Content-Length"})
                return

            bind, port = self.server.server_address[:2]
            names = {bind, "127.0.0.1", "localhost", "[::1]"} - {"", "0.0.0.0", "::"}
            hosts = {f"{name}:{port}" for name in names} | (names if port in (80, 443) else set())
            host = self.headers.get("Host")
            origin = self.headers.get("Origin")
            is_local = self.client_address[0] in ("127.0.0.1", "::1")
            has_header = self.headers.get("X-WasmForge-Prewarm") == "1"
            origin_ok = origin in (None, f"http://{host}", f"https://{host}")
            if not (is_local and has_header and host in hosts and origin_ok):
                self.close_connection = True
                _write_json_response(self, HTTPStatus.FORBIDDEN, {"ok": False, "error": "forbidden prewarm upload origin"})
                return

            if length <= 0 or length > MAX_CAPTURE_BYTES:
                self.close_connection = True
                _write_json_response(
                    self,
                    HTTPStatus.REQUEST_ENTITY_TOO_LARGE if length > MAX_CAPTURE_BYTES else HTTPStatus.BAD_REQUEST,
                    {"ok": False, "error": f"capture payload size out of bounds ({length} bytes)"},
                )
                return

            raw = self.rfile.read(length)
            try:
                with lock:
                    result = process_capture_bytes(
                        raw,
                        stage=root,
                        project_dir=project_dir,
                        out_dir=out_dir,
                        after_ready=after_ready,
                        install_to_stage=True,
                    )
                    if state is not None:
                        state["last_result"] = result
            except (ValueError, SystemExit, OSError) as exc:
                _write_json_response(self, HTTPStatus.UNPROCESSABLE_ENTITY, {"ok": False, "error": str(exc)})
                return

            print(
                f"WasmPrewarmCapture: packed {result['pack_file']} "
                f"(tier={result['tier']}, pipelines={result['pipelines']}, modules={result['modules']}, "
                f"size={result['pack_bytes'] / 1024:.1f} KiB)",
                flush=True,
            )
            for p in result["written_paths"]:
                print(f"WasmPrewarmCapture: wrote {p}", flush=True)
            _write_json_response(self, HTTPStatus.OK, result)
            if auto_exit_event is not None:
                auto_exit_event.set()

    def factory(*handler_args, **handler_kwargs):
        return CaptureHandler(*handler_args, directory=str(root), **handler_kwargs)

    return factory


def run_self_test() -> int:
    """End-to-end self-test: creates a mock stage, starts the server, POSTs a synthetic WebGPU capture,
    and verifies stage installation + wasm-cache.json update + project PipelinePrewarm writeback."""
    with tempfile.TemporaryDirectory(prefix="wasmforge_prewarm_selftest_") as tmp_str:
        tmp = Path(tmp_str)
        stage = tmp / "StageWasm"
        project = tmp / "MockProject"
        out_dir = tmp / "ExportedPrewarm"
        (stage / "MockGame" / "Binaries" / "Wasm").mkdir(parents=True)
        (stage / "MockGame" / "Content" / "Paks").mkdir(parents=True)
        # Minimal valid WebAssembly binary header (magic + version 1)
        wasm_bytes = b"\x00asm\x01\x00\x00\x00"
        wasm_rel = "MockGame/Binaries/Wasm/MockGame.wasm"
        (stage / wasm_rel).write_bytes(wasm_bytes)
        toc_rel = "MockGame/Content/Paks/global.utoc"
        (stage / toc_rel).write_bytes(b"mock-toc")

        listing = [
            {
                "url": wasm_rel,
                "size": len(wasm_bytes),
                "sha1": hashlib.sha1(wasm_bytes).hexdigest(),
                "code": prewarm_pack.code_hash(stage / wasm_rel),
                "br": 0,
            },
            {
                "url": toc_rel,
                "size": 8,
                "sha1": hashlib.sha1(b"mock-toc").hexdigest(),
                "br": 0,
            },
        ]
        manifest = [
            {
                "path": "/" + toc_rel,
                "url": toc_rel,
                "size": 8,
                "sha1": hashlib.sha1(b"mock-toc").hexdigest(),
            }
        ]
        def _uat_lines(items):
            return "[\n" + ",\n".join("  " + json.dumps(e, ensure_ascii=False) for e in items) + "\n]\n"

        (stage / "wasm-manifest.json").write_text(_uat_lines(manifest), encoding="utf-8", newline="\n")
        (stage / "wasm-cache.json").write_text(_uat_lines(listing), encoding="utf-8", newline="\n")

        auto_exit = threading.Event()
        state: dict = {}
        serve.Handler._own_names()
        factory = make_capture_handler(
            root=stage,
            project_dir=project,
            out_dir=out_dir,
            after_ready=2.0,
            auto_exit_event=auto_exit,
            state=state,
        )
        server = serve.StageServer(("127.0.0.1", 0), factory)
        port = server.server_address[1]
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            capture = {
                "version": 1,
                "why": "self-test",
                "tier": "desktop",
                "format": "SF_WEBGPU_SM5",
                "canvas_format": "bgra8unorm",
                "marks": {"ready": 1000.0},
                "counts": {"module": 1, "bgl": 1, "layout": 1, "compute": 1},
                "calls": [
                    {"t": 100.0, "kind": "module", "id": "m0", "async": False, "desc": {"code": "@compute @workgroup_size(1) fn main() {}"}},
                    {"t": 110.0, "kind": "bgl", "id": "b1", "async": False, "desc": {"entries": []}},
                    {"t": 120.0, "kind": "layout", "id": "l2", "async": False, "desc": {"bindGroupLayouts": [{"$": "b1"}]}},
                    {"t": 130.0, "kind": "compute", "id": "c3", "async": True, "desc": {"compute": {"entryPoint": "main", "module": {"$": "m0"}}, "layout": {"$": "l2"}}},
                ],
            }
            payload = json.dumps(capture).encode("utf-8")
            req = urllib.request.Request(
                f"http://127.0.0.1:{port}{UPLOAD_PATH}",
                data=payload,
                method="POST",
                headers={
                    "Content-Type": "application/json",
                    "X-WasmForge-Prewarm": "1",
                    "Origin": f"http://127.0.0.1:{port}",
                },
            )
            # Bypass any local HTTP_PROXY env vars for loopback test
            opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
            with opener.open(req, timeout=10) as resp:
                assert resp.status == 200, f"expected 200, got {resp.status}"
                result = json.loads(resp.read().decode("utf-8"))

            assert result["ok"] is True, result
            assert result["format"] == "SF_WEBGPU_SM5", result
            assert result["pipelines"] == 1, result
            assert auto_exit.wait(timeout=5.0), "auto_exit event was not signaled"

            staged_pack = stage / "MockGame" / "Content" / "WebGPUPrewarm-SF_WEBGPU_SM5.json"
            project_pack = project / "Build" / "Wasm" / "PipelinePrewarm" / "WebGPUPrewarm-SF_WEBGPU_SM5.json"
            out_pack = out_dir / "WebGPUPrewarm-SF_WEBGPU_SM5.json"
            assert staged_pack.exists(), "pack was not installed into stage"
            assert project_pack.exists(), "pack was not written back to project PipelinePrewarm"
            assert out_pack.exists(), "pack was not written to --out-dir"

            new_cache = json.loads((stage / "wasm-cache.json").read_text(encoding="utf-8"))
            assert any(e.get("url") == "MockGame/Content/WebGPUPrewarm-SF_WEBGPU_SM5.json" for e in new_cache), new_cache
            new_manifest = json.loads((stage / "wasm-manifest.json").read_text(encoding="utf-8"))
            assert any(e.get("url") == "MockGame/Content/WebGPUPrewarm-SF_WEBGPU_SM5.json" for e in new_manifest), new_manifest
        finally:
            server.shutdown()
            server.server_close()

    print("WasmPrewarmCapture self-test PASSED", flush=True)
    return 0


def main(argv=None) -> int:
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(errors="replace")

    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--stage", help="Path to the staged Wasm directory (contains index.html and wasm-cache.json)")
    parser.add_argument("--project-dir", default=None, help="Optional UE project root; writes WebGPUPrewarm-<Format>.json into <Project>/Build/Wasm/PipelinePrewarm/")
    parser.add_argument("--out-dir", default=None, help="Optional output folder to also copy WebGPUPrewarm-<Format>.json into")
    parser.add_argument("--port", type=int, default=8910, help="Local HTTP port (0 picks a free port)")
    parser.add_argument("--bind", default="127.0.0.1", help="Bind address (default 127.0.0.1)")
    parser.add_argument("--tier", default="auto", choices=("auto", "desktop", "deferred", "forward"), help="Optional WebGPU tier to force via ?tier=")
    parser.add_argument("--capture-seconds", type=int, default=15, help="Seconds after ue-ready before auto-uploading the capture (default 15)")
    parser.add_argument("--after-ready", type=float, default=4.0, help="Seconds after ue-ready to include in the packed prewarm file (default 4.0)")
    parser.add_argument("--no-browser", action="store_true", help="Do not launch a browser automatically")
    parser.add_argument("--auto-exit", action="store_true", help="Shut down automatically after the first successful pack & writeback")
    parser.add_argument("--self-test", action="store_true", help="Run the built-in end-to-end self-test and exit")
    args = parser.parse_args(argv)

    if args.self_test:
        return run_self_test()

    if not args.stage:
        parser.error("--stage is required unless --self-test is given")

    stage = Path(args.stage).resolve()
    if not (stage / "wasm-cache.json").exists():
        print(f"WasmPrewarmCapture: {stage} has no wasm-cache.json (package the stage first)", file=sys.stderr)
        return 2

    project_dir = Path(args.project_dir).resolve() if args.project_dir else None
    out_dir = Path(args.out_dir).resolve() if args.out_dir else None
    auto_exit_event = threading.Event() if args.auto_exit else None

    serve.Handler._own_names()
    factory = make_capture_handler(
        root=stage,
        project_dir=project_dir,
        out_dir=out_dir,
        after_ready=args.after_ready,
        auto_exit_event=auto_exit_event,
    )

    server = None
    for candidate in range(args.port, args.port + 10) if args.port else (0,):
        try:
            server = serve.StageServer((args.bind, candidate), factory)
            break
        except OSError:
            if candidate == 0:
                raise
    if server is None:
        server = serve.StageServer((args.bind, 0), factory)

    port = server.server_address[1]
    host = "127.0.0.1" if args.bind in ("0.0.0.0", "") else args.bind
    tier_q = f"&tier={args.tier}" if args.tier != "auto" else ""
    url = f"http://{host}:{port}/index.html?prewarm=capture&prewarm_capture_s={max(1, args.capture_seconds)}&prewarm_upload={UPLOAD_PATH}{tier_q}"

    print(f"WasmPrewarmCapture: serving {stage} at http://{host}:{port}/", flush=True)
    print(f"WasmPrewarmCapture: capture URL -> {url}", flush=True)
    if project_dir:
        print(f"WasmPrewarmCapture: auto-writeback -> {project_dir / 'Build' / 'Wasm' / 'PipelinePrewarm'}", flush=True)
    if out_dir:
        print(f"WasmPrewarmCapture: output folder -> {out_dir}", flush=True)
    print("WasmPrewarmCapture: explore your level in the browser, then wait for auto-upload or click 'Save & Pack Prewarm'. Press Ctrl+C to stop.", flush=True)

    if not args.no_browser:
        threading.Timer(0.3, webbrowser.open, args=(url,)).start()

    if auto_exit_event is not None:
        def _watch():
            auto_exit_event.wait()
            time.sleep(0.5)
            server.shutdown()
        threading.Thread(target=_watch, daemon=True).start()

    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
