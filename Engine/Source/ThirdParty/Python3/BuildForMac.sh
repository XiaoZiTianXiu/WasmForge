#!/bin/bash
# Copyright Epic Games, Inc. All Rights Reserved.

set -e

LIBRARY_NAME="Python"

# Informational, for the usage message.
CURRENT_LIBRARY_VERSION=3.13.17

# --------------------------------------------------------------------------------
# Builds CPython for Unreal Engine on Mac with Xcode's clang, relocatable and universal2 by default,
# then installs it into the tree at the paths python_versions.sh gives for that version.
# The Mac counterpart of BuildForLinux.sh; it replaces the manual steps in CopyPythonInstall_Mac.command.
#
#  - Minimum macOS: MACOSX_DEPLOYMENT_TARGET, default Engine/Config/Mac/Mac_SDK.json's DeploymentTarget
#    (the VFX Reference Platform floor; 14.0 for CY2026). It can be lower than the engine's minimum, never higher.
#  - Xcode (or the Command Line Tools) must be in Engine/Config/Apple/Apple_SDK.json's MinVersion..MaxVersion.
#  - OpenSSL and zlib come from Engine/Source/ThirdParty. xz (liblzma) and SQLite are built from source here.
#    All of them are linked statically into the extension modules with their symbols hidden, so nothing is
#    loaded from outside the install and their symbols aren't exported into the editor process.
#    OpenSSL in particular is never loaded dynamically: macOS has its own libssl/libcrypto in /usr/lib, and the
#    checks fail the build if any module loads them (or the system's libz, liblzma or libsqlite3).
#  - libffi, bzip2, libuuid, ncurses and libedit are part of macOS (/usr/lib) and are linked dynamically; nothing
#    else from the system is allowed, and nothing from Homebrew, MacPorts or the build folders.
#  - _curses/_curses_panel and readline are built by default (PYTHON_OPTIONAL_MODULES below), linked to macOS's own
#    ncurses and libedit, so nothing extra is shipped. (Linux leaves them off: there they'd ship libraries.)
#    _dbm/_gdbm and _tkinter are never built.
#  - Install names are rewritten to @rpath and the binaries ad-hoc re-signed, so Python runs from wherever the
#    engine is installed. Symlinks become copies.
#  - The CPython source and all intermediate builds live under PYTHON_BUILD_ROOT, never in the engine tree.
#
# Output (via python_versions.sh, for <major.minor> of the version built):
#    $PYTHON_SDK_DIR/include/                  headers
#    $PYTHON_BIN_DIR/bin/                      python<X.Y> and python3 (rpath @executable_path/../lib)
#    $PYTHON_BIN_DIR/lib/                      libpython<X.Y>.dylib (linked by Python3.Build.cs), the stdlib and pip
#    $PYTHON_BIN_DIR/libpython<X.Y>.dylib      a copy, as in earlier Mac versions
#    $PYTHON_BIN_DIR/UE_BUILD_OPTIONS.txt      what this build includes
#
# The version's DIR_<X.Y> line must already be in PythonVersions.txt.
#
# Environment:
#    MACOSX_DEPLOYMENT_TARGET  Minimum macOS (default: Mac_SDK.json's DeploymentTarget).
#    DEVELOPER_DIR             Which Xcode or Command Line Tools to use (default: xcode-select's).
#    PYTHON_BUILD_ROOT         Scratch folder (default: $HOME/ue-python-build/<version>-mac). Keep it out of the
#                              engine tree and out of any Lore clone or Perforce workspace.
#    ALREADY_HAVE_SOURCES      1 to reuse the extracted sources in PYTHON_BUILD_ROOT/src.
#    SKIP_INSTALL              1 to build and check only, without copying into the engine tree.
#    PYTHON_OPTIONAL_MODULES   Optional modules to build, space separated (default: DEFAULT_OPTIONAL_MODULES
#                              below). "" builds none. Installing with anything other than the default needs
#                              ALLOW_NONDEFAULT_OPTIONS=1, so the checked-in binaries always match the script.
#    NUM_CPU                   Parallel jobs (default: all processors).
#
# After it runs: run CheckPythonVersions.py, restore any TPS file the copy removed, and run the
# Mac testing in the Python upgrade process (Leela, python-upgrade/process).
# --------------------------------------------------------------------------------

# Optional modules. On Mac both link libraries that are part of macOS (dynamically), so nothing extra is shipped
# and they're on by default (decided for CY2026). Linux leaves them off, because there they'd ship libraries.
#   ncurses  _curses, _curses_panel (/usr/lib/libncurses, libpanel)
#   libedit  readline (/usr/lib/libedit)
OPTIONAL_MODULES_KNOWN="ncurses libedit"
DEFAULT_OPTIONAL_MODULES="ncurses libedit"
NCURSES_MODULES="_curses _curses_panel"
LIBEDIT_MODULES="readline"

# Never built (decided for CY2026, see the Python upgrade journal on Leela):
#   _dbm, _gdbm  gdbm is GPL and Berkeley DB is AGPL. In 3.13 dbm and shelve default to dbm.sqlite3, which is built.
#   _tkinter     Tcl/Tk; use Qt for Python (PySide) for UI.
ALWAYS_DISABLED_MODULES="_dbm _gdbm _tkinter"

# Sources, pinned. The same versions and SHA-256s as BuildForLinux.sh (recorded there 2026-11-13); keep them in step.
PYTHON_SHA256_3_13_17=9cb057caa588f122577a5054a22531cd9c23ab6706f1a19bc95a55380a895177
XZ_VERSION=5.8.4
XZ_URL="https://github.com/tukaani-project/xz/releases/download/v$XZ_VERSION/xz-$XZ_VERSION.tar.gz"
XZ_SHA256=0014c7886930454fe8bd4228665b51af55eeae560ea135c9c4cd33f55b2591d9
SQLITE_VERSION=3540100
SQLITE_URL="https://sqlite.org/2026/sqlite-autoconf-$SQLITE_VERSION.tar.gz"
SQLITE_SHA256=926ef8d3eab93fbf6e06011901273eec076b25594a4e1cdadd50c987f4f6d64e

BUILD_SCRIPT_NAME="$(basename $BASH_SOURCE)"
BUILD_SCRIPT_DIR=`cd $(dirname "$BASH_SOURCE"); pwd`

UsageAndExit()
{
    echo "Build $LIBRARY_NAME for use with Unreal Engine on Mac"
    echo
    echo "Usage:"
    echo
    echo "    $BUILD_SCRIPT_NAME <$LIBRARY_NAME Version> [universal2|arm64|x86_64]"
    echo
    echo "Usage examples:"
    echo
    echo "    $BUILD_SCRIPT_NAME $CURRENT_LIBRARY_VERSION"
    echo "      -- Builds and installs $LIBRARY_NAME version $CURRENT_LIBRARY_VERSION, universal2 (what ships)."
    echo
    echo "    MACOSX_DEPLOYMENT_TARGET=15.0 SKIP_INSTALL=1 $BUILD_SCRIPT_NAME $CURRENT_LIBRARY_VERSION arm64"
    echo "      -- A quick native-only build for a newer minimum macOS, without touching the tree."
    echo
    exit 1
}

Log()
{
    echo [`date +"%r"`] "$@"
}

# Runs a build step with its output in $LOG_LOCATION/<name>.log, and shows the end of the log if it fails.
RunLogged()
{
    local name=$1; shift
    if ! "$@" > "$LOG_LOCATION/$name.log" 2>&1
    then
        echo "FAILED: $name. Last lines of $LOG_LOCATION/$name.log:"
        tail -40 "$LOG_LOCATION/$name.log"
        exit 1
    fi
}

# VersionAtLeast <a> <b>: true when version a >= b.
VersionAtLeast()
{
    [ "`printf '%s\n%s\n' "$1" "$2" | sort -V | head -1`" == "$2" ]
}

# --------------------------------------------------------------------------------
# Arguments and settings
# --------------------------------------------------------------------------------

LIBRARY_VERSION=$1
if [ -z "$LIBRARY_VERSION" ]
then
    UsageAndExit
fi

HOST_ARCH=`uname -m`
TARGET=${2:-universal2}
case "$TARGET" in
    universal2) ARCHS="arm64 x86_64" ;;
    arm64|x86_64)
        # A single-arch build runs configure's test programs, so it has to be the host's architecture.
        if [ "$TARGET" != "$HOST_ARCH" ]
        then
            echo "A single-architecture build has to match this machine ($HOST_ARCH). Use universal2 for both."
            exit 1
        fi
        ARCHS="$TARGET" ;;
    *) UsageAndExit ;;
esac

LIBRARY_MAJOR_MINOR=`echo $LIBRARY_VERSION | cut -d. -f1,2`
PYTHON_SHA256_VAR="PYTHON_SHA256_`echo $LIBRARY_VERSION | tr . _`"
PYTHON_SHA256="${!PYTHON_SHA256_VAR}"
if [ -z "$PYTHON_SHA256" ]
then
    echo "No SHA-256 is pinned for $LIBRARY_NAME $LIBRARY_VERSION. Add $PYTHON_SHA256_VAR to this script, from python.org's SPDX record."
    exit 1
fi

UE_MODULE_LOCATION=$BUILD_SCRIPT_DIR
UE_SOURCE_THIRD_PARTY_LOCATION=`cd $UE_MODULE_LOCATION/..; pwd`
UE_ENGINE_LOCATION=`cd $UE_SOURCE_THIRD_PARTY_LOCATION/../..; pwd`

# Destinations come from python_versions.sh, like the other Python build scripts.
. "$UE_MODULE_LOCATION/python_versions.sh"
python_versions "$LIBRARY_MAJOR_MINOR" Mac || exit 1

# Reads a "Key": "value" string from a JSON config (the engine's SDK files are flat enough for this).
JsonValue()
{
    sed -n 's/.*"'"$2"'"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p' "$1" | head -1
}

# Minimum macOS. "14.00" in Mac_SDK.json becomes 14.0.
MAC_SDK_JSON="$UE_ENGINE_LOCATION/Config/Mac/Mac_SDK.json"
ENGINE_DEPLOYMENT_TARGET=`JsonValue "$MAC_SDK_JSON" DeploymentTarget | awk -F. '{printf "%d.%d", $1, $2}'`
if [ -z "$ENGINE_DEPLOYMENT_TARGET" ]
then
    echo "Couldn't read DeploymentTarget from $MAC_SDK_JSON"
    exit 1
fi
MACOSX_DEPLOYMENT_TARGET=`echo ${MACOSX_DEPLOYMENT_TARGET:-$ENGINE_DEPLOYMENT_TARGET} | awk -F. '{printf "%d.%d", $1, $2}'`
if ! VersionAtLeast "$ENGINE_DEPLOYMENT_TARGET" "$MACOSX_DEPLOYMENT_TARGET"
then
    echo "MACOSX_DEPLOYMENT_TARGET ($MACOSX_DEPLOYMENT_TARGET) is newer than the engine's minimum macOS ($ENGINE_DEPLOYMENT_TARGET,"
    echo "$MAC_SDK_JSON), so the editor couldn't load this Python everywhere it runs."
    exit 1
fi
export MACOSX_DEPLOYMENT_TARGET

# The toolchain: Xcode or the Command Line Tools, within the range the engine supports.
APPLE_SDK_JSON="$UE_ENGINE_LOCATION/Config/Apple/Apple_SDK.json"
XCODE_MIN=`JsonValue "$APPLE_SDK_JSON" MinVersion`
XCODE_MAX=`JsonValue "$APPLE_SDK_JSON" MaxVersion`
DEVELOPER_LOCATION=`xcode-select -p`
if [ -n "$DEVELOPER_DIR" ]
then
    DEVELOPER_LOCATION="$DEVELOPER_DIR"
fi
case "$DEVELOPER_LOCATION" in
    */CommandLineTools)
        TOOLCHAIN_KIND="Command Line Tools"
        TOOLCHAIN_VERSION=`pkgutil --pkg-info=com.apple.pkg.CLTools_Executables 2>/dev/null | awk '/^version:/{print $2}' | cut -d. -f1-3` ;;
    *)
        TOOLCHAIN_KIND="Xcode"
        TOOLCHAIN_VERSION=`xcodebuild -version 2>/dev/null | awk '/^Xcode/{print $2}'` ;;
esac
if [ -z "$TOOLCHAIN_VERSION" ]
then
    echo "Couldn't find the version of the $TOOLCHAIN_KIND at $DEVELOPER_LOCATION."
    exit 1
fi
if ! VersionAtLeast "$TOOLCHAIN_VERSION" "$XCODE_MIN" || ! VersionAtLeast "$XCODE_MAX" "$TOOLCHAIN_VERSION"
then
    echo "$TOOLCHAIN_KIND $TOOLCHAIN_VERSION isn't in the range the engine supports ($XCODE_MIN to $XCODE_MAX, $APPLE_SDK_JSON)."
    echo "Install a supported one, or point DEVELOPER_DIR at it."
    exit 1
fi

SDK_PATH=`xcrun --sdk macosx --show-sdk-path`
SDK_VERSION=`xcrun --sdk macosx --show-sdk-version`
if ! VersionAtLeast "$SDK_VERSION" "$MACOSX_DEPLOYMENT_TARGET"
then
    echo "The macOS SDK ($SDK_VERSION) is older than MACOSX_DEPLOYMENT_TARGET ($MACOSX_DEPLOYMENT_TARGET)."
    exit 1
fi
export SDKROOT="$SDK_PATH"
export CC="`xcrun --sdk macosx -f clang`"
export CXX="`xcrun --sdk macosx -f clang++`"
LIPO="`xcrun -f lipo`"
INSTALL_NAME_TOOL="`xcrun -f install_name_tool`"
OTOOL="`xcrun -f otool`"
NM="`xcrun -f nm`"
CODESIGN=/usr/bin/codesign

ArchFlags()
{
    local flags=""
    for arch in "$@"; do flags="$flags -arch $arch"; done
    echo $flags
}
MIN_FLAG="-mmacosx-version-min=$MACOSX_DEPLOYMENT_TARGET"

# The engine's OpenSSL and zlib.
OPENSSL_VERSION=1.1.1t
OPENSSL_LOCATION="$UE_SOURCE_THIRD_PARTY_LOCATION/OpenSSL/$OPENSSL_VERSION"
OPENSSL_INCLUDE_LOCATION="$OPENSSL_LOCATION/include/Mac"
OPENSSL_LIB_LOCATION="$OPENSSL_LOCATION/lib/Mac"
ZLIB_LOCATION="$UE_SOURCE_THIRD_PARTY_LOCATION/zlib/1.3"
ZLIB_INCLUDE_LOCATION="$ZLIB_LOCATION/include"
ZLIB_LIB_LOCATION="$ZLIB_LOCATION/lib/Mac/Release/libz.a"

for f in "$OPENSSL_INCLUDE_LOCATION/openssl/ssl.h" "$OPENSSL_LIB_LOCATION/libssl.a" "$OPENSSL_LIB_LOCATION/libcrypto.a" "$ZLIB_INCLUDE_LOCATION/zlib.h" "$ZLIB_LIB_LOCATION"
do
    [ -f "$f" ] || { echo "Missing engine dependency: $f"; exit 1; }
done
for f in "$OPENSSL_LIB_LOCATION/libssl.a" "$OPENSSL_LIB_LOCATION/libcrypto.a" "$ZLIB_LIB_LOCATION"
do
    for arch in $ARCHS
    do
        "$LIPO" "$f" -verify_arch $arch 2>/dev/null || { echo "$f has no $arch slice."; exit 1; }
    done
done

PYTHON_BUILD_ROOT="${PYTHON_BUILD_ROOT:-$HOME/ue-python-build/$LIBRARY_VERSION-mac}"
mkdir -p "$PYTHON_BUILD_ROOT"
PYTHON_BUILD_ROOT=`cd "$PYTHON_BUILD_ROOT"; pwd -P`
REAL_ENGINE_LOCATION=`cd "$UE_ENGINE_LOCATION"; pwd -P`
case "$PYTHON_BUILD_ROOT/" in
    "$REAL_ENGINE_LOCATION"/*|"`dirname "$REAL_ENGINE_LOCATION"`"/*)
        echo "PYTHON_BUILD_ROOT ($PYTHON_BUILD_ROOT) is inside the engine tree. Put it somewhere else."
        exit 1 ;;
esac

DOWNLOAD_LOCATION="$PYTHON_BUILD_ROOT/downloads"
SOURCE_LOCATION="$PYTHON_BUILD_ROOT/src"
DEPS_LOCATION="$PYTHON_BUILD_ROOT/deps"
INSTALL_LOCATION="$PYTHON_BUILD_ROOT/install"
STAGE_LOCATION="$PYTHON_BUILD_ROOT/stage"
LOG_LOCATION="$PYTHON_BUILD_ROOT/logs"
PYTHON_SOURCE_LOCATION="$SOURCE_LOCATION/Python-$LIBRARY_VERSION"

NUM_CPU=${NUM_CPU:-`sysctl -n hw.ncpu`}

# Optional modules: unset means the default; an empty value means none.
OPTIONAL_MODULES=`echo ${PYTHON_OPTIONAL_MODULES-$DEFAULT_OPTIONAL_MODULES} | tr ' ' '\n' | sort -u | xargs`
for option in $OPTIONAL_MODULES
do
    if ! echo " $OPTIONAL_MODULES_KNOWN " | grep -q " $option "
    then
        echo "Unknown optional module '$option' in PYTHON_OPTIONAL_MODULES (known: $OPTIONAL_MODULES_KNOWN)."
        exit 1
    fi
done
OptionOn()
{
    echo " $OPTIONAL_MODULES " | grep -q " $1 "
}
DISABLED_MODULES="$ALWAYS_DISABLED_MODULES"
OptionOn ncurses || DISABLED_MODULES="$DISABLED_MODULES $NCURSES_MODULES"
OptionOn libedit || DISABLED_MODULES="$DISABLED_MODULES $LIBEDIT_MODULES"
DEFAULT_SORTED=`echo $DEFAULT_OPTIONAL_MODULES | tr ' ' '\n' | sort -u | xargs`
if [ "$OPTIONAL_MODULES" != "$DEFAULT_SORTED" ] && [ "$SKIP_INSTALL" != "1" ] && [ "$ALLOW_NONDEFAULT_OPTIONS" != "1" ]
then
    echo "PYTHON_OPTIONAL_MODULES (\"$OPTIONAL_MODULES\") isn't the default (\"$DEFAULT_SORTED\"), so the result wouldn't match"
    echo "what this script builds for everyone else. Use SKIP_INSTALL=1 to try it, or ALLOW_NONDEFAULT_OPTIONS=1 to install it anyway."
    exit 1
fi
if [ "$TARGET" != "universal2" ] && [ "$SKIP_INSTALL" != "1" ] && [ "$ALLOW_NONDEFAULT_OPTIONS" != "1" ]
then
    echo "The engine ships universal2. Use SKIP_INSTALL=1 for a $TARGET-only build, or ALLOW_NONDEFAULT_OPTIONS=1 to install it anyway."
    exit 1
fi

Log Building $LIBRARY_NAME for Unreal Engine
echo "    Version   : $LIBRARY_VERSION ($PYTHON_VERSION in PythonVersions.txt, folder $PYTHON_DIR)"
echo "    Target    : $TARGET ($ARCHS), macOS $MACOSX_DEPLOYMENT_TARGET or later (engine minimum $ENGINE_DEPLOYMENT_TARGET)"
echo "    Toolchain : $TOOLCHAIN_KIND $TOOLCHAIN_VERSION ($DEVELOPER_LOCATION), SDK $SDK_VERSION"
echo "    Scratch   : $PYTHON_BUILD_ROOT"
echo "    Runtime   : $PYTHON_BIN_DIR"
echo "    SDK       : $PYTHON_SDK_DIR"
echo "    Optional  : ${OPTIONAL_MODULES:-none} (default: ${DEFAULT_SORTED:-none})"
echo "    Disabled  : $DISABLED_MODULES"

# --------------------------------------------------------------------------------
# Sources
# --------------------------------------------------------------------------------

Sha256()
{
    shasum -a 256 "$1" | cut -d' ' -f1
}

Download()
{
    # Download <url> <sha256>: fetches into $DOWNLOAD_LOCATION unless a file with that hash is already there.
    local url=$1 sha=$2 file="$DOWNLOAD_LOCATION/`basename $1`"
    if [ ! -f "$file" ] || [ "`Sha256 "$file"`" != "$sha" ]
    then
        Log Downloading $url...
        curl -# -f -L -o "$file" "$url"
    fi
    local actual=`Sha256 "$file"`
    if [ "$actual" != "$sha" ]
    then
        echo "SHA-256 mismatch for $file: expected $sha, got $actual"
        rm -f "$file"
        exit 1
    fi
    echo "    $sha  `basename $file`"
}

if [ "$ALREADY_HAVE_SOURCES" != "1" ]
then
    rm -rf "$SOURCE_LOCATION" "$DEPS_LOCATION" "$INSTALL_LOCATION" "$STAGE_LOCATION" "$LOG_LOCATION"
    mkdir -p "$DOWNLOAD_LOCATION" "$SOURCE_LOCATION"

    Download "https://www.python.org/ftp/python/$LIBRARY_VERSION/Python-$LIBRARY_VERSION.tgz" $PYTHON_SHA256
    Download "$XZ_URL" $XZ_SHA256
    Download "$SQLITE_URL" $SQLITE_SHA256

    Log Extracting sources...
    for f in "$DOWNLOAD_LOCATION"/*
    do
        tar -xf "$f" -C "$SOURCE_LOCATION"
    done
else
    Log Reusing the sources in $SOURCE_LOCATION
    rm -rf "$DEPS_LOCATION" "$INSTALL_LOCATION" "$STAGE_LOCATION" "$LOG_LOCATION"
fi

mkdir -p "$DEPS_LOCATION/include" "$DEPS_LOCATION/lib" "$LOG_LOCATION"

# --------------------------------------------------------------------------------
# Static dependencies, one build per architecture, then lipo'd together
# --------------------------------------------------------------------------------

# xz: autotools, so one configure per architecture (cross-configured for the non-host one).
for arch in $ARCHS
do
    Log Building xz for $arch...
    build_dir="$PYTHON_BUILD_ROOT/build-xz-$arch"
    rm -rf "$build_dir"; mkdir -p "$build_dir"
    pushd "$build_dir" > /dev/null
    host_arg=""
    [ "$arch" != "$HOST_ARCH" ] && host_arg="--host=$arch-apple-darwin"
    [ "$arch" == "arm64" ] && [ -n "$host_arg" ] && host_arg="--host=aarch64-apple-darwin"
    RunLogged xz-$arch-configure "$SOURCE_LOCATION/xz-$XZ_VERSION/configure" --prefix="$DEPS_LOCATION/$arch" $host_arg \
        --disable-shared --enable-static --with-pic --disable-xz --disable-xzdec --disable-lzmadec \
        --disable-lzmainfo --disable-lzma-links --disable-scripts --disable-doc --disable-nls \
        CFLAGS="-arch $arch $MIN_FLAG -O2 -fPIC" LDFLAGS="-arch $arch $MIN_FLAG"
    RunLogged xz-$arch-make make -j$NUM_CPU
    RunLogged xz-$arch-install make install
    popd > /dev/null
done

# SQLite: the amalgamation compiled directly, with the options python.org's builds use.
SQLITE_DEFINES="-DSQLITE_ENABLE_FTS3 -DSQLITE_ENABLE_FTS3_PARENTHESIS -DSQLITE_ENABLE_FTS4 -DSQLITE_ENABLE_FTS5 \
    -DSQLITE_ENABLE_RTREE -DSQLITE_ENABLE_MATH_FUNCTIONS -DSQLITE_ENABLE_LOAD_EXTENSION=1 \
    -DSQLITE_OMIT_AUTOINIT -DSQLITE_TCL=0 -DSQLITE_THREADSAFE=1"
for arch in $ARCHS
do
    Log Building SQLite for $arch...
    mkdir -p "$DEPS_LOCATION/$arch/lib"
    RunLogged sqlite-$arch-compile "$CC" -arch $arch $MIN_FLAG -O2 -fPIC $SQLITE_DEFINES \
        -c "$SOURCE_LOCATION/sqlite-autoconf-$SQLITE_VERSION/sqlite3.c" -o "$DEPS_LOCATION/$arch/sqlite3.o"
    rm -f "$DEPS_LOCATION/$arch/lib/libsqlite3.a"
    RunLogged sqlite-$arch-archive libtool -static -o "$DEPS_LOCATION/$arch/lib/libsqlite3.a" "$DEPS_LOCATION/$arch/sqlite3.o"
done
cp "$SOURCE_LOCATION/sqlite-autoconf-$SQLITE_VERSION"/sqlite3.h "$SOURCE_LOCATION/sqlite-autoconf-$SQLITE_VERSION"/sqlite3ext.h "$DEPS_LOCATION/include/"

# One universal copy of each library, and xz's headers (the same for every architecture).
FIRST_ARCH=`echo $ARCHS | cut -d' ' -f1`
cp -R "$DEPS_LOCATION/$FIRST_ARCH/include"/. "$DEPS_LOCATION/include/"
for lib in liblzma.a libsqlite3.a
do
    inputs=""
    for arch in $ARCHS; do inputs="$inputs $DEPS_LOCATION/$arch/lib/$lib"; done
    "$LIPO" -create $inputs -output "$DEPS_LOCATION/lib/$lib"
done

# The engine's OpenSSL and zlib, each in its own folder holding only the static library, so -l finds the .a
# rather than the SDK's dylib.
OPENSSL_STAGE_LOCATION="$DEPS_LOCATION/openssl"
mkdir -p "$OPENSSL_STAGE_LOCATION/lib"
ln -sfn "$OPENSSL_INCLUDE_LOCATION" "$OPENSSL_STAGE_LOCATION/include"
cp "$OPENSSL_LIB_LOCATION/libssl.a" "$OPENSSL_LIB_LOCATION/libcrypto.a" "$OPENSSL_STAGE_LOCATION/lib/"
ZLIB_STAGE_LOCATION="$DEPS_LOCATION/zlib"
mkdir -p "$ZLIB_STAGE_LOCATION/lib"
cp "$ZLIB_LIB_LOCATION" "$ZLIB_STAGE_LOCATION/lib/libz.a"

# --------------------------------------------------------------------------------
# CPython
# --------------------------------------------------------------------------------

# A static library, as -L<dir> -hidden-l<name>: linked in, with its symbols kept out of the export table of
# whatever links it (ld64's equivalent of --exclude-libs).
StaticLib()
{
    local name=`basename $1 .a`
    echo "-L`dirname $1` -Wl,-hidden-l${name#lib}"
}

# The optional modules link macOS's own libraries; there's no pkg-config, so the flags are given directly.
OPTIONAL_CONFIGURE_ARGS=()
if OptionOn ncurses
then
    OPTIONAL_CONFIGURE_ARGS+=(CURSES_CFLAGS="-D_XOPEN_SOURCE_EXTENDED" CURSES_LIBS="-lncurses"
        PANEL_CFLAGS="-D_XOPEN_SOURCE_EXTENDED" PANEL_LIBS="-lpanel -lncurses")
fi
if OptionOn libedit
then
    OPTIONAL_CONFIGURE_ARGS+=(--with-readline=editline LIBEDIT_CFLAGS="" LIBEDIT_LIBS="-ledit")
else
    OPTIONAL_CONFIGURE_ARGS+=(--without-readline)
fi

UNIVERSAL_CONFIGURE_ARGS=()
if [ "$TARGET" == "universal2" ]
then
    UNIVERSAL_CONFIGURE_ARGS+=(--enable-universalsdk="$SDK_PATH" --with-universal-archs=universal2)
    ARCH_CFLAGS=""
else
    ARCH_CFLAGS="-arch $TARGET"
fi

pushd "$PYTHON_SOURCE_LOCATION" > /dev/null

if [ -f Makefile ]
then
    make distclean > /dev/null 2>&1 || true
fi

# OpenSSL linked statically and hidden (the Setup.local block CopyPythonInstall_Mac.command described); then the
# disabled modules.
( cat <<_EOF_
# Auto-generated by script: $BUILD_SCRIPT_DIR/$BUILD_SCRIPT_NAME
# Shared, like the rest of lib-dynload (Setup.local's default is to build into libpython).
*shared*
_ssl _ssl.c -I$OPENSSL_STAGE_LOCATION/include -L$OPENSSL_STAGE_LOCATION/lib -Wl,-hidden-lssl -Wl,-hidden-lcrypto
_hashlib _hashopenssl.c -I$OPENSSL_STAGE_LOCATION/include -L$OPENSSL_STAGE_LOCATION/lib -Wl,-hidden-lcrypto

*disabled*
`echo $DISABLED_MODULES | tr ' ' '\n'`
_EOF_
) > Modules/Setup.local

Log Configuring $LIBRARY_NAME $LIBRARY_VERSION...
# libffi, bzip2 and libuuid are macOS's own (configure finds them in the SDK). The bundled libmpdec is used,
# as there's no system one.
RunLogged python-configure ./configure \
    --prefix="$INSTALL_LOCATION" \
    --enable-shared \
    --enable-optimizations \
    --with-computed-gotos \
    --enable-ipv6 \
    --with-ensurepip=install \
    --with-openssl="$OPENSSL_STAGE_LOCATION" \
    --with-openssl-rpath=no \
    --without-system-libmpdec \
    "${UNIVERSAL_CONFIGURE_ARGS[@]}" \
    "${OPTIONAL_CONFIGURE_ARGS[@]}" \
    MACOSX_DEPLOYMENT_TARGET="$MACOSX_DEPLOYMENT_TARGET" \
    CFLAGS="$ARCH_CFLAGS -fPIC" \
    LDFLAGS="$ARCH_CFLAGS" \
    LIBLZMA_CFLAGS="-I$DEPS_LOCATION/include" LIBLZMA_LIBS="`StaticLib $DEPS_LOCATION/lib/liblzma.a`" \
    LIBSQLITE3_CFLAGS="-I$DEPS_LOCATION/include" LIBSQLITE3_LIBS="`StaticLib $DEPS_LOCATION/lib/libsqlite3.a`" \
    ZLIB_CFLAGS="-I$ZLIB_INCLUDE_LOCATION" ZLIB_LIBS="`StaticLib $ZLIB_STAGE_LOCATION/lib/libz.a`"

Log Building $LIBRARY_NAME $LIBRARY_VERSION, with profile-guided optimization \(runs part of the test suite\)...
RunLogged python-make make -j$NUM_CPU

Log Installing $LIBRARY_NAME $LIBRARY_VERSION into $INSTALL_LOCATION...
RunLogged python-install make install

popd > /dev/null

# --------------------------------------------------------------------------------
# Stage: the layout that goes into the tree, made relocatable
# --------------------------------------------------------------------------------

Log Staging and making it relocatable...
STAGE_LIB_LOCATION="$STAGE_LOCATION/lib"
STAGE_STDLIB_LOCATION="$STAGE_LIB_LOCATION/python$PYTHON_VERSION"
STAGE_EXE="$STAGE_LOCATION/bin/python$PYTHON_VERSION"
STAGE_DYLIB="$STAGE_LIB_LOCATION/libpython$PYTHON_VERSION.dylib"

rm -rf "$STAGE_LOCATION"
mkdir -p "$STAGE_LOCATION"
# Symlinks become copies (-L): they don't survive every platform's source control.
cp -RL "$INSTALL_LOCATION/bin" "$INSTALL_LOCATION/lib" "$INSTALL_LOCATION/include" "$STAGE_LOCATION/"

# Not shipped: the test suite and its extension modules, byte code, static libraries and pkg-config files
# (they name the build folder).
rm -rf "$STAGE_STDLIB_LOCATION/test" "$STAGE_STDLIB_LOCATION/idlelib/idle_test" "$STAGE_LIB_LOCATION/pkgconfig"
# A universal2 build also installs Intel-only launchers (python3-intel64) for forcing x86_64 under Rosetta; the engine
# doesn't use them.
rm -f "$STAGE_LOCATION"/bin/*-intel64
rm -f "$STAGE_STDLIB_LOCATION"/lib-dynload/{_test,_ctypes_test,_xxtestfuzz,xxlimited,xxsubtype}*.so
find "$STAGE_LOCATION" -name __pycache__ -type d -prune -exec rm -rf {} +
find "$STAGE_LOCATION" \( -name '*.pyc' -o -name '*.pyo' -o -name '*.a' \) -delete
# config-<X.Y>-darwin holds the build's Makefile and libpython link; keep the Makefile (sysconfig reads it), drop
# the library copy.
rm -f "$STAGE_STDLIB_LOCATION"/config-$PYTHON_VERSION-darwin/libpython$PYTHON_VERSION.*

# Install names: @rpath for libpython, and the executable finds it in ../lib.
"$INSTALL_NAME_TOOL" -id @rpath/libpython$PYTHON_VERSION.dylib "$STAGE_DYLIB"
for f in "$STAGE_LOCATION"/bin/*
do
    file "$f" | grep -q 'Mach-O' || continue
    if "$OTOOL" -L "$f" | grep -qF "$INSTALL_LOCATION/lib/libpython$PYTHON_VERSION.dylib"
    then
        "$INSTALL_NAME_TOOL" -change "$INSTALL_LOCATION/lib/libpython$PYTHON_VERSION.dylib" @rpath/libpython$PYTHON_VERSION.dylib "$f"
    fi
    if ! "$OTOOL" -l "$f" | grep -A2 LC_RPATH | grep -q '@executable_path/../lib'
    then
        "$INSTALL_NAME_TOOL" -add_rpath @executable_path/../lib "$f"
    fi
done

# The scripts in bin/ start with the build prefix; point them at the python next to them.
for f in "$STAGE_LOCATION"/bin/*
do
    if head -c 2 "$f" | grep -q '#!'
    then
        sed -i '' "1s|^#!.*python.*$|#!/bin/sh\\
\"exec\" \"\`dirname \$0\`/python$PYTHON_VERSION\" \"\$0\" \"\$@\"|" "$f"
    fi
done

# Editing a Mach-O breaks its signature, and arm64 won't run an unsigned binary: re-sign everything ad hoc.
find "$STAGE_LOCATION" -type f \( -name '*.so' -o -name '*.dylib' -o -perm -u+x \) | while read f
do
    if file "$f" | grep -q 'Mach-O'
    then
        "$CODESIGN" --force --sign - "$f" 2> /dev/null
    fi
done

# --------------------------------------------------------------------------------
# Checks, on the staged copy before it goes into the tree
# --------------------------------------------------------------------------------

Log Checking the build...
CHECK_FAILED=0
MACHO_FILES=`find "$STAGE_LOCATION" -type f | while read f; do if file "$f" | grep -q 'Mach-O'; then echo "$f"; fi; done`

for f in $MACHO_FILES
do
    rel="${f#$STAGE_LOCATION/}"

    # Every architecture is there.
    for arch in $ARCHS
    do
        if ! "$LIPO" "$f" -verify_arch $arch 2>/dev/null
        then
            echo "    $rel has no $arch slice."
            CHECK_FAILED=1
        fi
    done

    # Built for the minimum macOS, no newer.
    for minos in `"$OTOOL" -arch all -l "$f" | awk '/LC_BUILD_VERSION/{b=1} b&&/minos/{print $2; b=0}' | sort -u`
    do
        if ! VersionAtLeast "$MACOSX_DEPLOYMENT_TARGET" "$minos"
        then
            echo "    $rel needs macOS $minos, newer than $MACOSX_DEPLOYMENT_TARGET."
            CHECK_FAILED=1
        fi
    done

    # Only macOS's own libraries and libpython (through @rpath) may be loaded, and never the system's copies of what
    # this build links statically (OpenSSL above all: macOS's libssl/libcrypto aren't a public API).
    for lib in `"$OTOOL" -arch all -L "$f" | tail -n +2 | awk '/^[[:space:]]/{print $1}' | sort -u`
    do
        case "$lib" in
            */libssl*|*/libcrypto*|*/libz.*|*/liblzma*|*/libsqlite3*)
                echo "    $rel loads $lib dynamically; it must be linked statically from the engine or this build."
                CHECK_FAILED=1 ;;
            /usr/lib/*|/System/Library/*|@rpath/libpython$PYTHON_VERSION.dylib) ;;
            *)
                echo "    $rel loads $lib, which isn't part of macOS or this install."
                CHECK_FAILED=1 ;;
        esac
    done
done

if ! "$OTOOL" -l "$STAGE_EXE" | grep -A2 LC_RPATH | grep -q '@executable_path/../lib'
then
    echo "    bin/python$PYTHON_VERSION has no @executable_path/../lib rpath."
    CHECK_FAILED=1
fi

# OpenSSL is linked into _ssl and _hashlib statically: its code is in them (as hidden symbols), in every slice.
for f in "$STAGE_STDLIB_LOCATION"/lib-dynload/_ssl.*.so "$STAGE_STDLIB_LOCATION"/lib-dynload/_hashlib.*.so
do
    for arch in $ARCHS
    do
        if ! "$NM" -arch $arch "$f" 2>/dev/null | grep -qE ' [tT] _EVP_DigestInit_ex$'
        then
            echo "    `basename $f` ($arch) doesn't contain OpenSSL's code; it isn't linked statically."
            CHECK_FAILED=1
        fi
    done
done

# OpenSSL and the other static libraries must not be exported: an extension module exports only its PyInit_ function.
for f in "$STAGE_STDLIB_LOCATION"/lib-dynload/*.so
do
    # Symbol lines only ("<address> <type> <name>"); nm also prints a "(for architecture ...)" header per slice.
    EXTRA=`"$NM" -arch all -gU "$f" 2>/dev/null | awk '/^[0-9a-f]+ [A-Za-z] /{print $3}' | grep -vE '^_PyInit_' | sort -u | head -5 | xargs`
    if [ -n "$EXTRA" ]
    then
        echo "    `basename $f` exports more than its PyInit_ function: $EXTRA"
        CHECK_FAILED=1
    fi
done

# Every extension module imports, and the modules with static libraries work. Run from the staged copy, so it also
# checks that the install names and rpaths make it relocatable. Each architecture this machine can run is checked.
RUNNABLE_ARCHS=""
for arch in $ARCHS
do
    if [ "$arch" == "$HOST_ARCH" ] || arch -$arch /usr/bin/true 2>/dev/null
    then
        RUNNABLE_ARCHS="$RUNNABLE_ARCHS $arch"
    else
        echo "    Note: can't run $arch here (Rosetta isn't installed), so its slice isn't import-checked."
    fi
done
for arch in $RUNNABLE_ARCHS
do
    echo "    Import check, $arch:"
    if ! arch -$arch "$STAGE_EXE" -I -B - "$STAGE_STDLIB_LOCATION/lib-dynload" "$DISABLED_MODULES" "$OPTIONAL_MODULES" "$OPENSSL_VERSION" <<'_EOF_'
import importlib, os, sys
dynload, disabled, optional, openssl_version = sys.argv[1], sys.argv[2].split(), sys.argv[3].split(), sys.argv[4]
failed = []
names = sorted(os.listdir(dynload))
for name in names:
    module = name.split('.')[0]
    try:
        importlib.import_module(module)
    except Exception as e:
        failed.append(f'{module}: {e!r}')
for module in disabled:
    if any(name.split('.')[0] == module for name in names):
        failed.append(f'{module} was built, but it is in DISABLED_MODULES')
checks = {
    'ssl': "print('      OpenSSL:', ssl.OPENSSL_VERSION); ssl.create_default_context(); "
           "assert ssl.OPENSSL_VERSION.startswith('OpenSSL ' + openssl_version), 'not the engine OpenSSL ' + openssl_version",
    'hashlib': "hashlib.sha256(b'x').hexdigest(); hashlib.md5(b'x', usedforsecurity=False)",
    'ctypes': "ctypes.CDLL(None).getpid()",
    'lzma': "lzma.decompress(lzma.compress(b'x'))",
    'bz2': "bz2.decompress(bz2.compress(b'x'))",
    'sqlite3': "print('      SQLite:', sqlite3.sqlite_version); sqlite3.connect(':memory:').execute('create virtual table t using fts5(x)')",
    'zlib': "print('      zlib:', zlib.ZLIB_RUNTIME_VERSION)",
    'uuid': "uuid.uuid4(); import _uuid",
    'pyexpat': "pyexpat.ParserCreate()",
    'decimal': "import _decimal",
    'shelve': "pass",
    'ensurepip': "pass",
}
# The optional modules: curses draws on a pseudo-terminal using the system's terminfo database, and readline is
# libedit's.
curses_check = """
import os, pty
pid, fd = pty.fork()
if pid == 0:
    os.environ['TERM'] = 'xterm-256color'
    import curses, curses.panel
    def draw(screen):
        panel = curses.panel.new_panel(curses.newwin(3, 20, 1, 1))
        curses.panel.update_panels()
        screen.addstr(0, 0, 'curses ok')
        screen.refresh()
        assert curses.tigetstr('clear'), 'no clear capability from terminfo'
    curses.wrapper(draw)
    os._exit(0)
output = b''
while True:
    try:
        data = os.read(fd, 4096)
    except OSError:
        break
    if not data:
        break
    output += data
status = os.waitstatus_to_exitcode(os.waitpid(pid, 0)[1])
assert status == 0 and b'curses ok' in output, f'exit {status}: {output[-300:]!r}'
print('      curses:', curses.ncurses_version, 'drew on a pseudo-terminal (xterm-256color)')
"""
if 'ncurses' in optional:
    checks['curses'] = curses_check
if 'libedit' in optional:
    checks['readline'] = ("assert readline.backend == 'editline', readline.backend; readline.add_history('x'); "
                          "assert readline.get_current_history_length() == 1; print('      readline:', readline.backend, readline._READLINE_LIBRARY_VERSION)")
for module, code in checks.items():
    try:
        globals()[module] = importlib.import_module(module)
        exec(code)
    except Exception as e:
        failed.append(f'{module} check: {e!r}')
print(f'      {len(names)} extension modules, {len(failed)} failures')
for f in failed:
    print('      import failed:', f)
sys.exit(1 if failed else 0)
_EOF_
    then
        CHECK_FAILED=1
    fi
done

PIP_VERSION=`"$STAGE_EXE" -I -m pip --version 2>&1 | cut -d' ' -f2`
echo "    pip: $PIP_VERSION"
[ -n "$PIP_VERSION" ] || CHECK_FAILED=1
find "$STAGE_LOCATION" -name __pycache__ -type d -prune -exec rm -rf {} +

if [ $CHECK_FAILED -ne 0 ]
then
    echo "The build failed its checks; nothing was copied into the engine tree."
    exit 1
fi

if [ "$SKIP_INSTALL" == "1" ]
then
    Log Done, without copying into the engine tree \(SKIP_INSTALL=1\). The relocatable copy is in $STAGE_LOCATION
    exit 0
fi

# --------------------------------------------------------------------------------
# Copy into the engine tree
# --------------------------------------------------------------------------------

Log Copying into the engine tree...
rm -rf "$PYTHON_SDK_DIR" "$PYTHON_BIN_DIR"
mkdir -p "$PYTHON_SDK_DIR/include" "$PYTHON_BIN_DIR"

cp -R "$STAGE_LOCATION/include/python$PYTHON_VERSION"/. "$PYTHON_SDK_DIR/include/"
cp -R "$STAGE_LOCATION/bin" "$STAGE_LOCATION/lib" "$PYTHON_BIN_DIR/"
cp "$STAGE_DYLIB" "$PYTHON_BIN_DIR/"

# Record what this build includes, for the TPS check and the runbook's compiled-module import check.
cat > "$PYTHON_BIN_DIR/UE_BUILD_OPTIONS.txt" <<_EOF_
# Written by $BUILD_SCRIPT_NAME for $LIBRARY_NAME $LIBRARY_VERSION.
target=$TARGET
macos_deployment_target=$MACOSX_DEPLOYMENT_TARGET
optional_modules=$OPTIONAL_MODULES
disabled_modules=$DISABLED_MODULES
_EOF_

"$PYTHON_BIN_DIR/bin/python$PYTHON_VERSION" -I -B --version

# The Mac binaries' TPS record lives outside the copied folders (CopyPythonInstall_Mac.command checked the same path).
if [ ! -f "$UE_ENGINE_LOCATION/Restricted/NoRedist/Source/ThirdParty/Python/TPS/PythonMacBin.tps" ]
then
    echo "."
    echo "Restricted/NoRedist/Source/ThirdParty/Python/TPS/PythonMacBin.tps is missing: restore (i.e. revert) it before checking in."
    echo "."
fi

Log Done.
