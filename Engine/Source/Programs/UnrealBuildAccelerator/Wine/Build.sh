#!/bin/sh
# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

cd "$(dirname "$0")"

EXTRA_FLAGS="-O2 -DNDEBUG -I../Core/Public"

if [ -d "/usr/include/wine/wine/windows" ]; then
    EXTRA_FLAGS="$EXTRA_FLAGS -I/usr/include/wine/wine/windows"
fi

winegcc -shared -m64 -Wno-changes-meaning $EXTRA_FLAGS UbaWineWindows.cpp UbaWineLinux.cpp UbaWineFileSystemLinux.cpp UbaWineWindows.def -o ../../../../Binaries/Win64/UnrealBuildAccelerator/x64/UbaWine.dll.so