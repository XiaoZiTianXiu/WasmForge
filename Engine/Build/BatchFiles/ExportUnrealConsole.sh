#!/usr/bin/env bash
## Copyright Epic Games, Inc. All Rights Reserved.
## Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
##
## Unreal Engine - Create UnrealConsole distribution directory (Linux / Mac).
##
## This script is expecting to live in <Engine>/Build/BatchFiles/, alongside the
## ExportUnrealConsole.bat sibling. See that file for the Windows equivalent.
##
##   $1 is the output directory path
##   $2 (optional) is the path to UnrealConsole; defaults to
##      Engine/Binaries/<Linux|Mac>/UnrealConsole
##
## NOTE: This is the minimum-viable Linux/Mac version. It intentionally skips
## the preflight, output-directory deletion, marker-file detection, and
## ancestor/descendant overlap guards that the .bat version applies. Once the
## happy path is verified end-to-end on Linux, the safety net can be ported.

set -euo pipefail

# -----------------------------------------------------------------------------
# Args + paths
# -----------------------------------------------------------------------------
if [[ $# -lt 1 ]]; then
    echo "Usage: $0 <OutputDirectory> [UnrealConsole-binary-path]" >&2
    exit 1
fi

SCRIPT_DIR="$( cd "$( dirname "${BASH_SOURCE[0]}" )" && pwd )"
ENGINEROOT="$( cd "$SCRIPT_DIR/../.." && pwd )"

# Make OUTDIR absolute (don't require it to exist yet — create as we go).
mkdir -p "$1"
OUTDIR="$( cd "$1" && pwd )"

case "$(uname -s)" in
    Linux*)   PLATFORM="Linux" ;;
    Darwin*)  PLATFORM="Mac" ;;
    *) echo "Unsupported platform: $(uname -s)" >&2; exit 1 ;;
esac

# The Python runtime's version and location come from Python3/python_versions.sh.
. "$ENGINEROOT/Source/ThirdParty/Python3/python_versions.sh"
python_versions "$PLATFORM" || exit 1

if [[ $# -ge 2 ]]; then
    UNREALCONSOLE_BIN="$2"
else
    UNREALCONSOLE_BIN="$ENGINEROOT/Binaries/$PLATFORM/UnrealConsole"
fi

if [[ ! -f "$UNREALCONSOLE_BIN" ]]; then
    echo "ERROR: UnrealConsole binary not found: $UNREALCONSOLE_BIN" >&2
    exit 1
fi

echo "Platform:   $PLATFORM"
echo "Engine:     $ENGINEROOT"
echo "Output:     $OUTDIR"
echo "Console:    $UNREALCONSOLE_BIN"

# -----------------------------------------------------------------------------
# Copy binaries
# -----------------------------------------------------------------------------
BINOUT="$OUTDIR/Engine/Binaries/$PLATFORM"
mkdir -p "$BINOUT"

cp -p "$UNREALCONSOLE_BIN" "$BINOUT/"

# Mac search dirs (relative to $ENGINEROOT). Order matters: first match wins.
# Used by both the otool-driven closure walker and the EXTRA_RUNTIME_LIBS_MAC
# resolver below, so they agree on where a dylib basename can live.
MAC_SEARCH_DIRS=(
    "Binaries/Mac"
    "Binaries/ThirdParty/ShaderConductor/Mac"
    "Binaries/ThirdParty/FreeImage/Mac"
    "Binaries/ThirdParty/FBX/2020.2/Mac"
    "Binaries/ThirdParty/Apple/MetalShaderConverter/Mac"
    "$PYTHON_BIN_REL/lib"
)

# Extra Mac runtime libs to stage in addition to the otool transitive closure.
# These are libs UnrealConsole loads via dlopen at runtime — they don't show
# up in `otool -L`, so the closure walker can't find them.
#
# Add specific filenames (NOT globs) — the whole point of this hook is to
# avoid the "stage 17 versions of the same library" trap. Each entry must
# resolve to exactly one file under MAC_SEARCH_DIRS or the script errors out.
# Each entry's own @rpath/ deps get walked too, so you don't need to list
# transitive deps manually.
#
# Examples (uncomment + tweak the version when a workflow needs them):
#   "liboo2texmac64.2.9.16.dylib"     # Oodle texture encoder — cook-time only
#   "libboost_python311-mt-a64.dylib" # boost-python C extension
EXTRA_RUNTIME_LIBS_MAC=()

# Mac: resolve a dylib basename against MAC_SEARCH_DIRS. On hit, print the
# absolute source path and return 0; on miss, return 1.
mac_find_lib() {
    local basename="$1" d
    for d in "${MAC_SEARCH_DIRS[@]}"; do
        if [[ -f "$ENGINEROOT/$d/$basename" ]]; then
            printf '%s\n' "$ENGINEROOT/$d/$basename"
            return 0
        fi
    done
    return 1
}

# Mac: stage a source path at its mirror location under OUTDIR/Engine/.
mac_stage_lib() {
    local src="$1"
    local rel="${src#$ENGINEROOT/}"
    local dst="$OUTDIR/Engine/$rel"
    mkdir -p "$(dirname "$dst")"
    cp -P "$src" "$dst"
}

# Mac: walk the @rpath/ dependency closure of one or more Mach-O binaries
# via `otool -L` and stage each referenced dylib. This replaces
# hand-maintained globs (which on Mac copied 30+ files including 17 oodle
# versions, 4 libtbb variants, debug bundles, etc.) with the exact set dyld
# will resolve at launch.
#
# Each argument is a seed binary already-staged on disk; the function does
# NOT stage the seeds themselves — caller is responsible for that. All
# seeds share a single seen-set so deps reached by multiple seeds are only
# staged once.
#
# Bash 3.2-compatible (stock macOS /bin/bash has no associative arrays).
# Debug symbols (.dSYM) are excluded automatically: otool only reads Mach-O
# files, and .dSYM bundles are directories of DWARF data — they never
# appear as dependencies, so they're never staged.
#
# Weak-linked deps that aren't on disk (libogg, libvorbis, libsndfile on
# this Fortnite tree) are noted and skipped; dyld tolerates missing weak
# deps. Hard-linked deps that resolve outside any search dir are a hard
# failure caught at launch, not here.
stage_rpath_closure() {
    local seen=" "
    local queue=("$@")
    while ((${#queue[@]} > 0)); do
        local cur="${queue[0]}"
        queue=("${queue[@]:1}")
        while IFS= read -r dep; do
            [[ -z "$dep" ]] && continue
            case "$seen" in *" $dep "*) continue;; esac
            seen="$seen$dep "
            local found
            if found=$(mac_find_lib "$dep"); then
                mac_stage_lib "$found"
                queue+=("$found")
            else
                echo "NOTE: dep '$dep' referenced by $(basename "$cur") not found in any search dir — assumed weak/optional, skipping." >&2
            fi
        done < <(otool -L "$cur" 2>/dev/null | awk 'NR>1 && /@rpath\// { n=split($1,a,"@rpath/"); print a[n] }')
    done
}

# Linux search dirs (relative to $ENGINEROOT). Parallel to MAC_SEARCH_DIRS;
# order matters: first match wins. Note the x86_64-unknown-linux-gnu
# arch-suffixed subdir convention for some libs (ShaderConductor, FBX,
# Embree) vs. flat layout for others (FreeImage, Intel/TBB).
LINUX_SEARCH_DIRS=(
    "Binaries/Linux"
    "Binaries/ThirdParty/ShaderConductor/Linux/x86_64-unknown-linux-gnu"
    "Binaries/ThirdParty/FreeImage/Linux"
    "Binaries/ThirdParty/FBX/2020.2/Linux/x86_64-unknown-linux-gnu"
    "Binaries/ThirdParty/Intel/TBB/Linux"
    "Binaries/ThirdParty/Intel/Embree/Embree3122/Linux/x86_64-unknown-linux-gnu"
    "$PYTHON_BIN_REL/lib"
)

# Extra Linux runtime libs to stage in addition to the readelf transitive
# closure. These are libs UnrealConsole loads via dlopen at runtime — they
# don't appear in NEEDED, so the closure walker can't find them.
#
# Add specific filenames (NOT globs) — same rationale as the Mac hook: one
# version per library, no glob blasts. Each entry must resolve to exactly
# one file under LINUX_SEARCH_DIRS or the script errors out. Each entry's
# own NEEDED deps get walked too, so don't list transitive deps manually.
#
# Examples (uncomment + adjust the version filename when a workflow needs them):
#   "libboost_python311.so.1.81.0"    # boost-python C extension
EXTRA_RUNTIME_LIBS_LINUX=(
    "liboo2texlinux64.2.9.16.so"      # Oodle texture encoder — version the engine dlopens
)

# Linux: resolve a so-name (basename) against LINUX_SEARCH_DIRS. On hit,
# print the absolute source path and return 0; on miss, return 1. A miss
# is silently treated as a system library (libc, libpthread, ld-linux,
# libgcc_s, libstdc++, etc. — those come from the distro, not our tree).
linux_find_lib() {
    local basename="$1" d
    for d in "${LINUX_SEARCH_DIRS[@]}"; do
        # -e (not -f): the on-disk match may itself be a symlink.
        if [[ -e "$ENGINEROOT/$d/$basename" ]]; then
            printf '%s\n' "$ENGINEROOT/$d/$basename"
            return 0
        fi
    done
    return 1
}

# Linux: stage a source path at its mirror location under OUTDIR/Engine/,
# preserving symlinks (cp -P). If the path is a symlink, also follow the
# chain and stage each link target until we hit a real file — ld.so needs
# every link in the chain present on disk (NEEDED libtbb.so.12 → readlink
# → libtbb.so.12.5 → real file).
linux_stage_lib() {
    local cur="$1"
    while :; do
        local rel="${cur#$ENGINEROOT/}"
        local dst="$OUTDIR/Engine/$rel"
        mkdir -p "$(dirname "$dst")"
        cp -P "$cur" "$dst"
        [[ -L "$cur" ]] || break
        local target
        target=$(readlink "$cur")
        case "$target" in
            /*) cur="$target" ;;
            *)  cur="$(dirname "$cur")/$target" ;;
        esac
        # Stop if the chain wandered outside our tree (symlink to /lib64 etc.)
        # or the next link is missing.
        [[ -e "$cur" ]] || break
        case "$cur" in "$ENGINEROOT"/*) ;; *) break ;; esac
    done
}

# Linux: walk the NEEDED dependency closure of one or more ELF binaries via
# `readelf -d` and stage each referenced .so. Mirrors stage_rpath_closure
# but for ELF / DT_NEEDED.
#
# readelf -d output for NEEDED entries looks like:
#   0x0000000000000001 (NEEDED)   Shared library: [libtbb.so.12]
# Parser strips the brackets from $NF and prints just the basename.
#
# Unresolved deps are silently skipped (assumed to be system libs from the
# distro). This differs from the Mac walker, which prints a NOTE: on Mac
# the @rpath/ prefix is an explicit signal that the dep should live in our
# tree, so a miss is suspicious; on Linux a NEEDED is just a bare name,
# and most names ARE distro-provided.
stage_elf_closure() {
    if ! command -v readelf >/dev/null 2>&1; then
        echo "ERROR: 'readelf' not found — required to walk Linux ELF deps. Install binutils." >&2
        exit 1
    fi
    local seen=" "
    local queue=("$@")
    while ((${#queue[@]} > 0)); do
        local cur="${queue[0]}"
        queue=("${queue[@]:1}")
        while IFS= read -r dep; do
            [[ -z "$dep" ]] && continue
            case "$seen" in *" $dep "*) continue;; esac
            seen="$seen$dep "
            local found
            if found=$(linux_find_lib "$dep"); then
                linux_stage_lib "$found"
                queue+=("$found")
            fi
        done < <(readelf -d "$cur" 2>/dev/null | awk '/\(NEEDED\)/ { gsub(/[\[\]]/, "", $NF); print $NF }')
    done
}

# Walk the dependency closure of UnrealConsole (+ any dlopen-only extras
# the user has listed) and stage every reachable shared lib. Replaces the
# old hand-maintained copy_glob + copy_tree_glob lists, which over-staged
# (multiple oodle versions, debug bundles, weakly-linked optionals).
case "$PLATFORM" in
    Linux)
        seed_extras=()
        if [[ ${#EXTRA_RUNTIME_LIBS_LINUX[@]} -gt 0 ]]; then
            for extra in "${EXTRA_RUNTIME_LIBS_LINUX[@]}"; do
                if found=$(linux_find_lib "$extra"); then
                    linux_stage_lib "$found"
                    seed_extras+=("$found")
                else
                    echo "ERROR: EXTRA_RUNTIME_LIBS_LINUX entry '$extra' not found in any of:" >&2
                    for d in "${LINUX_SEARCH_DIRS[@]}"; do
                        echo "  - $ENGINEROOT/$d" >&2
                    done
                    exit 1
                fi
            done
        fi
        stage_elf_closure "$UNREALCONSOLE_BIN" ${seed_extras[@]+"${seed_extras[@]}"}
        ;;
    Mac)
        seed_extras=()
        if [[ ${#EXTRA_RUNTIME_LIBS_MAC[@]} -gt 0 ]]; then
            for extra in "${EXTRA_RUNTIME_LIBS_MAC[@]}"; do
                if found=$(mac_find_lib "$extra"); then
                    mac_stage_lib "$found"
                    seed_extras+=("$found")
                else
                    echo "ERROR: EXTRA_RUNTIME_LIBS_MAC entry '$extra' not found in any of:" >&2
                    for d in "${MAC_SEARCH_DIRS[@]}"; do
                        echo "  - $ENGINEROOT/$d" >&2
                    done
                    exit 1
                fi
            done
        fi
        stage_rpath_closure "$UNREALCONSOLE_BIN" ${seed_extras[@]+"${seed_extras[@]}"}
        ;;
esac

# -----------------------------------------------------------------------------
# ThirdParty: Python3. UE's PythonScriptPlugin sets PYTHONHOME to
# Engine/Binaries/ThirdParty/Python3/<Platform>, so the embedded interpreter
# expects the stdlib under that home's lib/.
#
# Mirrors the Windows .bat: zip the pure-Python stdlib into lib/python<ver>.zip
# (CPython's zipimporter handles it transparently via the default sys.path),
# and keep lib-dynload/ loose because C extensions need to be mmap'd from
# real files on disk. Skips pkgconfig/ (dev-only), any python3.9/ leftovers
# on Linux, and the duplicate libpython at lib/ (the closure walker above
# already staged libpython3.11.so / .dylib).
#
# Same layout works on Linux and Mac because PYTHONHOME, the stdlib path,
# and lib-dynload conventions match. Source tree libpython filename differs
# (.so vs .dylib) but neither is touched here.
# -----------------------------------------------------------------------------
PY_VER_NUMERIC="$PYTHON_VERSION"  # matches libpython<ver>.{so,dylib}
PY_VER_FLAT="$PYTHON_TAG"         # zip naming convention: python<tag>.zip
PY_SRC_LIB="$PYTHON_BIN_DIR/lib"
PY_DST_LIB="$OUTDIR/Engine/$PYTHON_BIN_REL/lib"

if [[ ! -d "$PY_SRC_LIB/python$PY_VER_NUMERIC" ]]; then
    echo "ERROR: Python stdlib source not found: $PY_SRC_LIB/python$PY_VER_NUMERIC" >&2
    exit 1
fi
if ! command -v zip >/dev/null 2>&1; then
    echo "ERROR: 'zip' command not found — required to build python${PY_VER_FLAT}.zip" >&2
    exit 1
fi

mkdir -p "$PY_DST_LIB"

# Zip everything under lib/python3.11/ except lib-dynload/, __pycache__/, and
# *.pyc. Run from inside the source dir so paths in the zip are relative to
# the stdlib root (e.g. "json/__init__.py", not "python3.11/json/...").
# `-X` drops extra OS metadata for a smaller archive; `-9` is max compression.
(
    cd "$PY_SRC_LIB/python$PY_VER_NUMERIC"
    zip -r -X -9 "$PY_DST_LIB/python${PY_VER_FLAT}.zip" . \
        -x "__pycache__/*" "*/__pycache__/*" "*.pyc" "lib-dynload/*" >/dev/null
)

# lib-dynload/ stays loose — C extensions need real files on disk.
if command -v rsync >/dev/null 2>&1; then
    rsync -a --exclude="__pycache__" --exclude="*.pyc" \
        "$PY_SRC_LIB/python$PY_VER_NUMERIC/lib-dynload" \
        "$PY_DST_LIB/python$PY_VER_NUMERIC/"
else
    mkdir -p "$PY_DST_LIB/python$PY_VER_NUMERIC/lib-dynload"
    cp -RpP "$PY_SRC_LIB/python$PY_VER_NUMERIC/lib-dynload/." \
        "$PY_DST_LIB/python$PY_VER_NUMERIC/lib-dynload/"
    find "$PY_DST_LIB/python$PY_VER_NUMERIC/lib-dynload" -type d -name "__pycache__" -prune -exec rm -rf {} +
    find "$PY_DST_LIB/python$PY_VER_NUMERIC/lib-dynload" -name "*.pyc" -delete
fi

# -----------------------------------------------------------------------------
# Build UnrealPak manifest for Engine/Config + Engine/Config/<Platform>/
# -----------------------------------------------------------------------------
MANIFEST="$(mktemp)"
trap 'rm -f "$MANIFEST"' EXIT

# Top-level Config files (skip directories — those get covered explicitly below).
shopt -s nullglob
for f in "$ENGINEROOT/Config/"*; do
    [[ -f "$f" ]] || continue
    name="$(basename "$f")"
    printf '"%s" "../../../Engine/Config/%s"\n' "$f" "$name" >> "$MANIFEST"
done
shopt -u nullglob

# Platform Config tree (recursive). Engine/Config/Linux/* on Linux,
# Engine/Config/Mac/* on Mac.
PLATFORM_CONFIG="$ENGINEROOT/Config/$PLATFORM"
if [[ -d "$PLATFORM_CONFIG" ]]; then
    while IFS= read -r -d '' f; do
        rel="${f#$PLATFORM_CONFIG/}"
        printf '"%s" "../../../Engine/Config/%s/%s"\n' "$f" "$PLATFORM" "$rel" >> "$MANIFEST"
    done < <(find "$PLATFORM_CONFIG" -type f -print0)
fi

if [[ ! -s "$MANIFEST" ]]; then
    echo "ERROR: manifest is empty — no Config files enumerated." >&2
    exit 1
fi

# -----------------------------------------------------------------------------
# Create UnrealConsole.pak
# -----------------------------------------------------------------------------
PAKOUT="$OUTDIR/Engine/Programs/UnrealConsole/Content/Paks"
mkdir -p "$PAKOUT"
rm -f "$PAKOUT/UnrealConsole.pak"

UNREALPAK="$ENGINEROOT/Binaries/$PLATFORM/UnrealPak"
if [[ ! -x "$UNREALPAK" ]]; then
    echo "ERROR: UnrealPak not found or not executable: $UNREALPAK" >&2
    exit 1
fi
"$UNREALPAK" "$PAKOUT/UnrealConsole.pak" -Create="$MANIFEST"

# Make sure the staged binary is executable (cp -p preserves mode, but explicit
# is friendly when crossing filesystems that drop the bit).
chmod +x "$BINOUT/UnrealConsole" 2>/dev/null || true
[[ -f "$BINOUT/UnrealPak" ]] && chmod +x "$BINOUT/UnrealPak" 2>/dev/null || true

echo "Done. Exported to: $OUTDIR"
