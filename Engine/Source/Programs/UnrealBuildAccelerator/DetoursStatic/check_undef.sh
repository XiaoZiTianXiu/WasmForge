#!/bin/bash
# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

# Helper: dump undefined symbols per object from the most recent tmp build dir.
NM=/home/honk/git/android/prebuilts/clang/host/linux-x86/clang-r547379/bin/llvm-nm
TMPDIR=$(ls -td /tmp/tmp.* 2>/dev/null | head -1)
echo "Using $TMPDIR"
for o in "$TMPDIR"/*.o; do
    name=$(basename "$o")
    echo "==== $name ===="
    "$NM" -u "$o"
done
