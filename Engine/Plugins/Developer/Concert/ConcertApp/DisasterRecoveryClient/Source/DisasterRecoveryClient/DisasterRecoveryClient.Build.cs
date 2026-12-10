// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class DisasterRecoveryClient : ModuleRules
	{
		public DisasterRecoveryClient(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Concert",
					"ConcertClient",
					"ConcertSyncClient",
					"ConcertSyncCore",
					"ConcertSharedSlate",
					"ConcertTransport",
					"DesktopPlatform",
					"Json",
					"EditorFramework",
					"UnrealEd",
					"EditorStyle",
					"InputCore",
					"Serialization",
					"Slate",
					"SlateCore",
					"ToolWidgets",
				}
			);

			if (Target.bBuildEditor)
			{
				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"WorkspaceMenuStructure",
						"DirectoryWatcher",
					}
				);
			}
		}
	}
}
