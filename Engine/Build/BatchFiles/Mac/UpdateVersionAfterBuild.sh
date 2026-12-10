#!/bin/bash

# $1 is path to product directory (engine, program or project)
# $2 is the platform we are incrementing
# $3 is the changlist number if known
# $4 is an optional extra product dir to also receive the xcconfig (the engine dir,
#    which the generated Xcode project always #includes)

PRODUCT_NAME=$(basename "$1")
VERSION_FILE_DIR="$1/Build/$2"
VERSION_FILE="$VERSION_FILE_DIR/$PRODUCT_NAME.PackageVersionCounter"

# Read a counter file as a single clean N.N token, falling back to a safe
# default. Guards against partial/CRLF/empty reads from concurrent builds.
read_version() {
	local file="$1" value=""
	if [ -f "$file" ]; then
		value=$(head -n 1 "$file" | tr -d '[:space:]')
	fi
	if [[ ! "$value" =~ ^[0-9]+\.[0-9]+$ ]]; then
		value="0.1"
	fi
	printf '%s' "$value"
}

# Write content to a file atomically (temp in same dir + rename), so parallel
# arm64/x86_64 builds sharing this path can't interleave into a half-formed file.
write_atomic() {
	local dest="$1" content="$2" tmp
	mkdir -p "$(dirname "$dest")"
	tmp=$(mktemp "$dest.XXXXXX") || return 1
	# Validate the write; on failure clean up the temp and leave dest intact.
	if ! printf '%s' "$content" > "$tmp"; then
		rm -f "$tmp"
		return 1
	fi
	mv -f "$tmp" "$dest"
}

# default to 0 and require a numeric changelist
if [[ -z "$3" || ! "$3" =~ ^[0-9]+$ ]]; then
	CL=0
else
	CL=$3
fi

# increment the counter for the platform being built
VERSION=$(read_version "$VERSION_FILE")
IFS="." read -ra VERSION_ARRAY <<< "$VERSION"
write_atomic "$VERSION_FILE" "${VERSION_ARRAY[0]}.$((VERSION_ARRAY[1]+1))"

MAC_VERSION=$(read_version "$1/Build/Mac/$PRODUCT_NAME.PackageVersionCounter")
IOS_VERSION=$(read_version "$1/Build/IOS/$PRODUCT_NAME.PackageVersionCounter")
TVOS_VERSION=$(read_version "$1/Build/TVOS/$PRODUCT_NAME.PackageVersionCounter")
VISIONOS_VERSION=$(read_version "$1/Build/VisionOS/$PRODUCT_NAME.PackageVersionCounter")

# write out an xcconfig containing all platform build versions relative to the project
XCCONFIG_CONTENT="\
UE_MAC_BUILD_VERSION = $CL.$MAC_VERSION
UE_IOS_BUILD_VERSION = $CL.$IOS_VERSION
UE_TVOS_BUILD_VERSION = $CL.$TVOS_VERSION
UE_VISIONOS_BUILD_VERSION = $CL.$VISIONOS_VERSION
"
write_atomic "$1/Intermediate/Build/Versions.xcconfig" "$XCCONFIG_CONTENT"

# mirror the same content to the engine-dir copy the Xcode project always includes
if [ -n "$4" ]; then
	write_atomic "$4/Intermediate/Build/Versions.xcconfig" "$XCCONFIG_CONTENT"
fi
