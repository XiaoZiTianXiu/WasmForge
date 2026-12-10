#!/bin/bash
# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

# TODO: check if this is under UE_SDKS_ROOT ?
CURRENT_FOLDER=$(cd "$(dirname "$BASH_SOURCE")" ; pwd)
echo "$CURRENT_FOLDER"

OUTPUT_ENV_VARS_FOLDER="$CURRENT_FOLDER/.."

rm "$OUTPUT_ENV_VARS_FOLDER/OutputEnvVars.txt"
