// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FString;

namespace UE::FileSandboxCore
{
/** Parses the command line once engine start up is done; this is only done if command line arguments should be parsed, i.e. not running commandlet. */
void RegisterStartupCommandLineDelegate();

/** Parses command line commands that are intended for engine startup. */
void ParseStartupCommandLine();

/** @return The default sandbox directory set via command line, or empty no (valid) directory is set. */
FString ParseDefaultSandboxDirectory();
}
