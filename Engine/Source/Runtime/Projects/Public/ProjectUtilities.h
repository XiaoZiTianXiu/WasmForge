// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace UE::ProjectUtilities
{
	/**
	 * Allows a monolithic target to control the game directory by the presence of commandline arguments for the project.
	 */
	PROJECTS_API void ParseProjectDirFromCommandline(int32 ArgC, TCHAR* ArgV[]);
}
