#!/bin/sh
# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

set -e

SCRIPT_PATH=$0
if [ -h "$SCRIPT_PATH" ]; then
	SCRIPT_PATH=$(dirname "$SCRIPT_PATH")/$(readlink "$SCRIPT_PATH")
fi
cd "$(dirname "$SCRIPT_PATH")"

# Swallow the arguments passed in to this script; we don't need them when running a hook
./GitDependencies.sh
