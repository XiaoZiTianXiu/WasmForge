"""
TCP webcam capture server.

Opens the webcam via OpenCV and serves frames over TCP on demand.
Supports multiple simultaneous clients — each gets its own TCP connection
and frame loop, all sharing one camera.

Protocol (little-endian):
  Request:  [1 byte: 0x01 = capture frame]
  Response: [W:u32][H:u32][jpeg_len:u32][jpeg_data:bytes]

Usage:
  python webcam_server.py [--host 127.0.0.1] [--port 9877] [--device 0] [--width 640] [--height 480]
"""

import argparse
import socket
import struct
import sys
import time
import threading
import functools

import cv2
import numpy as np

# Force unbuffered stdout so Tauri sees output immediately
print = functools.partial(print, flush=True)


def parse_args():
    p = argparse.ArgumentParser(description="Webcam TCP capture server")
    p.add_argument("--host", default="127.0.0.1")
    p.add_argument("--port", type=int, default=9877)
    p.add_argument("--device", type=int, default=0)
    p.add_argument("--width", type=int, default=640)
    p.add_argument("--height", type=int, default=480)
    p.add_argument("--quality", type=int, default=80, help="JPEG quality 1-100")
    return p.parse_args()


def sendall(sock, data):
    mv = memoryview(data)
    sent = 0
    while sent < len(mv):
        n = sock.send(mv[sent:])
        if n == 0:
            raise ConnectionError("Socket closed during send")
        sent += n


def recvall(sock, nbytes):
    chunks = []
    received = 0
    while received < nbytes:
        chunk = sock.recv(min(nbytes - received, 65536))
        if not chunk:
            raise ConnectionError("Socket closed during recv")
        chunks.append(chunk)
        received += len(chunk)
    return b"".join(chunks)


def try_backend(device, width, height, backend, name):
    """Try a single backend. Returns VideoCapture if it can capture a frame, else None."""
    t0 = time.perf_counter()
    cap = cv2.VideoCapture(device, backend)
    if not cap.isOpened():
        return None

    # Check current resolution before setting — cap.set() can trigger a full
    # camera reinit on MSMF (25+ seconds) so skip if already correct.
    cur_w = int(cap.get(cv2.CAP_PROP_FRAME_WIDTH))
    cur_h = int(cap.get(cv2.CAP_PROP_FRAME_HEIGHT))
    if cur_w != width or cur_h != height:
        cap.set(cv2.CAP_PROP_FRAME_WIDTH, width)
        cap.set(cv2.CAP_PROP_FRAME_HEIGHT, height)

    # Verify it can actually read a frame
    ret, _ = cap.read()
    if not ret:
        cap.release()
        return None

    w = int(cap.get(cv2.CAP_PROP_FRAME_WIDTH))
    h = int(cap.get(cv2.CAP_PROP_FRAME_HEIGHT))
    total = time.perf_counter() - t0
    print(f"Opened device {device} via {name}: {w}x{h} in {total:.2f}s")
    return cap


def open_camera_sync(device, width, height):
    """Try backends in order, return the first that works."""
    is_windows = sys.platform == "win32"
    backends = [
        (cv2.CAP_DSHOW, "DSHOW"),
        (cv2.CAP_MSMF, "MSMF"),
        (cv2.CAP_ANY, "ANY"),
    ] if is_windows else [
        (cv2.CAP_MSMF, "MSMF"),
        (cv2.CAP_DSHOW, "DSHOW"),
        (cv2.CAP_ANY, "ANY"),
    ]
    for backend, name in backends:
        cap = try_backend(device, width, height, backend, name)
        if cap is not None:
            return cap

    print(f"ERROR: Could not open webcam device {device} with any backend", file=sys.stderr)
    sys.exit(1)


class CameraThread:
    """Opens the webcam in a background thread so the TCP server can accept connections immediately."""

    def __init__(self, device, width, height):
        self.device = device
        self.width = width
        self.height = height
        self.cap = None
        self.lock = threading.Lock()  # Protects cap.read() — OpenCV isn't thread-safe
        self.ready = threading.Event()
        self.error = None
        self._thread = threading.Thread(target=self._open, daemon=True)
        self._thread.start()

    def _open(self):
        try:
            self.cap = open_camera_sync(self.device, self.width, self.height)
            self.ready.set()
        except SystemExit:
            self.error = f"Could not open webcam device {self.device}"
            self.ready.set()
        except Exception as e:
            self.error = str(e)
            self.ready.set()

    def wait(self, timeout=None):
        """Block until the camera is ready. Returns the VideoCapture or raises."""
        self.ready.wait(timeout)
        if self.error:
            raise RuntimeError(self.error)
        if self.cap is None:
            raise RuntimeError("Camera open timed out")
        return self.cap

    def read(self):
        """Thread-safe frame read. Returns (ret, frame)."""
        with self.lock:
            return self.cap.read()

    def get_if_ready(self):
        """Non-blocking: returns True if camera is ready, False otherwise."""
        return self.ready.is_set() and not self.error

    def release(self):
        """Release the camera."""
        with self.lock:
            if self.cap:
                self.cap.release()


def handle_client(conn, addr, camera, encode_params, args):
    """Handle a single client connection in its own thread."""
    frame_num = 0
    fps_t0 = time.perf_counter()
    try:
        while True:
            req = recvall(conn, 1)
            if req[0] != 0x01:
                break

            # Wait for camera if it's still opening
            if not camera.get_if_ready():
                camera.wait(timeout=60)

            ret, frame = camera.read()
            if not ret:
                # Camera failed — can't recover per-client, break
                break

            # Encode as JPEG
            ok, jpeg_buf = cv2.imencode(".jpg", frame, encode_params)
            if not ok:
                break
            jpeg_bytes = jpeg_buf.tobytes()
            fh, fw = frame.shape[:2]

            # Send: W, H, jpeg_len, jpeg_data
            header = struct.pack("<III", fw, fh, len(jpeg_bytes))
            sendall(conn, header)
            sendall(conn, jpeg_bytes)
            frame_num += 1

            if frame_num % 100 == 0:
                elapsed = time.perf_counter() - fps_t0
                fps = 100.0 / elapsed if elapsed > 0 else 0
                print(f"[{addr}] {frame_num} frames, {fps:.1f} fps")
                fps_t0 = time.perf_counter()

    except (ConnectionError, OSError):
        pass
    except RuntimeError as e:
        print(f"Camera error for {addr}: {e}", file=sys.stderr)
    finally:
        conn.close()


def main():
    args = parse_args()

    # Start TCP server first so clients can connect immediately
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    srv.bind((args.host, args.port))
    srv.listen(8)
    print(f"Server ready on {args.host}:{args.port}")

    # Open camera in background thread
    camera = CameraThread(args.device, args.width, args.height)

    encode_params = [cv2.IMWRITE_JPEG_QUALITY, args.quality]

    try:
        while True:
            conn, addr = srv.accept()
            conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            # Spawn a thread per client — all share the same camera
            t = threading.Thread(
                target=handle_client,
                args=(conn, addr, camera, encode_params, args),
                daemon=True,
            )
            t.start()

    except KeyboardInterrupt:
        print("Shutting down.")
    finally:
        camera.release()
        srv.close()


if __name__ == "__main__":
    main()
