# Copyright Epic Games, Inc. All Rights Reserved.
#
# Resolves where a Python version lives in the engine tree, from PythonVersions.txt next to this file.
# Scripts source this file and call python_versions instead of building Python paths themselves.
#
# Usage: . <path>/python_versions.sh
#        python_versions [<major.minor>] <Mac|Linux|Win64|WinArm64> || exit 1
#   With no version, uses DEFAULT_<platform> from PythonVersions.txt, else DEFAULT.
#
# Sets PYTHON_VERSION, PYTHON_TAG (e.g. 313), PYTHON_DIR (folder under Python3), PYTHON_ABI,
# PYTHON_PLATFORM, PYTHON_BIN_DIR, PYTHON_BIN_REL (PYTHON_BIN_DIR relative to Engine), PYTHON_SDK_DIR,
# PYTHON_EXE, PYTHON_INCLUDE, PYTHON_LIB
# (static library on Linux, import library on Windows) and PYTHON_SHARED_LIB.
# Returns 1 with a message for an unknown version or platform.

_PYV_HERE="$(cd "$(dirname "${BASH_SOURCE[0]:-$0}")" && pwd)"

_pyv_get() {
	# _pyv_get <key>: prints the value of <key> in PythonVersions.txt, or nothing.
	while IFS='=' read -r _pyv_k _pyv_v; do
		_pyv_k="${_pyv_k%$'\r'}"; _pyv_v="${_pyv_v%$'\r'}"
		case "$_pyv_k" in ''|'#'*) continue ;; esac
		if [ "$_pyv_k" = "$1" ]; then printf '%s' "$_pyv_v"; return 0; fi
	done < "$_PYV_HERE/PythonVersions.txt"
}

python_versions() {
	_pyv_ver=""; _pyv_plat="$1"
	if [ -n "$2" ]; then _pyv_ver="$1"; _pyv_plat="$2"; fi
	case "$_pyv_plat" in
		Mac|Linux|Win64|WinArm64) ;;
		*) echo "python_versions: unknown platform '$_pyv_plat'. Use Mac, Linux, Win64 or WinArm64." >&2; return 1 ;;
	esac
	if [ ! -f "$_PYV_HERE/PythonVersions.txt" ]; then
		echo "python_versions: $_PYV_HERE/PythonVersions.txt is missing." >&2; return 1
	fi
	[ -z "$_pyv_ver" ] && _pyv_ver="$(_pyv_get "DEFAULT_$_pyv_plat")"
	[ -z "$_pyv_ver" ] && _pyv_ver="$(_pyv_get DEFAULT)"
	PYTHON_DIR="$(_pyv_get "DIR_$_pyv_ver")"
	if [ -z "$PYTHON_DIR" ]; then
		echo "python_versions: Python '$_pyv_ver' isn't listed in $_PYV_HERE/PythonVersions.txt. Add a DIR_$_pyv_ver line first." >&2; return 1
	fi
	PYTHON_ABI="$(_pyv_get "ABI_$_pyv_ver")"; [ -z "$PYTHON_ABI" ] && PYTHON_ABI=versioned

	_pyv_engine="$(cd "$_PYV_HERE/../../.." && pwd)"
	_pyv_sub="$PYTHON_DIR/$_pyv_plat"; [ "$PYTHON_DIR" = "." ] && _pyv_sub="$_pyv_plat"

	PYTHON_VERSION="$_pyv_ver"
	PYTHON_TAG="$(printf '%s' "$_pyv_ver" | tr -d .)"
	PYTHON_PLATFORM="$_pyv_plat"
	PYTHON_BIN_REL="Binaries/ThirdParty/Python3/$_pyv_sub"
	PYTHON_BIN_DIR="$_pyv_engine/$PYTHON_BIN_REL"
	PYTHON_SDK_DIR="$_pyv_engine/Source/ThirdParty/Python3/$_pyv_sub"
	PYTHON_INCLUDE="$PYTHON_SDK_DIR/include"
	case "$_pyv_plat" in
		Mac)
			PYTHON_EXE="$PYTHON_BIN_DIR/bin/python3"
			PYTHON_LIB="$PYTHON_BIN_DIR/lib/libpython$_pyv_ver.dylib"
			PYTHON_SHARED_LIB="$PYTHON_LIB" ;;
		Linux)
			PYTHON_EXE="$PYTHON_BIN_DIR/bin/python3"
			PYTHON_LIB="$PYTHON_SDK_DIR/lib/libpython$_pyv_ver.a"
			PYTHON_SHARED_LIB="$PYTHON_BIN_DIR/lib/libpython$_pyv_ver.so" ;;
		*)
			PYTHON_EXE="$PYTHON_BIN_DIR/python.exe"
			PYTHON_LIB="$PYTHON_SDK_DIR/libs/python$PYTHON_TAG.lib"
			PYTHON_SHARED_LIB="$PYTHON_BIN_DIR/python$PYTHON_TAG.dll" ;;
	esac
	return 0
}
