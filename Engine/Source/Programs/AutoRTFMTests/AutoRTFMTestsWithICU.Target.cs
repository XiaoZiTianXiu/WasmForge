// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using UnrealBuildTool;
using System.Collections.Generic;
using UnrealBuildBase;

[SupportedPlatforms(UnrealPlatformClass.All)]
public class AutoRTFMTestsWithICUTarget : AutoRTFMTestsTarget
{
	public AutoRTFMTestsWithICUTarget(TargetInfo Target) : base(Target)
	{
		// Editor uses ICU so we need to test with it too.
		bCompileICU = true;
	}
}
