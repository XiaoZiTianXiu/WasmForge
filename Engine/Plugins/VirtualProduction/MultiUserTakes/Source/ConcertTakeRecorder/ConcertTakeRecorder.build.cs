// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ConcertTakeRecorder : ModuleRules
{
	public ConcertTakeRecorder(ReadOnlyTargetRules Target) : base(Target)
	{
        PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
			}
		);

        PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Concert",
				"ConcertSyncClient",
				"ConcertSyncCore",
				"ConcertTransport",
				"EditorStyle",
				"InputCore",
				"LevelSequence",
				"Projects",
				"Slate",
				"SlateCore",
				"TakesCore",
				"TakeRecorder",
				"UnrealEd",
				"Engine"
			}
        );
    }
}
