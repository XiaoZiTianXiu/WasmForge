// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class LiveLinkUnrealDevice : ModuleRules
{
	public LiveLinkUnrealDevice(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"Engine",
				"InputCore",
				"LiveLink",
				"LiveLinkDevice",
				"LiveLinkHub",
				"LiveLinkHubMessaging",
				"LiveLinkSequencer",
				"Messaging",
				"Networking",
				"Projects",
				"Slate",
				"SlateCore",
				"TakeRecorder",
				"TakesCore",
			}
		);

		CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;
	}
}
