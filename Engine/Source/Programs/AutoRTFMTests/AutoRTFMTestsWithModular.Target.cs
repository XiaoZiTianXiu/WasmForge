// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using UnrealBuildTool;
using System.Collections.Generic;
using UnrealBuildBase;

[SupportedPlatforms(UnrealPlatformClass.All)]
public class AutoRTFMTestsWithModularTarget : AutoRTFMTestsTarget
{
	public AutoRTFMTestsWithModularTarget(TargetInfo Target) : base(Target)
	{
		LinkType = TargetLinkType.Modular;
		GlobalDefinitions.Add("AUTORTFMTESTS_NO_PEEKING_AT_PRIVATES=1");
	}
}
