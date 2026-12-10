// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class TextureFormat : ModuleRules
{
	public TextureFormat(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
			}
		);

		PrivateIncludePathModuleNames.AddRange(new string[]
		{
			"TextureCompressor"
		});

		//AddEngineThirdPartyPrivateStaticDependencies(Target, "nvTextureTools");
	}
}
