// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class GameFeaturesEditor : ModuleRules
	{
        public GameFeaturesEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
                {
                    "Core",
                    "CoreUObject",
					"GameFeatures",
					"UnrealEd",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AssetTools",
					"AssetRegistry",
					"DataLayerEditor",
					"DataValidation",
					"DeveloperSettings",
					"Engine",
					"ModularGameplay",
					"EditorSubsystem",
					"Projects",
					"EditorFramework",
					"Slate",
					"SlateCore",
					"PropertyEditor",
					"SharedSettingsWidgets",
					"SourceControl",
					"Json"
				}
			);
		}
	}
}
