// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class BlackmagicMediaEditor : ModuleRules
	{
		public BlackmagicMediaEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[] {
					"Core",
					"CoreUObject",
					"EditorFramework",
					"MediaIOCore",
					"UnrealEd"
				});

			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"AssetDefinition",
					"BlackmagicMedia",
					"BlackmagicMediaOutput",
					"Engine",
					"MediaAssets",
					"MediaIOEditor",
					"MediaPlayerEditor",
					"Projects",
					"SlateCore",
				});

			PrivateIncludePathModuleNames.AddRange(
				new string[] {
					"AssetTools",
				});
		}
	}
}
