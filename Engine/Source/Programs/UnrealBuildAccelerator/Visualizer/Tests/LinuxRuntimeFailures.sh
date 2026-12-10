#!/usr/bin/env bash
# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
# Optional runtime test, requiring a C compiler only for this fault injector.
# No system files/settings are modified and no display connection is needed.
set -euo pipefail
uba="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
binary="${1:-$uba/../../../Binaries/Linux/UnrealBuildAccelerator/UbaVisualizer}"
out="${2:-$uba/Codex/visualizer-runtime-failures}"
mkdir -p "$out"
"$binary" -check-runtime > "$out/preflight.log" 2>&1
"${CC:-cc}" -shared -fPIC "$uba/Visualizer/Tests/LinuxRuntimeFailures.c" -ldl -o "$out/hide-runtime.so"
# Each host only loads its own window-system libraries, so the backend is forced
# rather than auto-detected. FreeType is shared and is checked without a flag.
for entry in libwayland-client.so.0:-wayland libX11.so.6:-x11 libfreetype.so.6:; do
	library="${entry%:*}"
	flag="${entry#*:}"
	# --help must not need a desktop runtime. Check both early and partial load failure.
	env LD_PRELOAD="$out/hide-runtime.so" UBA_TEST_MISSING_RUNTIME="$library" "$binary" ${flag:+"$flag"} --help > "$out/help-$library.log"
	if env LD_PRELOAD="$out/hide-runtime.so" UBA_TEST_MISSING_RUNTIME="$library" "$binary" ${flag:+"$flag"} -check-runtime > "$out/$library.log" 2>&1; then
		echo "FAIL: missing $library was accepted" >&2; exit 1
	fi
	python3 - "$out/$library.log" "$library" <<'PY'
import pathlib
import sys
message = pathlib.Path(sys.argv[1]).read_text()
assert "Cannot load Linux visualizer runtime library " + sys.argv[2] in message, message
assert "not on the build farm" in message, message
PY
done
echo "PASS: help without desktop runtimes, missing-library diagnostics, partial-load cleanup"
