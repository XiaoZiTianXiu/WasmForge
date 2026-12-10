// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using UnrealBuildTool;
using System.Collections.Generic;
using UnrealBuildBase;

[SupportedPlatforms(UnrealPlatformClass.All)]
public class AutoRTFMTestsWithSTATSTarget : AutoRTFMTestsTarget
{
	public AutoRTFMTestsWithSTATSTarget(TargetInfo Target) : base(Target)
	{
		GlobalDefinitions.Remove("ENABLE_STATNAMEDEVENTS=1");
		GlobalDefinitions.Remove("ENABLE_STATNAMEDEVENTS_UOBJECT=1");
		GlobalDefinitions.Add("FORCE_USE_STATS=1");
	}
}
