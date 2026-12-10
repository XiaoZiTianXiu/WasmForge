// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedTargetTypes(TargetType.Editor, TargetType.Program)]
public class PackagesDialog : ModuleRules
{
	public PackagesDialog(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateIncludePathModuleNames.Add("AssetTools");

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"ApplicationCore",
				"Core", 
				"CoreUObject", 
                "InputCore",
				"Slate", 
				"SlateCore",
				"UnrealEd",
				"SourceControl",
				"AssetRegistry",
				"ToolWidgets",
			}
		);

		DynamicallyLoadedModuleNames.Add("AssetTools");
	}
}
