// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
    [SupportedTargetTypes(TargetType.Editor, TargetType.Program)]
	public class PIEPreviewDeviceProfileSelector : ModuleRules
	{
        public PIEPreviewDeviceProfileSelector(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateIncludePathModuleNames.Add("Engine");

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
				    "CoreUObject",
                    "Json",
                }
                );

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
                    "PIEPreviewDeviceSpecification",
                    "RHI",
					"JsonUtilities",
					"MaterialShaderQualitySettings",
					"Slate",
					"SlateCore",
                    "ApplicationCore",
					"Engine",
					"EditorFramework",
					"UnrealEd",
                }
			);
		}
	}
}
