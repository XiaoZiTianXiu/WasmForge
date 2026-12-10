// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class TextureBuildUtilities : ModuleRules
{
	public TextureBuildUtilities(ReadOnlyTargetRules Target) : base(Target)
	{
		// TextureBuildUtilities can be used in TBW so cannot depend on Engine

		// Include only , no link :
		PrivateIncludePathModuleNames.AddRange(new string[]
		{
			"TextureCompressor",
			"Engine"
		});

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",			
				"ImageCore",
				"TextureFormat",
			}
			);

	}
}
