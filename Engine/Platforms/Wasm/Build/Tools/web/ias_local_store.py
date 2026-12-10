"""A local object store that takes the IoStore on-demand uploader's requests (the S3 calls IasTool upload makes), for trying
on-demand content without a cloud bucket. Objects are written as files under --root, at <root>/<bucket>/<key>, so a web server
over the same folder (the web harness's serve.py over a stage that holds it) can then serve the chunks to a game over HTTP.

    python ias_local_store.py --root <dir> [--port 9431] [--exit-after-idle <s>] [--max-seconds <s>]   (prints READY <port>)
    IasTool upload ... -ServiceUrl=http://127.0.0.1:9431 -Bucket=<bucket> -BucketPrefix=<prefix> -AccessKey=local -SecretKey=local

It answers PUT, GET, HEAD and DELETE of objects and the ListObjectsV2 call (GET /<bucket>?list-type=2&prefix=...). Signatures are
not checked: it listens on 127.0.0.1 only and is a test tool, not a store.
"""

from __future__ import annotations

import argparse
import html
import os
import sys
import re
import threading
import time
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path


# A bucket or key segment: letters, digits, '.', '_', '-' (what the uploader writes: TOCs, chunk hashes, partition files)
SAFE_NAME = re.compile(r"[A-Za-z0-9._-]+")


class Store(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    root: Path = Path(".")
    last_request = 0.0  # monotonic time a request last started or ended; 0 until the first one
    in_flight = 0       # requests being handled now (the idle timer never stops the store while one runs)
    allowed_hosts: set[str] = set()
    lock = threading.Lock()

    def _serve(self, handler, *args):
        """Runs one request's handler, counted as in flight (a kept-alive connection waiting for its next request is not)"""
        with Store.lock:
            Store.in_flight += 1
            Store.last_request = time.monotonic()
        try:
            return handler(*args)
        finally:
            with Store.lock:
                Store.in_flight -= 1
                Store.last_request = time.monotonic()

    def log_message(self, fmt, *args):  # one line per request, to stdout
        Store.last_request = time.monotonic()
        sys.stdout.write("%s %s\n" % (self.command, self.path))
        sys.stdout.flush()

    def _target(self) -> tuple[Path | None, str, str, dict]:
        """The file for /<bucket>/<key>, or None when the request names anything outside --root. The bucket is a plain name
        and every key segment a plain, non-empty name (no "..", no drive or separator characters), and the resolved path must
        still be under --root."""
        url = urllib.parse.urlsplit(self.path)
        parts = urllib.parse.unquote(url.path).lstrip("/").split("/", 1)
        bucket = parts[0]
        key = parts[1] if len(parts) > 1 else ""
        query = urllib.parse.parse_qs(url.query)
        if not SAFE_NAME.fullmatch(bucket):
            return None, bucket, key, query
        segments = key.split("/") if key else []
        if any(not SAFE_NAME.fullmatch(s) or s in (".", "..") for s in segments):
            return None, bucket, key, query
        target = (self.root / bucket).joinpath(*segments).resolve()
        if target != self.root and self.root not in target.parents:
            return None, bucket, key, query
        return target, bucket, key, query

    def _browser_request(self) -> bool:
        """A request a web page could have sent: refused, so a page open in the same machine's browser can neither write into
        nor read from the store. Browsers add Origin to cross-origin fetches and to every PUT and DELETE; a page that rebinds
        its own host name to 127.0.0.1 (DNS rebinding) still sends its own name as Host. The uploader sends no Origin and
        names the store by its loopback address."""
        if self.headers.get("Origin") is not None:
            return True
        return (self.headers.get("Host") or "").lower() not in Store.allowed_hosts

    def _send(self, code: int, body: bytes = b"", content_type: str = "application/octet-stream", head: bool = False):
        self.send_response(code)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        if body and not head:
            self.wfile.write(body)

    def _read_body(self) -> bytes:
        if self.headers.get("Transfer-Encoding", "").lower() == "chunked":
            data = bytearray()
            while True:
                size = int(self.rfile.readline().strip().split(b";")[0], 16)
                if size == 0:
                    self.rfile.readline()
                    break
                data += self.rfile.read(size)
                self.rfile.readline()
            return bytes(data)
        return self.rfile.read(int(self.headers.get("Content-Length", "0") or "0"))

    def do_PUT(self):
        self._serve(self._put)

    def _put(self):
        path, _, key, _ = self._target()
        body = self._read_body()
        if self._browser_request():
            return self._send(403)
        if path is None or not key:
            return self._send(400)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(body)
        self.send_response(200)
        self.send_header("ETag", '"%x"' % (hash(body) & 0xFFFFFFFF))
        self.send_header("Content-Length", "0")
        self.end_headers()

    def _get(self, head: bool):
        path, bucket, key, query = self._target()
        if self._browser_request():
            return self._send(403, head=head)
        if path is None:
            return self._send(400, head=head)
        if not key:  # ListObjects (v2 with list-type=2, or v1)
            return self._list(bucket, query, head)
        if not path.is_file():
            return self._send(404, b"<Error><Code>NoSuchKey</Code></Error>", "application/xml", head)
        return self._send(200, path.read_bytes(), head=head)

    def _list(self, bucket: str, query: dict, head: bool):
        prefix = (query.get("prefix") or [""])[0]
        base = self.root / bucket
        rows = []
        if base.is_dir():
            for file in sorted(base.rglob("*")):
                if file.is_file():
                    key = file.relative_to(base).as_posix()
                    if key.startswith(prefix):
                        rows.append("<Contents><Key>%s</Key><Size>%d</Size><ETag>\"0\"</ETag></Contents>"
                                    % (html.escape(key), file.stat().st_size))
        body = ("<?xml version=\"1.0\" encoding=\"UTF-8\"?><ListBucketResult><Name>%s</Name><Prefix>%s</Prefix>"
                "<KeyCount>%d</KeyCount><IsTruncated>false</IsTruncated>%s</ListBucketResult>"
                % (html.escape(bucket), html.escape(prefix), len(rows), "".join(rows))).encode()
        return self._send(200, body, "application/xml", head)

    def do_GET(self):
        self._serve(self._get, False)

    def do_HEAD(self):
        self._serve(self._get, True)

    def do_DELETE(self):
        self._serve(self._delete)

    def _delete(self):
        path, _, _, _ = self._target()
        if self._browser_request():
            return self._send(403)
        if path is not None and path.is_file():
            path.unlink()
        self._send(204)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", required=True)
    parser.add_argument("--port", type=int, default=9431)
    parser.add_argument("--exit-after-idle", type=float, default=0,
                        help="once it has had a request, stop after this many seconds without another (0: never)")
    parser.add_argument("--max-seconds", type=float, default=0, help="stop after this many seconds in any case (0: never)")
    args = parser.parse_args()
    Store.root = Path(args.root).resolve()
    Store.root.mkdir(parents=True, exist_ok=True)
    server = ThreadingHTTPServer(("127.0.0.1", args.port), Store)
    port = server.server_address[1]
    Store.allowed_hosts = {"127.0.0.1:%d" % port, "localhost:%d" % port, "127.0.0.1", "localhost"}
    print("READY %d" % server.server_address[1], flush=True)
    if args.exit_after_idle > 0 or args.max_seconds > 0:
        started = time.monotonic()

        def watch():
            # A caller that starts the store in the background and then runs the uploader in the same step gets the step back
            # shortly after the upload (the store would otherwise hold the step's output open)
            while True:
                time.sleep(1.0)
                now = time.monotonic()
                if args.max_seconds > 0 and now - started >= args.max_seconds:
                    break
                with Store.lock:
                    idle = Store.in_flight == 0 and Store.last_request and now - Store.last_request >= args.exit_after_idle
                if args.exit_after_idle > 0 and idle:
                    break
            server.shutdown()
        threading.Thread(target=watch, daemon=True).start()
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
