// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "HAL/Platform.h"

class FName;

/** Provides command line helpers to help in dealing with command parameters */
class STORMSYNCCORE_API FStormSyncCommandLineUtils
{
public:

	/**
	 * Parses a string into tokens, separating switches (beginning with - or /) from
	 * other parameters
	 *
	 * @param	CmdLine		the string to parse
	 * @param	Arguments	[out] filled with all the non-option arguments found in the string
	 */
	static void Parse(const TCHAR* CmdLine, TArray<FName>& Arguments);
};
