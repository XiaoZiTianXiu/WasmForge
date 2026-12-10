// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class AssetReferenceRestrictions : ModuleRules
	{
        public AssetReferenceRestrictions(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
                {
                    "Core",
                    "CoreUObject",
                }
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"DeveloperSettings",
					"DeveloperToolSettings",
					"Engine",
					"EditorSubsystem",
					"UnrealEd",
					"EditorFramework",
					"Projects",
					"DataValidation",
					"Json"
				}
			);
		}
	}
}
