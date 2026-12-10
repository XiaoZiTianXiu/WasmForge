// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreGlobals.h"
#include "Misc/Build.h"

namespace Metasound
{
	// Returns true if a MetaSound is expected to execute, false if not.
	METASOUNDGRAPHCORE_API bool CanEverExecuteGraph(bool bIsCooking = false);
} // namespace Metasound
