// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class NDIMediaEditor : ModuleRules
{
	public NDIMediaEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"Engine",
				"MediaIOCore",
				"MediaIOEditor",
				"NDIMedia",
				"Slate",
				"SlateCore",
				"TimeManagement",
				"UnrealEd",
			});
		
		PrivateIncludePathModuleNames.AddRange(
			new string[] {
				"AssetTools",
				"TargetPlatform",
			});

		PrivateDependencyModuleNames.AddRange(
		new string[] {
				"AssetDefinition",
				"MediaPlayerEditor",
				"Projects",
			});
	}
}
