// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ShaderPlatformConfigEditor : ModuleRules
{
	public ShaderPlatformConfigEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"InputCore",
				"Engine",
				"Slate",
				"SlateCore",
				"RHI",
				"RenderCore",

				"PropertyEditor",
				"UnrealEd",
				"CoreUObject",
				"TargetPlatform",
			}
		);

		PublicIncludePathModuleNames.AddRange(
			new string[] {
				"Engine",
				"RHI",
			}
		);
	}
}
