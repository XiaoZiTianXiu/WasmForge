// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedPlatforms("Linux")]
public class SlateFontDialog : ModuleRules
{
	public SlateFontDialog(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"AppFramework",
				"InputCore",
				"Slate",
				"SlateCore"
			}
		);

		PrivateIncludePathModuleNames.AddRange(
			new string[] {
				"TargetPlatform"
			}
		);

		PublicIncludePathModuleNames.AddRange(
			new string[] {
				"DesktopPlatform"
			}
		);

		AddEngineThirdPartyPrivateStaticDependencies(Target, new string[]
		{
			"FreeType2",
			"FontConfig"
		});
	}
}
