// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class AjaMediaEditor : ModuleRules
	{
		public AjaMediaEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"AjaMedia",
					"AjaMediaOutput",
					"AssetDefinition",
					"Core",
					"CoreUObject",
					"EditorFramework",
					"Engine",
					"MediaAssets",
					"MediaIOCore",
					"MediaIOEditor",
					"MediaPlayerEditor",
					"Projects",
					"PropertyEditor",
					"Settings",
					"Slate",
					"SlateCore",
					"TimeManagement",
					"UnrealEd"
				});

			PrivateIncludePathModuleNames.AddRange(
				new string[] {
					"AssetTools"
				});
		}
	}
}
