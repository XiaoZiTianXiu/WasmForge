// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;


[SupportedPlatforms("Win64", "Linux")]
public class SwitchboardListenerTestsTarget : TestTargetRules
{
	public SwitchboardListenerTestsTarget(TargetInfo Target) : base(Target)
	{
		SolutionDirectory = "Programs/Switchboard";
		LaunchModuleName = "SwitchboardListenerTests";

		// Don't pull in LaunchEngineLoop
		GlobalDefinitions.Add("SWITCHBOARD_LISTENER_EXCLUDE_MAIN=1");

		ExtraModuleNames.Add(LaunchModuleName);
	}
}
