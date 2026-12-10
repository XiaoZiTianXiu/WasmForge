"""
Android discovery backend for UE Remote Console.

The Android server (see Engine/Source/Runtime/Launch/Private/TcpRemoteConsole.cpp)
is enabled by default in non-shipping builds and binds to loopback on the device.
Discovery tunnels the device-side port to the host with 'adb forward', so the game
needs no -RemoteConsoleIP argument. If the device runs with -RemoteConsolePort=N,
pass a matching --android-device-port N.

Auto-discovered by the cross-platform entry point via:
    Engine/Platforms/Android/Extras/UnrealRemoteConsole/discovery.py
"""

import os
import re
import shutil
import subprocess
import sys

PLATFORM_NAME = "Android"
PLATFORM_ALIASES = ["android"]

DEVICE_PORT = 4600
ADB_TIMEOUT_SECONDS = 5.0


def _find_adb():
    """Locate adb on PATH or in the Android SDK platform-tools."""
    adb = shutil.which("adb")
    if adb:
        return adb
    for env_var in ("ANDROID_HOME", "ANDROID_SDK_ROOT"):
        sdk = os.environ.get(env_var)
        if sdk:
            candidate = os.path.join(
                sdk, "platform-tools", "adb.exe" if os.name == "nt" else "adb")
            if os.path.isfile(candidate):
                return candidate
    return None


def _run_adb(adb_args):
    """Run adb with the given arguments. Returns stdout, or None on any failure."""
    adb = _find_adb()
    if not adb:
        return None
    try:
        result = subprocess.run([adb] + adb_args, capture_output=True, text=True,
                                timeout=ADB_TIMEOUT_SECONDS)
    except (OSError, subprocess.TimeoutExpired):
        return None
    if result.returncode != 0:
        return None
    return result.stdout


def add_arguments(parser):
    """Add Android-specific CLI arguments."""
    parser.add_argument("--android-serial",
                        help="Only connect to the device with this adb serial")
    parser.add_argument("--android-device-port", type=int,
                        help=f"Device-side remote console port (default {DEVICE_PORT})")


def is_available():
    """Available when adb can be located; no devices need to be attached yet."""
    return _find_adb() is not None


def _list_devices():
    """Return serials of devices in the 'device' state (skips offline/unauthorized)."""
    output = _run_adb(["devices"])
    if output is None:
        return []
    devices = []
    for line in output.splitlines()[1:]:  # First line is the header.
        parts = line.split()
        if len(parts) >= 2 and parts[1] == "device":
            devices.append(parts[0])
    return devices


def _ensure_forward(serial, device_port):
    """Return a host-side port forwarded to device_port, reusing an existing forward. """
    output = _run_adb(["-s", serial, "forward", "--list"]) or ""
    for line in output.splitlines():
        match = re.match(
            rf"^{re.escape(serial)}\s+tcp:(\d+)\s+tcp:{device_port}$", line.strip())
        if match:
            return int(match.group(1))

    # tcp:0 makes adb pick a free host port and print it.
    output = _run_adb(["-s", serial, "forward", "tcp:0", f"tcp:{device_port}"])
    if output is None:
        return None
    try:
        return int(output.strip())
    except ValueError:
        return None


def discover(args=None, quiet=False):
    """Return one candidate per attached device, tunnelled over adb forward."""
    if _find_adb() is None:
        if not quiet:
            print("Error: adb not found on PATH, ANDROID_HOME, or ANDROID_SDK_ROOT. "
                  "Install Android platform-tools to discover Android devices.",
                  file=sys.stderr)
        return []

    device_port = (getattr(args, "android_device_port", None) if args else None) or DEVICE_PORT
    serial_filter = getattr(args, "android_serial", None) if args else None

    targets = []
    for serial in _list_devices():
        if serial_filter and serial != serial_filter:
            continue
        local_port = _ensure_forward(serial, device_port)
        if local_port is None:
            continue
        targets.append({
            "host": "127.0.0.1",
            "port": local_port,
            "label": f"Android@{serial}",
        })
    return targets


def resolve(target_info):
    """Resolve a discovered target to (host, port, label)."""
    return (target_info["host"], target_info["port"], target_info.get("label", "Android"))
