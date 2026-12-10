// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedPlatforms(UnrealPlatformClass.All)]
public class StateStreamTestsTarget : TestTargetRules
{
	public StateStreamTestsTarget(TargetInfo Target) : base(Target)
	{
		bCompileWithPluginSupport = false;
		bCompileAgainstCoreUObject = true;

		bBuildWithEditorOnlyData = Target.Platform.IsInGroup(UnrealPlatformGroup.Desktop)
			&& (Target.Configuration == UnrealTargetConfiguration.Debug || Target.Configuration == UnrealTargetConfiguration.Development);

		GlobalDefinitions.Add("UE_STATESTREAM_TIME_TYPE=int64");
	}
}
