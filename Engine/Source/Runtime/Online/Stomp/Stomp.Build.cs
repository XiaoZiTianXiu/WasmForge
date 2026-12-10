// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class Stomp : ModuleRules
{
	protected virtual bool bPlatformSupportsStomp
	{
		get
		{
			return Target.Platform == UnrealTargetPlatform.Win64 ||
				Target.Platform == UnrealTargetPlatform.Mac ||
				Target.IsInPlatformGroup(UnrealPlatformGroup.Unix);
		}
	}
	public Stomp(ReadOnlyTargetRules Target) : base(Target)
    {
		bool bShouldUseModule = bPlatformSupportsStomp;

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core"
			}
		);

		if (bShouldUseModule)
		{
			PublicDefinitions.Add("WITH_STOMP=1");

			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"WebSockets"
				}
			);
		}
		else
		{
			PublicDefinitions.Add("WITH_STOMP=0");
		}
	}
}
