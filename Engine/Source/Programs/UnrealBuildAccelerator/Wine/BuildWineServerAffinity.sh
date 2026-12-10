#!/bin/sh
# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

# Builds UbaWineServerAffinity.so, an LD_PRELOAD shim for wineserver that stops Wine from
# pinning every thread to CPUs 0-63 on hosts with more than 64 logical processors.
# See UbaWineServerAffinity.c for details. Plain gcc/clang; no Wine headers needed.
cd "$(dirname "$0")"
cc -shared -fPIC -O2 -Wall -Wextra -o ../../../../Binaries/Win64/UnrealBuildAccelerator/x64/UbaWineServerAffinity.so UbaWineServerAffinity.c -ldl
