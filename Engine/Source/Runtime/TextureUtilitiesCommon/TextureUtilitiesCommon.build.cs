// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class TextureUtilitiesCommon : ModuleRules
{
	public TextureUtilitiesCommon(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"DeveloperSettings",
				"Engine",
			});

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"CoreUObject",
				"ImageCore",
				"Slate",
				"SlateCore",
			});

		// TextureUtilitiesCommon is *incorrectly* in /Runtime/
		// "TextureBuildUtilities" is in /Developer/
		// TextureUtilitiesCommon is not allowed to depend on TextureBuildUtilities

		if (Target.bBuildEditor == true)
		{
			PrivateDependencyModuleNames.Add("TextureBuildUtilities");
		}
	}
}
