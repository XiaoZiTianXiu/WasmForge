#!/usr/bin/env bash
# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
# Fresh-process integration test. Uses a new profile directory; never touches
# the user's normal settings or source-tree fixture configs.
set -euo pipefail
uba="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
binary="${1:-$uba/../../../Binaries/Linux/UnrealBuildAccelerator/UbaVisualizer}"
out="${2:-$uba/Codex/visualizer-settings-tests}"
mkdir -p "$out"
out="$(cd -- "$out" && pwd)"
profile="$(mktemp -d "$out/profile.XXXXXX")"
export XDG_CONFIG_HOME="$profile/nested/config"
config="$XDG_CONFIG_HOME/UbaVisualizer/settings.toml"
python3 "$uba/Visualizer/Tests/generate_trace.py" "$out/settings.uba" --helpers 2 --lanes 4 --tasks-per-lane 4
for phase in write read disable read-disabled manual read-manual close read-close; do
	args=("-file=$out/settings.uba" "-settings-test=$phase")
	case "$phase" in
		write|disable|manual|close) args+=("-config=$config");;
		# Read phases intentionally resolve the default XDG path, not -config.
		read*) before="$(sha256sum "$config")";;
	esac
	"$binary" "${args[@]}" > "$out/$phase.log" 2>&1
	test -s "$config"
	case "$phase" in read*) test "$(sha256sum "$config")" = "$before";; esac
done
echo "PASS: menu wheel zoom, idle/close autosave, fresh-process XDG restore, window size, disabling autosave and explicit save"
echo "Isolated profile: $config"
