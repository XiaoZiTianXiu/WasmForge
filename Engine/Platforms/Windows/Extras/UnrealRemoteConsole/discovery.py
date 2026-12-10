"""
Windows (Win64) discovery backend for UE Remote Console.

The Win64 server (see Engine/Source/Runtime/Launch/Private/TcpRemoteConsole.cpp) is disabled by default
-RemoteConsolePort=N overrides the port, use  -RemoteConsoleIP=<addr> or -RemoteConsoleIP=all to enable 

Auto-discovered by the cross-platform entry point via:
    Engine/Platforms/Windows/Extras/UnrealRemoteConsole/discovery.py
"""

PLATFORM_NAME = "Windows"
PLATFORM_ALIASES = ["windows", "win64", "pc"]

DEFAULT_HOST = "127.0.0.1"
DEFAULT_PORT = 4600


def add_arguments(parser):
    """Add Win64-specific CLI arguments."""
    parser.add_argument("--win64-host", help=f"Win64 host (default {DEFAULT_HOST})")
    parser.add_argument("--win64-port", type=int, help=f"Win64 port (default {DEFAULT_PORT})")


def is_available():
    """Always available: probing localhost requires no SDK tooling."""
    return True


def discover(args=None, quiet=False):
    """Return one candidate at the requested or default host/port.
    """
    host = (getattr(args, "win64_host", None) if args else None) or DEFAULT_HOST
    port = (getattr(args, "win64_port", None) if args else None) or DEFAULT_PORT
    return [{"host": host, "port": port, "label": f"Win64@{host}"}]


def resolve(target_info):
    """Resolve a discovered target to (host, port, label)."""
    return (target_info["host"], target_info["port"], target_info.get("label", "Win64"))
