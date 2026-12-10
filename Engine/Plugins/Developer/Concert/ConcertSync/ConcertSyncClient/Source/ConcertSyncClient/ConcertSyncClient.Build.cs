// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class ConcertSyncClient : ModuleRules
	{
		public ConcertSyncClient(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"Concert",
					"ConcertClient",
					"ConcertSyncCore"
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AssetRegistry",
					"ConcertTransport",
					"FileSandboxCore",
					"HeadMountedDisplay",
					"InputCore",
					"JsonUtilities",
					"LevelSequence",
					"MovieScene",
					"RenderCore",
					"TimeManagement",
					"SlateCore",
					"Slate",
					"SourceControl",
					"Serialization",
					"TraceLog"
                }
            );

			if (Target.bBuildEditor)
			{
				PrivateIncludePathModuleNames.AddRange(
					new string[]
					{
						"DirectoryWatcher",
					}
				);

				DynamicallyLoadedModuleNames.AddRange(
					new string[]
					{
						"DirectoryWatcher",
					}
				);

				PrivateDependencyModuleNames.AddRange(
					new string[] {
						"EditorFramework",
						"EditorStyle",
						"EngineSettings",
						"LevelEditor",
						"Sequencer",
						"UnrealEd",
						"TypedElementRuntime",
						"TypedElementFramework",
						"ViewportInteraction",
						"VREditor",
					}
				);
			}
		}
	}
}
