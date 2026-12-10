#!/bin/bash
# Copyright Epic Games, Inc. All Rights Reserved.

set -e

LIBRARY_NAME="Python"

# Informational, for the usage message.
CURRENT_LIBRARY_VERSION=3.13.17

# --------------------------------------------------------------------------------
# Builds CPython for Unreal Engine on Linux with the engine's own clang toolchain,
# then installs it into the tree at the paths python_versions.sh gives for that version.
#
#  - No container and no system development packages: everything is compiled against the
#    toolchain's sysroot (glibc 2.28), so the result runs on any distro with glibc 2.28 or newer.
#  - OpenSSL and zlib come from Engine/Source/ThirdParty. libffi, xz (liblzma), bzip2, SQLite
#    and libuuid are built from source here. All of them are linked statically into the
#    extension modules with -Wl,--exclude-libs, so nothing is loaded from the system and their
#    symbols aren't exported into the editor process.
#  - _curses/_curses_panel and readline are optional and off by default (PYTHON_OPTIONAL_MODULES below).
#    _dbm/_gdbm and _tkinter are never built.
#  - The CPython source and all intermediate builds live under PYTHON_BUILD_ROOT, never in the
#    engine tree.
#
# Output (via python_versions.sh, for <major.minor> of the version built):
#    $PYTHON_SDK_DIR/include/             headers
#    $PYTHON_SDK_DIR/lib/libpython<X.Y>.a  static library (PIC), linked by Python3.Build.cs
#    $PYTHON_BIN_DIR/bin/                  python<X.Y> and python3, RUNPATH $ORIGIN/../lib
#    $PYTHON_BIN_DIR/lib/                  libpython<X.Y>.so(.1.0), libpython3.so, the stdlib and pip
#
# The version's DIR_<X.Y> line must already be in PythonVersions.txt.
#
# Environment:
#    PYTHON_BUILD_ROOT     Scratch folder (default: $HOME/ue-python-build/<version>). Keep it out of the
#                          engine tree and out of any Lore clone or Perforce workspace.
#    LINUX_MULTIARCH_ROOT  The engine toolchain root (the folder holding x86_64-unknown-linux-gnu/).
#                          Otherwise UE_SDKS_ROOT (AutoSDK) or the in-tree
#                          Engine/Extras/ThirdPartyNotUE/SDKs/HostLinux/Linux_x64/<toolchain> is used.
#    ALREADY_HAVE_SOURCES  1 to reuse the extracted sources in PYTHON_BUILD_ROOT/src.
#    SKIP_INSTALL          1 to build and check only, without copying into the engine tree.
#    PYTHON_OPTIONAL_MODULES  Optional libraries to build in, space separated (default: DEFAULT_OPTIONAL_MODULES
#                          below). "" builds none. Installing with anything other than the default needs
#                          ALLOW_NONDEFAULT_OPTIONS=1, so the checked-in binaries always match the script.
#    NUM_CPU               Parallel jobs (default: all processors).
#
# After it runs: run CheckPythonVersions.py, restore any TPS file the copy removed, and run the
# Linux testing in the Python upgrade process (Leela, python-upgrade/process).
# --------------------------------------------------------------------------------

# Optional libraries, built statically into their modules when enabled. Each needs an approved TPS before it goes
# into the checked-in binaries; to ship one, add it to DEFAULT_OPTIONAL_MODULES in the same change as its TPS.
#   ncurses  _curses, _curses_panel (ncurses, MIT-style licence). Reads the system's terminfo database at runtime.
#   libedit  readline, built on libedit (BSD) instead of GNU readline (GPL). libedit links the ncurses library, so
#            the ncurses library is built too (and needs its TPS); _curses is only built when ncurses is requested.
OPTIONAL_MODULES_KNOWN="ncurses libedit"
DEFAULT_OPTIONAL_MODULES=""
NCURSES_MODULES="_curses _curses_panel"
LIBEDIT_MODULES="readline"

# Never built (decided for CY2026, see the Python upgrade journal on Leela):
#   _dbm, _gdbm  gdbm is GPL and Berkeley DB is AGPL. In 3.13 dbm and shelve default to dbm.sqlite3, which is built.
#   _tkinter     Tcl/Tk; use Qt for Python (PySide) for UI. python.org's Windows package doesn't include it either.
ALWAYS_DISABLED_MODULES="_dbm _gdbm _tkinter"

# Sources, pinned. SHA-256s recorded 2026-11-13: CPython's from python.org's SPDX record, util-linux's from
# kernel.org's sha256sums.asc, the others from the downloaded release files.
PYTHON_SHA256_3_13_17=9cb057caa588f122577a5054a22531cd9c23ab6706f1a19bc95a55380a895177
LIBFFI_VERSION=3.8.0
LIBFFI_URL="https://github.com/libffi/libffi/releases/download/v$LIBFFI_VERSION/libffi-$LIBFFI_VERSION.tar.gz"
LIBFFI_SHA256=7da3e2d9a171eb0a038f592ecad3ff2bb2550f3496d87b3b29ad0cf4430c0db4
XZ_VERSION=5.8.4
XZ_URL="https://github.com/tukaani-project/xz/releases/download/v$XZ_VERSION/xz-$XZ_VERSION.tar.gz"
XZ_SHA256=0014c7886930454fe8bd4228665b51af55eeae560ea135c9c4cd33f55b2591d9
BZIP2_VERSION=1.0.8
BZIP2_URL="https://sourceware.org/pub/bzip2/bzip2-$BZIP2_VERSION.tar.gz"
BZIP2_SHA256=ab5a03176ee106d3f0fa90e381da478ddae405918153cca248e682cd0c4a2269
SQLITE_VERSION=3540100
SQLITE_URL="https://sqlite.org/2026/sqlite-autoconf-$SQLITE_VERSION.tar.gz"
SQLITE_SHA256=926ef8d3eab93fbf6e06011901273eec076b25594a4e1cdadd50c987f4f6d64e
UTIL_LINUX_VERSION=2.42.4
UTIL_LINUX_URL="https://cdn.kernel.org/pub/linux/utils/util-linux/v2.42/util-linux-$UTIL_LINUX_VERSION.tar.xz"
UTIL_LINUX_SHA256=fbd62a100ab7bb8746ba0661255c3c48185b1e9021507c624da01fbc696330ec
# Optional libraries. ncurses' SHA-256 from the GNU release, whose signature (Thomas E. Dickey) was checked; libedit's
# from the downloaded release file.
NCURSES_VERSION=6.6
NCURSES_URL="https://ftp.gnu.org/gnu/ncurses/ncurses-$NCURSES_VERSION.tar.gz"
NCURSES_SHA256=355b4cbbed880b0381a04c46617b7656e362585d52e9cf84a67e2009b749ff11
LIBEDIT_VERSION=20260512-3.1
LIBEDIT_URL="https://thrysoee.dk/editline/libedit-$LIBEDIT_VERSION.tar.gz"
LIBEDIT_SHA256=432d5e7ea8b0116dd39f2eca7bc11d0eed77faa6b77ea526ace89907c23ea4a0
# Where the system's terminfo database can be (Debian/Ubuntu, Fedora/RHEL, Arch, and local additions).
NCURSES_TERMINFO_DIRS="/etc/terminfo:/lib/terminfo:/usr/share/terminfo:/usr/lib/terminfo"

BUILD_SCRIPT_NAME="$(basename $BASH_SOURCE)"
BUILD_SCRIPT_DIR=`cd $(dirname "$BASH_SOURCE"); pwd`

UsageAndExit()
{
    echo "Build $LIBRARY_NAME for use with Unreal Engine on Linux"
    echo
    echo "Usage:"
    echo
    echo "    $BUILD_SCRIPT_NAME <$LIBRARY_NAME Version> <Architecture Name>"
    echo
    echo "Usage examples:"
    echo
    echo "    $BUILD_SCRIPT_NAME $CURRENT_LIBRARY_VERSION x86_64-unknown-linux-gnu"
    echo "      -- Builds and installs $LIBRARY_NAME version $CURRENT_LIBRARY_VERSION for x86_64 architecture."
    echo
    echo "    PYTHON_BUILD_ROOT=/mnt/data/build/python-$CURRENT_LIBRARY_VERSION $BUILD_SCRIPT_NAME $CURRENT_LIBRARY_VERSION x86_64-unknown-linux-gnu"
    echo "      -- The same, with the scratch folder on another drive."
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

# Get version and architecture from arguments.
LIBRARY_VERSION=$1
if [ -z "$LIBRARY_VERSION" ]
then
    UsageAndExit
fi

ARCH_NAME=$2
if [ -z "$ARCH_NAME" ]
then
    UsageAndExit
fi

if [ "$ARCH_NAME" != "x86_64-unknown-linux-gnu" ]
then
    # Python3.Build.cs only uses Python on x64 Unix, and LinuxArm64 isn't a supported SKU yet. Cross-building
    # CPython would also need a build machine Python of the same version.
    echo "Only x86_64-unknown-linux-gnu is supported."
    exit 1
fi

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
python_versions "$LIBRARY_MAJOR_MINOR" Linux || exit 1

OPENSSL_VERSION=1.1.1t
OPENSSL_LOCATION="$UE_SOURCE_THIRD_PARTY_LOCATION/OpenSSL/$OPENSSL_VERSION"
OPENSSL_INCLUDE_LOCATION="$OPENSSL_LOCATION/include/Unix"
OPENSSL_LIB_LOCATION="$OPENSSL_LOCATION/lib/Unix/$ARCH_NAME"

ZLIB_LOCATION="$UE_SOURCE_THIRD_PARTY_LOCATION/zlib/1.3"
ZLIB_INCLUDE_LOCATION="$ZLIB_LOCATION/include"
ZLIB_LIB_LOCATION="$ZLIB_LOCATION/lib/Unix/$ARCH_NAME/Release/libz.a"

for f in "$OPENSSL_INCLUDE_LOCATION/openssl/ssl.h" "$OPENSSL_LIB_LOCATION/libssl.a" "$OPENSSL_LIB_LOCATION/libcrypto.a" "$ZLIB_INCLUDE_LOCATION/zlib.h" "$ZLIB_LIB_LOCATION"
do
    [ -f "$f" ] || { echo "Missing engine dependency: $f"; exit 1; }
done

# The toolchain the engine builds with: Engine/Config/Linux/Linux_SDK.json's MainVersion.
TOOLCHAIN_NAME=`sed -n 's/.*"MainVersion"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p' "$UE_ENGINE_LOCATION/Config/Linux/Linux_SDK.json"`
if [ -z "$TOOLCHAIN_NAME" ]
then
    echo "Couldn't read MainVersion from $UE_ENGINE_LOCATION/Config/Linux/Linux_SDK.json"
    exit 1
fi

if [ -n "$LINUX_MULTIARCH_ROOT" ]
then
    UE_TOOLCHAIN_LOCATION="${LINUX_MULTIARCH_ROOT%/}"
elif [ -n "$UE_SDKS_ROOT" ]
then
    UE_TOOLCHAIN_LOCATION="$UE_SDKS_ROOT/HostLinux/Linux_x64/$TOOLCHAIN_NAME"
else
    # Run Engine/Build/BatchFiles/Linux/SetupToolchain.sh first to install it here.
    UE_TOOLCHAIN_LOCATION="$UE_ENGINE_LOCATION/Extras/ThirdPartyNotUE/SDKs/HostLinux/Linux_x64/$TOOLCHAIN_NAME"
fi

if [ "`basename "$UE_TOOLCHAIN_LOCATION"`" != "$TOOLCHAIN_NAME" ]
then
    echo "The toolchain at $UE_TOOLCHAIN_LOCATION isn't $TOOLCHAIN_NAME, the version Linux_SDK.json pins."
    exit 1
fi

UE_TOOLCHAIN_SYSROOT="$UE_TOOLCHAIN_LOCATION/$ARCH_NAME"
UE_TOOLCHAIN_BIN="$UE_TOOLCHAIN_SYSROOT/bin"
if [ ! -x "$UE_TOOLCHAIN_BIN/clang" ]
then
    echo "No clang in $UE_TOOLCHAIN_BIN. Set LINUX_MULTIARCH_ROOT to the toolchain root."
    exit 1
fi

PYTHON_BUILD_ROOT="${PYTHON_BUILD_ROOT:-$HOME/ue-python-build/$LIBRARY_VERSION}"
mkdir -p "$PYTHON_BUILD_ROOT"
PYTHON_BUILD_ROOT=`cd "$PYTHON_BUILD_ROOT"; pwd`
case "$PYTHON_BUILD_ROOT/" in
    "$UE_ENGINE_LOCATION"/*|"`dirname "$UE_ENGINE_LOCATION"`"/*)
        echo "PYTHON_BUILD_ROOT ($PYTHON_BUILD_ROOT) is inside the engine tree. Put it somewhere else."
        exit 1 ;;
esac

DOWNLOAD_LOCATION="$PYTHON_BUILD_ROOT/downloads"
SOURCE_LOCATION="$PYTHON_BUILD_ROOT/src"
DEPS_LOCATION="$PYTHON_BUILD_ROOT/deps"
INSTALL_LOCATION="$PYTHON_BUILD_ROOT/install"
LOG_LOCATION="$PYTHON_BUILD_ROOT/logs"
PYTHON_SOURCE_LOCATION="$SOURCE_LOCATION/Python-$LIBRARY_VERSION"

NUM_CPU=${NUM_CPU:-`grep -c ^processor /proc/cpuinfo`}

# Optional libraries: unset means the default; an empty value means none.
OPTIONAL_MODULES=`echo ${PYTHON_OPTIONAL_MODULES-$DEFAULT_OPTIONAL_MODULES} | tr ' ' '\n' | sort -u | xargs`
for option in $OPTIONAL_MODULES
do
    if ! echo " $OPTIONAL_MODULES_KNOWN " | grep -q " $option "
    then
        echo "Unknown optional library '$option' in PYTHON_OPTIONAL_MODULES (known: $OPTIONAL_MODULES_KNOWN)."
        exit 1
    fi
done
OptionOn()
{
    echo " $OPTIONAL_MODULES " | grep -q " $1 "
}
# The ncurses library is built for _curses, and for libedit, which links it.
BUILD_NCURSES_LIBRARY=0
if OptionOn ncurses || OptionOn libedit
then
    BUILD_NCURSES_LIBRARY=1
fi
if OptionOn libedit && ! OptionOn ncurses
then
    echo "Note: libedit links the ncurses library, so ncurses is built too (inside readline only; _curses stays disabled)."
    echo "      Both need an approved TPS before they're shipped."
fi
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

Log Building $LIBRARY_NAME for Unreal Engine
echo "    Version   : $LIBRARY_VERSION ($PYTHON_VERSION in PythonVersions.txt, folder $PYTHON_DIR)"
echo "    Toolchain : $UE_TOOLCHAIN_LOCATION"
echo "    Scratch   : $PYTHON_BUILD_ROOT"
echo "    Runtime   : $PYTHON_BIN_DIR"
echo "    SDK       : $PYTHON_SDK_DIR"
echo "    Optional  : ${OPTIONAL_MODULES:-none} (default: ${DEFAULT_SORTED:-none})"
[ $BUILD_NCURSES_LIBRARY -eq 1 ] && echo "    Libraries : ncurses $NCURSES_VERSION`OptionOn libedit && echo ", libedit $LIBEDIT_VERSION"`"
echo "    Disabled  : $DISABLED_MODULES"

# The compilers go through small wrappers that add the target and sysroot. CC itself must end in "clang":
# CPython's configure picks its PGO flags from the compiler's file name.
TOOL_WRAPPER_LOCATION="$PYTHON_BUILD_ROOT/toolchain-bin"
mkdir -p "$TOOL_WRAPPER_LOCATION"
for tool in clang clang++
do
    printf '#!/bin/sh\nexec "%s" --target=%s --sysroot="%s" "$@"\n' "$UE_TOOLCHAIN_BIN/$tool" "$ARCH_NAME" "$UE_TOOLCHAIN_SYSROOT" > "$TOOL_WRAPPER_LOCATION/$tool"
    chmod +x "$TOOL_WRAPPER_LOCATION/$tool"
done
export CC="$TOOL_WRAPPER_LOCATION/clang"
export CXX="$TOOL_WRAPPER_LOCATION/clang++"
export AR="$UE_TOOLCHAIN_BIN/llvm-ar"
export RANLIB="$UE_TOOLCHAIN_BIN/llvm-ranlib"
export LLVM_PROFDATA="$UE_TOOLCHAIN_BIN/llvm-profdata"
DEPS_CFLAGS="-fPIC -O2"
DEPS_LDFLAGS="-fuse-ld=lld"

# --------------------------------------------------------------------------------
# Sources
# --------------------------------------------------------------------------------

Download()
{
    # Download <url> <sha256>: fetches into $DOWNLOAD_LOCATION unless a file with that hash is already there.
    local url=$1 sha=$2 file="$DOWNLOAD_LOCATION/`basename $1`"
    if [ ! -f "$file" ] || [ "`sha256sum "$file" | cut -d' ' -f1`" != "$sha" ]
    then
        Log Downloading $url...
        curl -# -f -L -o "$file" "$url"
    fi
    local actual=`sha256sum "$file" | cut -d' ' -f1`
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
    rm -rf "$SOURCE_LOCATION" "$DEPS_LOCATION" "$INSTALL_LOCATION" "$LOG_LOCATION"
    mkdir -p "$DOWNLOAD_LOCATION" "$SOURCE_LOCATION"

    Download "https://www.python.org/ftp/python/$LIBRARY_VERSION/Python-$LIBRARY_VERSION.tgz" $PYTHON_SHA256
    Download "$LIBFFI_URL" $LIBFFI_SHA256
    Download "$XZ_URL" $XZ_SHA256
    Download "$BZIP2_URL" $BZIP2_SHA256
    Download "$SQLITE_URL" $SQLITE_SHA256
    Download "$UTIL_LINUX_URL" $UTIL_LINUX_SHA256
    if [ $BUILD_NCURSES_LIBRARY -eq 1 ]; then Download "$NCURSES_URL" $NCURSES_SHA256; fi
    if OptionOn libedit; then Download "$LIBEDIT_URL" $LIBEDIT_SHA256; fi

    Log Extracting sources...
    for f in "$DOWNLOAD_LOCATION"/*
    do
        tar -xf "$f" -C "$SOURCE_LOCATION"
    done
else
    Log Reusing the sources in $SOURCE_LOCATION
    rm -rf "$DEPS_LOCATION" "$INSTALL_LOCATION" "$LOG_LOCATION"
fi

mkdir -p "$DEPS_LOCATION/include" "$DEPS_LOCATION/lib" "$LOG_LOCATION"

# --------------------------------------------------------------------------------
# Static dependencies
# --------------------------------------------------------------------------------

AutotoolsStatic()
{
    # AutotoolsStatic <name> <source dir> [configure options...]
    local name=$1 dir=$2; shift; shift
    Log Building $name...
    pushd "$dir" > /dev/null
    RunLogged $name-configure ./configure --prefix="$DEPS_LOCATION" --libdir="$DEPS_LOCATION/lib" \
        --disable-shared --enable-static --with-pic CFLAGS="$DEPS_CFLAGS" LDFLAGS="$DEPS_LDFLAGS" "$@"
    RunLogged $name-make make -j$NUM_CPU
    RunLogged $name-install make install
    popd > /dev/null
}

AutotoolsStatic libffi "$SOURCE_LOCATION/libffi-$LIBFFI_VERSION" --disable-docs --disable-multi-os-directory

AutotoolsStatic xz "$SOURCE_LOCATION/xz-$XZ_VERSION" --disable-xz --disable-xzdec --disable-lzmadec \
    --disable-lzmainfo --disable-lzma-links --disable-scripts --disable-doc --disable-nls

AutotoolsStatic libuuid "$SOURCE_LOCATION/util-linux-$UTIL_LINUX_VERSION" --disable-all-programs --enable-libuuid \
    --disable-nls --disable-bash-completion --disable-asciidoc --without-python --without-systemd \
    --without-udev --without-tinfo --without-ncurses --without-ncursesw --without-readline --without-cryptsetup

if [ $BUILD_NCURSES_LIBRARY -eq 1 ]
then
    # Static and wide-character (libncursesw.a, libpanelw.a), terminfo only (no termcap), no programs or database.
    Log Building ncurses...
    pushd "$SOURCE_LOCATION/ncurses-$NCURSES_VERSION" > /dev/null
    RunLogged ncurses-configure ./configure --prefix="$DEPS_LOCATION" --libdir="$DEPS_LOCATION/lib" \
        --without-shared --with-normal --without-debug --without-cxx --without-cxx-binding --without-ada \
        --without-progs --without-tests --without-manpages --without-gpm --enable-widec --disable-termcap \
        --disable-db-install --with-terminfo-dirs="$NCURSES_TERMINFO_DIRS" --with-default-terminfo-dir=/usr/share/terminfo \
        CFLAGS="$DEPS_CFLAGS" LDFLAGS="$DEPS_LDFLAGS"
    RunLogged ncurses-make make -j$NUM_CPU
    RunLogged ncurses-install make install.libs install.includes
    popd > /dev/null
fi

if OptionOn libedit
then
    # libedit's configure looks for -lncurses (or -lcurses/-ltinfo): point it at the wide-character library.
    ln -sf libncursesw.a "$DEPS_LOCATION/lib/libncurses.a"
    AutotoolsStatic libedit "$SOURCE_LOCATION/libedit-$LIBEDIT_VERSION" --disable-examples \
        CPPFLAGS="-I$DEPS_LOCATION/include/ncursesw -I$DEPS_LOCATION/include" LDFLAGS="$DEPS_LDFLAGS -L$DEPS_LOCATION/lib"
fi

Log Building bzip2...
pushd "$SOURCE_LOCATION/bzip2-$BZIP2_VERSION" > /dev/null
RunLogged bzip2-make make -j$NUM_CPU libbz2.a CC="$CC" AR="$AR" RANLIB="$RANLIB" CFLAGS="$DEPS_CFLAGS -D_FILE_OFFSET_BITS=64"
cp bzlib.h "$DEPS_LOCATION/include/"
cp libbz2.a "$DEPS_LOCATION/lib/"
popd > /dev/null

# SQLite: the amalgamation compiled directly, with the options python.org's builds use.
Log Building SQLite...
pushd "$SOURCE_LOCATION/sqlite-autoconf-$SQLITE_VERSION" > /dev/null
RunLogged sqlite-compile $CC $DEPS_CFLAGS -c sqlite3.c -o sqlite3.o \
    -DSQLITE_ENABLE_FTS3 -DSQLITE_ENABLE_FTS3_PARENTHESIS -DSQLITE_ENABLE_FTS4 -DSQLITE_ENABLE_FTS5 \
    -DSQLITE_ENABLE_RTREE -DSQLITE_ENABLE_MATH_FUNCTIONS -DSQLITE_ENABLE_LOAD_EXTENSION=1 \
    -DSQLITE_OMIT_AUTOINIT -DSQLITE_TCL=0 -DSQLITE_THREADSAFE=1
RunLogged sqlite-archive "$AR" rcs "$DEPS_LOCATION/lib/libsqlite3.a" sqlite3.o
cp sqlite3.h sqlite3ext.h "$DEPS_LOCATION/include/"
popd > /dev/null

# The engine's OpenSSL, in the include/ + lib/ layout CPython's --with-openssl expects.
OPENSSL_STAGE_LOCATION="$DEPS_LOCATION/openssl"
mkdir -p "$OPENSSL_STAGE_LOCATION/lib"
ln -sfn "$OPENSSL_INCLUDE_LOCATION" "$OPENSSL_STAGE_LOCATION/include"
cp "$OPENSSL_LIB_LOCATION/libssl.a" "$OPENSSL_LIB_LOCATION/libcrypto.a" "$OPENSSL_STAGE_LOCATION/lib/"

# --------------------------------------------------------------------------------
# CPython
# --------------------------------------------------------------------------------

# Static libraries, as -L<dir> -l<name> (configure's library checks add -l<name> themselves, and only the .a is
# there to find), with their symbols kept out of the dynamic symbol table of whatever links them.
StaticLib()
{
    local name=`basename $1 .a`
    echo "-L`dirname $1` -l${name#lib} -Wl,--exclude-libs,`basename $1`"
}

# The optional libraries' configure settings.
OPTIONAL_CONFIGURE_ARGS=()
if OptionOn ncurses
then
    NCURSES_CFLAGS="-I$DEPS_LOCATION/include/ncursesw -I$DEPS_LOCATION/include"
    OPTIONAL_CONFIGURE_ARGS+=(
        CURSES_CFLAGS="$NCURSES_CFLAGS" CURSES_LIBS="`StaticLib $DEPS_LOCATION/lib/libncursesw.a`"
        PANEL_CFLAGS="$NCURSES_CFLAGS" PANEL_LIBS="`StaticLib $DEPS_LOCATION/lib/libpanelw.a` `StaticLib $DEPS_LOCATION/lib/libncursesw.a`")
fi
if OptionOn libedit
then
    OPTIONAL_CONFIGURE_ARGS+=(--with-readline=editline
        LIBEDIT_CFLAGS="-I$DEPS_LOCATION/include"
        LIBEDIT_LIBS="`StaticLib $DEPS_LOCATION/lib/libedit.a` `StaticLib $DEPS_LOCATION/lib/libncursesw.a`")
else
    OPTIONAL_CONFIGURE_ARGS+=(--without-readline)
fi

pushd "$PYTHON_SOURCE_LOCATION" > /dev/null

if [ -f Makefile ]
then
    make distclean > /dev/null 2>&1 || true
fi

# OpenSSL linked statically, the Linux equivalent of the Mac script's Setup.local block; then the disabled modules.
( cat <<_EOF_
# Auto-generated by script: $BUILD_SCRIPT_DIR/$BUILD_SCRIPT_NAME
# Shared, like the rest of lib-dynload (Setup.local's default is to build into libpython).
*shared*
_ssl _ssl.c -I$OPENSSL_STAGE_LOCATION/include $OPENSSL_STAGE_LOCATION/lib/libssl.a $OPENSSL_STAGE_LOCATION/lib/libcrypto.a -Wl,--exclude-libs,libssl.a -Wl,--exclude-libs,libcrypto.a -lpthread
_hashlib _hashopenssl.c -I$OPENSSL_STAGE_LOCATION/include $OPENSSL_STAGE_LOCATION/lib/libcrypto.a -Wl,--exclude-libs,libcrypto.a -lpthread

*disabled*
`echo $DISABLED_MODULES | tr ' ' '\n'`
_EOF_
) > Modules/Setup.local

Log Configuring $LIBRARY_NAME $LIBRARY_VERSION...
# No LTO: libpython<X.Y>.a would then hold LLVM bitcode, and every engine link of it would redo the LTO.
# LINKFORSHARED is only used for the python executable: export its symbols (as CPython's default does)
# for extension modules, and find libpython in ../lib.
RunLogged python-configure ./configure \
    --prefix="$INSTALL_LOCATION" \
    --enable-shared \
    --enable-optimizations \
    --with-computed-gotos \
    --enable-ipv6 \
    --with-ensurepip=install \
    --with-openssl="$OPENSSL_STAGE_LOCATION" \
    --with-openssl-rpath=no \
    "${OPTIONAL_CONFIGURE_ARGS[@]}" \
    CFLAGS="-fPIC" \
    LDFLAGS="-fuse-ld=lld -Wl,--build-id" \
    LINKFORSHARED="-Xlinker -export-dynamic -Wl,-rpath,'\$\$ORIGIN/../lib'" \
    LIBFFI_CFLAGS="-I$DEPS_LOCATION/include" LIBFFI_LIBS="`StaticLib $DEPS_LOCATION/lib/libffi.a`" \
    LIBLZMA_CFLAGS="-I$DEPS_LOCATION/include" LIBLZMA_LIBS="`StaticLib $DEPS_LOCATION/lib/liblzma.a`" \
    BZIP2_CFLAGS="-I$DEPS_LOCATION/include" BZIP2_LIBS="`StaticLib $DEPS_LOCATION/lib/libbz2.a`" \
    LIBSQLITE3_CFLAGS="-I$DEPS_LOCATION/include" LIBSQLITE3_LIBS="`StaticLib $DEPS_LOCATION/lib/libsqlite3.a` -lm -lpthread" \
    LIBUUID_CFLAGS="-I$DEPS_LOCATION/include/uuid" LIBUUID_LIBS="`StaticLib $DEPS_LOCATION/lib/libuuid.a`" \
    ZLIB_CFLAGS="-I$ZLIB_INCLUDE_LOCATION" ZLIB_LIBS="`StaticLib $ZLIB_LIB_LOCATION`"

Log Building $LIBRARY_NAME $LIBRARY_VERSION, with profile-guided optimization \(runs part of the test suite\)...
RunLogged python-make make -j$NUM_CPU

# With --enable-shared, the static library isn't part of the default build.
RunLogged python-static-lib make -j$NUM_CPU libpython$PYTHON_VERSION.a

Log Installing $LIBRARY_NAME $LIBRARY_VERSION into $INSTALL_LOCATION...
RunLogged python-install make install

popd > /dev/null

# --------------------------------------------------------------------------------
# Checks, on the install before it goes into the tree
# --------------------------------------------------------------------------------

Log Checking the build...
INSTALL_LIB_LOCATION="$INSTALL_LOCATION/lib"
INSTALL_STDLIB_LOCATION="$INSTALL_LIB_LOCATION/python$PYTHON_VERSION"
INSTALL_EXE="$INSTALL_LOCATION/bin/python$PYTHON_VERSION"
CHECK_FAILED=0

# Only glibc's libraries and libpython may be loaded from outside the install.
ALLOWED_NEEDED="^(libc\.so\.6|libm\.so\.6|libpthread\.so\.0|libdl\.so\.2|libutil\.so\.1|librt\.so\.1|ld-linux-x86-64\.so\.2|libgcc_s\.so\.1|libpython$PYTHON_VERSION\.so\.1\.0)$"
for f in "$INSTALL_EXE" "$INSTALL_LIB_LOCATION/libpython$PYTHON_VERSION.so.1.0" "$INSTALL_STDLIB_LOCATION"/lib-dynload/*.so
do
    for lib in `readelf -d "$f" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'`
    do
        if ! echo "$lib" | grep -qE "$ALLOWED_NEEDED"
        then
            echo "    $f needs $lib, which isn't part of glibc or this install."
            CHECK_FAILED=1
        fi
    done
done

if ! readelf -d "$INSTALL_EXE" | grep -q 'R.*PATH.*\$ORIGIN/../lib'
then
    echo "    $INSTALL_EXE has no \$ORIGIN/../lib RUNPATH."
    CHECK_FAILED=1
fi

# Nothing may need a newer glibc than the sysroot's.
SYSROOT_GLIBC=`ls "$UE_TOOLCHAIN_SYSROOT"/lib64/libc-*.so 2>/dev/null | sed -n 's/.*libc-\([0-9.]*\)\.so/\1/p' | head -1`
MAX_GLIBC=`objdump -T "$INSTALL_EXE" "$INSTALL_LIB_LOCATION/libpython$PYTHON_VERSION.so.1.0" "$INSTALL_STDLIB_LOCATION"/lib-dynload/*.so 2>/dev/null | grep -oE 'GLIBC_[0-9.]+' | sed 's/GLIBC_//' | sort -uV | tail -1`
echo "    Newest glibc symbol: $MAX_GLIBC (sysroot glibc $SYSROOT_GLIBC)"
if [ -n "$SYSROOT_GLIBC" ] && [ "`printf '%s\n%s\n' "$MAX_GLIBC" "$SYSROOT_GLIBC" | sort -V | tail -1`" != "$SYSROOT_GLIBC" ]
then
    echo "    Binaries need glibc $MAX_GLIBC, newer than the sysroot's $SYSROOT_GLIBC."
    CHECK_FAILED=1
fi

# OpenSSL and libraries linked statically must not be exported from the modules.
for f in "$INSTALL_STDLIB_LOCATION"/lib-dynload/_ssl*.so "$INSTALL_STDLIB_LOCATION"/lib-dynload/_hashlib*.so
do
    if nm -D --defined-only "$f" | grep -qE ' (SSL_|EVP_)'
    then
        echo "    $f exports OpenSSL symbols."
        CHECK_FAILED=1
    fi
done

# Statically linked libraries must not be exported either: an extension module exports only its PyInit_ function.
# CPython's test modules (removed when copying into the tree, below) export test functions on purpose.
TEST_MODULES_PATTERN='^(_test|_ctypes_test|_xxtestfuzz|xxlimited|xxsubtype)'
for f in "$INSTALL_STDLIB_LOCATION"/lib-dynload/*.so
do
    basename "$f" | grep -qE "$TEST_MODULES_PATTERN" && continue
    EXTRA=`nm -D --defined-only "$f" | awk '{print $NF}' | grep -vE '^(PyInit_.*|_init|_fini|_edata|_end|__bss_start)$' | head -5 | xargs`
    if [ -n "$EXTRA" ]
    then
        echo "    `basename $f` exports more than its PyInit_ function: $EXTRA"
        CHECK_FAILED=1
    fi
done

# Every extension module imports, and the modules with static libraries work.
if ! "$INSTALL_EXE" -I - "$INSTALL_STDLIB_LOCATION/lib-dynload" "$DISABLED_MODULES" "$OPTIONAL_MODULES" <<'_EOF_'
import importlib, os, sys
dynload, disabled, optional = sys.argv[1], sys.argv[2].split(), sys.argv[3].split()
failed = []
for name in sorted(os.listdir(dynload)):
    module = name.split('.')[0]
    try:
        importlib.import_module(module)
    except Exception as e:
        failed.append(f'{module}: {e!r}')
for module in disabled:
    if any(name.split('.')[0] == module for name in os.listdir(dynload)):
        failed.append(f'{module} was built, but it is in DISABLED_MODULES')
checks = {
    'ssl': "print('    OpenSSL:', ssl.OPENSSL_VERSION); ssl.create_default_context()",
    'hashlib': "hashlib.sha256(b'x').hexdigest(); hashlib.md5(b'x', usedforsecurity=False)",
    'ctypes': "ctypes.CDLL(None).getpid()",
    'lzma': "lzma.decompress(lzma.compress(b'x'))",
    'bz2': "bz2.decompress(bz2.compress(b'x'))",
    'sqlite3': "print('    SQLite:', sqlite3.sqlite_version); sqlite3.connect(':memory:').execute('create virtual table t using fts5(x)')",
    'zlib': "print('    zlib:', zlib.ZLIB_RUNTIME_VERSION)",
    'uuid': "uuid.uuid4(); import _uuid",
    'pyexpat': "pyexpat.ParserCreate()",
    'decimal': "import _decimal",
    'shelve': "pass",
    'ensurepip': "pass",
}
# The optional libraries, when built: curses draws on a pseudo-terminal using the system's terminfo database, and
# readline is libedit's.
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
print('    curses:', curses.ncurses_version, 'drew on a pseudo-terminal (xterm-256color)')
"""
if 'ncurses' in optional:
    checks['curses'] = curses_check
if 'libedit' in optional:
    checks['readline'] = ("assert readline.backend == 'editline', readline.backend; readline.add_history('x'); "
                          "assert readline.get_current_history_length() == 1; print('    readline:', readline.backend, readline._READLINE_LIBRARY_VERSION)")
for module, code in checks.items():
    try:
        globals()[module] = importlib.import_module(module)
        exec(code)
    except Exception as e:
        failed.append(f'{module} check: {e!r}')
for f in failed:
    print('    import failed:', f)
sys.exit(1 if failed else 0)
_EOF_
then
    CHECK_FAILED=1
fi

PIP_VERSION=`"$INSTALL_EXE" -I -m pip --version 2>&1 | cut -d' ' -f2`
echo "    pip: $PIP_VERSION"
[ -n "$PIP_VERSION" ] || CHECK_FAILED=1

if [ $CHECK_FAILED -ne 0 ]
then
    echo "The build failed its checks; nothing was copied into the engine tree."
    exit 1
fi

if [ "$SKIP_INSTALL" == "1" ]
then
    Log Done, without copying into the engine tree \(SKIP_INSTALL=1\). The install is in $INSTALL_LOCATION
    exit 0
fi

# --------------------------------------------------------------------------------
# Copy into the engine tree
# --------------------------------------------------------------------------------

Log Copying into the engine tree...
rm -rf "$PYTHON_SDK_DIR" "$PYTHON_BIN_DIR"
mkdir -p "$PYTHON_SDK_DIR/include" "$PYTHON_SDK_DIR/lib" "$PYTHON_BIN_DIR/bin" "$PYTHON_BIN_DIR/lib"

cp -R "$INSTALL_LOCATION/include/python$PYTHON_VERSION"/. "$PYTHON_SDK_DIR/include/"
cp "$PYTHON_SOURCE_LOCATION/libpython$PYTHON_VERSION.a" "$PYTHON_SDK_DIR/lib/"

# Symlinks become copies (-L): they don't survive every platform's source control.
cp -RL "$INSTALL_LOCATION/bin"/. "$PYTHON_BIN_DIR/bin/"
cp -RL "$INSTALL_LIB_LOCATION"/. "$PYTHON_BIN_DIR/lib/"

BIN_STDLIB_LOCATION="$PYTHON_BIN_DIR/lib/python$PYTHON_VERSION"

# Not shipped: the test suite and its extension modules, byte code, and the static library copy (it's in the SDK).
rm -rf "$BIN_STDLIB_LOCATION/test" "$BIN_STDLIB_LOCATION/idlelib/idle_test"
rm -f "$BIN_STDLIB_LOCATION"/lib-dynload/{_test,_ctypes_test,_xxtestfuzz,xxlimited,xxsubtype}*.so
find "$PYTHON_BIN_DIR" -name __pycache__ -type d -prune -exec rm -rf {} +
find "$PYTHON_BIN_DIR" \( -name '*.pyc' -o -name '*.pyo' -o -name '*.a' \) -delete

# The scripts in bin/ start with the build prefix; point them at the python next to them.
for f in "$PYTHON_BIN_DIR"/bin/*
do
    if head -c 2 "$f" | grep -q '#!'
    then
        sed -i "1s|^#!.*python.*$|#!/bin/sh\n\"exec\" \"\`dirname \$0\`/python$PYTHON_VERSION\" \"\$0\" \"\$@\"|" "$f"
    fi
done

# Record what this build includes, for the TPS check and the runbook's compiled-module import check.
cat > "$PYTHON_BIN_DIR/UE_BUILD_OPTIONS.txt" <<_EOF_
# Written by $BUILD_SCRIPT_NAME for $LIBRARY_NAME $LIBRARY_VERSION.
optional_modules=$OPTIONAL_MODULES
libraries=`[ $BUILD_NCURSES_LIBRARY -eq 1 ] && echo -n "ncurses-$NCURSES_VERSION"``OptionOn libedit && echo -n " libedit-$LIBEDIT_VERSION"`
disabled_modules=$DISABLED_MODULES
_EOF_

"$PYTHON_EXE" --version

if [ ! -f "$UE_ENGINE_LOCATION/Restricted/NoRedist/Source/ThirdParty/Python3/TPS/PythonLinuxBin.tps" ]
then
    echo "."
    echo "Restore (i.e. revert) any TPS file the copy deleted from $PYTHON_BIN_DIR before checking in."
    echo "."
fi

Log Done.
