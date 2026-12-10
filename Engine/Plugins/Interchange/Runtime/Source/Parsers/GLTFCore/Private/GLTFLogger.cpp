// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GLTFLogger.h"

#include "CoreGlobals.h"

namespace GLTF
{
	EMessageSeverity RuntimeWarningSeverity()
	{
		if (GIsAutomationTesting)
		{
			return EMessageSeverity::Display;
		}
		else
		{
			return EMessageSeverity::Warning;
		}
	}
}  // namespace GLTF
