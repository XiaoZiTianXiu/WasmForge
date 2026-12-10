#!/bin/bash
# Copyright Epic Games, Inc. All Rights Reserved.

# Builds ue_tint, the in-process shader translator ShaderFormatWGSL links on Mac, with BuildCMakeLib, as
# Build/BuildDawn.ps1 -UeLibrary -Prelink does for Win64: Dawn chromium/8059 (42d0e90fe355) + every
# Build/ThirdPartySource/dawn-tint-*.patch in name order + dawn-spirv-tools-0001 on third_party/spirv-tools/src. The Dawn
# checkout goes to src/ and is not checked in. UE 5.9: the shader format runs no Tint executable.
#
# The C API of dawn-tint-0022 (ue_tint.h) as one static archive
# (dawn-tint-0023) whose partial link (ld -r) runs the ThinLTO code generator over the bitcode of ue_tint.cc and every Tint,
# SPIRV-Tools and abseil object it needs, leaving only the six _UETint_* functions global (dawn-tint-0024); hidden
# visibility; PGO with Build/ThirdPartySource/tint-pgo/Mac/tint.profdata (UE_TINT_PGO_PROFILE=<file> uses another one).
# Output: lib/Mac/arm64/Release/libue_tint.a, universal (arm64 and x86_64, each built as above with the same profile and
# combined with lipo), and include/ue_tint.h. The gate harness against the archive and the tint executable of the same
# build stay in Saved/ue_tint (arm64) and Saved/ue_tint/x86_64:
#   Saved/ue_tint/ue_tint_harness_static gate Saved/ue_tint/tint <list of Output.spv> <jobs> <out folder>
# The Mac profile has no checkout root (Win64's has tint.profdata.root): clang names a local function after its source
# file's base name only, so the profile matches a checkout at any path, and builds from two paths are byte-identical.
# A profile that no longer matches the sources is ignored per function with -Wprofile-instr-out-of-date; the build counts
# the translation units that warn and fails above UE_TINT_PGO_MAX_OUT_OF_DATE (default 8; the checked-in profile, trained on
# the tint executable, leaves 6: four SPIRV-Tools files and the two harnesses, 7 functions).
# Training, after any change to the patches, Dawn or Xcode: "BuildForMac.sh library-train" builds the same tree's tint
# instrumented (-fprofile-instr-generate), Saved/ue_tint/tint.instrumented. Run it as a server over ShaderFormatWGSL's
# request lists of a full shader compile (one tint command line per line with RunTint's flags; both tiers, IR validation
# asserts on and off, and WGSL validation; it writes the profile when it exits at the end of its input), then merge:
#   LLVM_PROFILE_FILE=<dir>/tint-<list>.profraw tint.instrumented --server < <list>
#   xcrun llvm-profdata merge -o Build/ThirdPartySource/tint-pgo/Mac/tint.profdata <dir>/*.profraw

set -e
MODE=${1:-library}
case ${MODE} in library|library-train) ;; *) echo "usage: BuildForMac.sh [library|library-train]"; exit 1;; esac

TARGET=Tint
VERSION=chromium-8059
DAWN_BASE=42d0e90fe355
ARCH=arm64

LIB_ROOT=$(realpath "${0%/*}/../..")
ENGINE_ROOT=$(realpath "${0%/*}/../../../../../../../..")
PATCHES=${ENGINE_ROOT}/Platforms/Wasm/Build/ThirdPartySource
SRC=${LIB_ROOT}/src
# UE 5.9: ue_tint's build outputs (archive, harnesses, the same tree's tint: BuildCMakeLib deletes Intermediate), and the kit
# folder of the archive
UE_TINT_OUT=${LIB_ROOT}/Saved/ue_tint
UE_TINT_LIB=${LIB_ROOT}/lib/Mac/${ARCH}/Release
PROFILE=${UE_TINT_PGO_PROFILE-${PATCHES}/tint-pgo/Mac/tint.profdata}
MAX_OUT_OF_DATE=${UE_TINT_PGO_MAX_OUT_OF_DATE:-8}
# dawn-tint-0020 links mimalloc into the tint command when this is set at configure time: not in this kit
unset TINT_MIMALLOC_DIR

# The Command Line Tools SDK can be broken on new macOS releases; build with the engine's Xcode toolchain and SDK
export DEVELOPER_DIR=${DEVELOPER_DIR:-$(xcode-select -p)}
export CC="$(xcrun -f clang)" CXX="$(xcrun -f clang++)" SDKROOT="$(xcrun --sdk macosx --show-sdk-path)"

# UE 5.9: src/ may also be a git worktree (.git is a file)
if [ ! -e "${SRC}/.git" ]; then
	git clone --depth 1 --branch chromium/8059 https://dawn.googlesource.com/dawn "${SRC}"
fi
if ! git -C "${SRC}" merge-base --is-ancestor ${DAWN_BASE} HEAD; then
	echo "${SRC} is not chromium/8059 (${DAWN_BASE}) or a patch on it"; exit 1
fi
PATCH_COUNT() { git -C "${SRC}" rev-list --count ${DAWN_BASE}..HEAD; }
GIT_AM=(git -C "${SRC}" -c user.name=ue-build -c user.email=ue-build@localhost am)
SPVT=${SRC}/third_party/spirv-tools/src
SPVT_PATCH="opt: DefUseManager builds its user entries on first use"
# UE 5.9: clang takes __DATE__ and __TIME__ from SOURCE_DATE_EPOCH, here the commit time of chromium/8059 itself (not HEAD:
# git am stamps the patches with the time they were applied), so the same sources give the same bytes
export SOURCE_DATE_EPOCH=$(git -C "${SRC}" log -1 --format=%ct ${DAWN_BASE})

# Fetch the dependencies here rather than at configure (DAWN_FETCH_DEPENDENCIES=ON checks out the DEPS revision of any
# dependency whose HEAD differs, which would revert the spirv-tools patch), then patch spirv-tools
python3 "${SRC}/tools/fetch_dawn_dependencies.py" --directory "${SRC}"
if [ "$(git -C "${SPVT}" log -1 --format=%s)" != "${SPVT_PATCH}" ]; then
	git -C "${SPVT}" -c user.name=ue-build -c user.email=ue-build@localhost am "${PATCHES}"/dawn-spirv-tools-0001-*.patch
fi

# BuildDawn.ps1's Configure flags, Tint only; TintBuild.cmake adds the prefix map, the tint output path and the PGO options.
# UE 5.9: Dawn's static libraries go to Intermediate/lib: lib/ holds the kit's ue_tint libraries (Win64's and Mac's)
CMAKE_ADDITIONAL_ARGUMENTS="-DCMAKE_PROJECT_INCLUDE=${LIB_ROOT}/BuildForUE/Mac/TintBuild.cmake -DUE_PREFIX_MAP=${SRC} -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0 -DCMAKE_OSX_SYSROOT=${SDKROOT} -DCMAKE_C_COMPILER=${CC} -DCMAKE_CXX_COMPILER=${CXX} -DDAWN_FETCH_DEPENDENCIES=OFF -DDAWN_ENABLE_METAL=OFF -DDAWN_ENABLE_VULKAN=OFF -DDAWN_ENABLE_OPENGLES=OFF -DDAWN_ENABLE_DESKTOP_GL=OFF -DDAWN_ENABLE_NULL=ON -DTINT_BUILD_SPV_READER=ON -DTINT_BUILD_WGSL_WRITER=ON -DTINT_BUILD_CMD_TOOLS=ON -DDAWN_BUILD_SAMPLES=OFF -DTINT_BUILD_TESTS=OFF -DDAWN_BUILD_TESTS=OFF -DDAWN_BUILD_PROTOBUF=OFF"

# build_tint <make target> <more CMake arguments> [architecture, default arm64]
build_tint() {
	[ "$(git -C "${SPVT}" log -1 --format=%s)" = "${SPVT_PATCH}" ] || { echo "${SPVT} lost dawn-spirv-tools-0001"; exit 1; }
	LOG=$(mktemp)
	bash "${ENGINE_ROOT}/Build/BatchFiles/RunUAT.sh" BuildCMakeLib -TargetPlatform=Mac -TargetArchitecture=${3:-${ARCH}} -TargetLib=${TARGET} -TargetLibVersion=${VERSION} -TargetRootDir="${LIB_ROOT}" -TargetLibSourcePath="${SRC}" -TargetConfigs=Release -LibOutputPath=Intermediate/lib -BinOutputPath=bin -CMakeGenerator=Makefile -MakeTarget=$1 -CMakeAdditionalArguments="${CMAKE_ADDITIONAL_ARGUMENTS} $2" -SkipCreateChangelist 2>&1 | tee "${LOG}"
	[ "${PIPESTATUS[0]}" = 0 ] || exit 1
	[ "$(git -C "${SPVT}" log -1 --format=%s)" = "${SPVT_PATCH}" ] || { echo "${SPVT} lost dawn-spirv-tools-0001"; exit 1; }
	# clang, once per translation unit: "profile data may be out of date: of N functions, M have mismatched data that will
	# be ignored"
	OUT_OF_DATE_UNITS=$(grep -c "Wprofile-instr-out-of-date" "${LOG}" || true)
	OUT_OF_DATE=$(grep "Wprofile-instr-out-of-date" "${LOG}" | sed -E 's/.* ([0-9]+) ha(s|ve) mismatched.*/\1/' | awk '{s+=$1} END {print s+0}')
	rm -f "${LOG}"
}

# UE 5.9: ue_tint takes every dawn-tint patch, in name order (BuildDawn.ps1's Patch stage)
LIB_PATCHES=("${PATCHES}"/dawn-tint-*.patch)
if [ "$(PATCH_COUNT)" = "0" ]; then
	"${GIT_AM[@]}" "${LIB_PATCHES[@]}"
fi
if [ "$(PATCH_COUNT)" != "${#LIB_PATCHES[@]}" ]; then
	echo "${SRC} has $(PATCH_COUNT) commits over ${DAWN_BASE}; ue_tint needs exactly the ${#LIB_PATCHES[@]} dawn-tint patches (remove src/ to start over)"; exit 1
fi
LIB_ARGS="-DTINT_UE_LIBRARY=ON -DUE_TINT_BIN=${UE_TINT_OUT} -DCMAKE_C_VISIBILITY_PRESET=hidden -DCMAKE_CXX_VISIBILITY_PRESET=hidden -DCMAKE_VISIBILITY_INLINES_HIDDEN=ON"
rm -rf "${UE_TINT_OUT}"
if [ "${MODE}" = library-train ]; then
	build_tint tint_cmd_tint_cmd "${LIB_ARGS} -DUE_TINT_PGO_GENERATE=ON"
	mv "${UE_TINT_OUT}/tint" "${UE_TINT_OUT}/tint.instrumented"
	rm -rf "${LIB_ROOT}/Intermediate"
	file "${UE_TINT_OUT}/tint.instrumented"
	exit 0
fi
[ -f "${PROFILE}" ] || { echo "no profile ${PROFILE}"; exit 1; }
# UE 5.9: arm64 in Saved/ue_tint, then x86_64 in Saved/ue_tint/x86_64 (Mac x86_64 and universal targets link the archive
# too), from the same sources and profile
for LIB_ARCH in ${ARCH} x86_64; do
	LIB_OUT=${UE_TINT_OUT}; [ "${LIB_ARCH}" = "${ARCH}" ] || LIB_OUT=${UE_TINT_OUT}/${LIB_ARCH}
	build_tint ue_tint_all "${LIB_ARGS/${UE_TINT_OUT}/${LIB_OUT}} -DUE_TINT_PGO_PROFILE=$(realpath "${PROFILE}")" ${LIB_ARCH}
	echo "${LIB_ARCH}: profile out of date: ${OUT_OF_DATE_UNITS} translation units (limit ${MAX_OUT_OF_DATE}), ${OUT_OF_DATE} functions"
	[ "${OUT_OF_DATE_UNITS}" -le "${MAX_OUT_OF_DATE}" ] || { echo "${PROFILE} is out of date for ${OUT_OF_DATE_UNITS} ${LIB_ARCH} translation units: train a new one"; exit 1; }
	# Only the six C API functions are global
	GLOBALS=$(nm -gU "${LIB_OUT}/libue_tint.a" | grep -v -e "^$" -e ":$" || true)
	[ "$(echo "${GLOBALS}" | grep -c " T _UETint_")" = 6 ] && [ "$(echo "${GLOBALS}" | wc -l | tr -d ' ')" = 6 ] || { echo "${LIB_ARCH} libue_tint.a has other global symbols than the six _UETint_*:"; echo "${GLOBALS}"; exit 1; }
	rm -rf "${LIB_ROOT}/Intermediate"
done
mkdir -p "${UE_TINT_LIB}" "${LIB_ROOT}/include"
lipo -create "${UE_TINT_OUT}/libue_tint.a" "${UE_TINT_OUT}/x86_64/libue_tint.a" -output "${UE_TINT_LIB}/libue_tint.a"
lipo -info "${UE_TINT_LIB}/libue_tint.a"
cp "${SRC}/src/tint/ue/ue_tint.h" "${LIB_ROOT}/include/ue_tint.h"
# BuildCMakeLib deletes the build tree (Intermediate); the gate harness and the same tree's tint stay in Saved/ue_tint
rm -rf "${LIB_ROOT}/Intermediate"
cd "${ENGINE_ROOT}/Platforms/Wasm"
shasum "${UE_TINT_LIB#${PWD}/}/libue_tint.a" "${LIB_ROOT#${PWD}/}/include/ue_tint.h" | sed 's/  / */'
