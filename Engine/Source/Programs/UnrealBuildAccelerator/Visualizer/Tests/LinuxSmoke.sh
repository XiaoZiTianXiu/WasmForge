#!/usr/bin/env bash
# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
# Run inside a Wayland session/WSLg or an X11 display after
# RunUBT.bat UbaVisualizer Linux Development. The rendering tests use whichever
# window system the session provides; the failure tests force one explicitly.
set -euo pipefail
uba="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
binary="${1:-$uba/../../../Binaries/Linux/UnrealBuildAccelerator/UbaVisualizer}"
out="${2:-$uba/Codex/visualizer-linux-tests}"
mkdir -p "$out"
"$binary" --help > "$out/help.txt"
"$binary" -check-runtime > "$out/runtime.txt" 2>&1
readelf -d "$binary" > "$out/dynamic.txt"
python3 - "$out/dynamic.txt" <<'PY'
import pathlib
import sys
needed = [line for line in pathlib.Path(sys.argv[1]).read_text().splitlines() if "(NEEDED)" in line]
desktop = ("libwayland", "libEGL", "libGL.", "libfreetype", "libxkbcommon", "libX11")
assert not any(name in line for line in needed for name in desktop), "Desktop libraries must be runtime-loaded, not link inputs"
print("PASS: desktop libraries are not ELF link dependencies")
PY
"$binary" -live-test > "$out/live.log" 2>&1
if "$binary" -replay=invalid > "$out/invalid-argument.log" 2>&1; then
	echo "FAIL: invalid argument accepted" >&2; exit 1
fi
# Each host must report its own missing display, so force the backend instead of
# letting auto-detection fall through to the other one.
if env WAYLAND_DISPLAY=uba-nonexistent-wayland-display "$binary" -wayland -smoke-frames=1 > "$out/no-wayland-display.log" 2>&1; then
	echo "FAIL: missing Wayland display accepted" >&2; exit 1
fi
if env DISPLAY=:2147483647 "$binary" -x11 -smoke-frames=1 > "$out/no-x11-display.log" 2>&1; then
	echo "FAIL: missing X11 display accepted" >&2; exit 1
fi
python3 "$uba/Visualizer/Tests/generate_trace.py" "$out/overview.uba" --helpers 8 --lanes 12 --tasks-per-lane 12 --io --links
python3 "$uba/Visualizer/Tests/generate_trace.py" "$out/errors.uba" --helpers 3 --lanes 8 --tasks-per-lane 8 --errors 6 --diagnostics
"$binary" "-file=$out/overview.uba" "-config=$uba/Visualizer/Tests/overview.toml" \
	-self-test -smoke-frames=3 "-screenshot=$out/overview.ppm" > "$out/overview.log" 2>&1
"$binary" "-file=$out/overview.uba" "-config=$uba/Visualizer/Tests/labels-18.toml" \
	-smoke-frames=3 "-screenshot=$out/labels.ppm" > "$out/labels.log" 2>&1
"$binary" "-file=$out/errors.uba" "-config=$uba/Visualizer/Tests/errors-wide-dark.toml" \
	-smoke-frames=3 "-screenshot=$out/errors.ppm" > "$out/errors.log" 2>&1
"$binary" "-file=$out/overview.uba" -replay=2 "-config=$uba/Visualizer/Tests/panel.toml" \
	-smoke-frames=4 "-screenshot=$out/replay.ppm" > "$out/replay.log" 2>&1
if "$binary" "-file=$out/not-a-trace.uba" -smoke-frames=1 > "$out/missing-file.log" 2>&1; then
	echo "FAIL: missing trace accepted" >&2; exit 1
fi
bash "$uba/Visualizer/Tests/LinuxSettingsPersistence.sh" "$binary" "$out/settings"
echo "PASS: live shared-memory producers, argument/display/file failures, renderer/input regressions, overview, labels, errors and replay."
cat "$out/runtime.txt"
echo "Renderer and screenshots: $out"
