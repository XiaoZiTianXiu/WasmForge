// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedPlatforms(UnrealPlatformClass.Desktop)]
public class UbaCacheServiceTarget : TargetRules
{
	public UbaCacheServiceTarget(TargetInfo Target) : base(Target)
	{
		LaunchModuleName = "UbaCacheService";
		UbaAgentTarget.CommonUbaSettings(this, Target);
		GlobalDefinitions.Add("UBA_FIND_MEM_LEAK=1");
	}
}
