// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class DynamicMaterialTextureSetEditor : ModuleRules
{
	public DynamicMaterialTextureSetEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"UnrealEd"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetDefinition",
				"Core",
				"DeveloperSettings",
				"DynamicMaterialTextureSet",
				"EditorWidgets",
				"Engine",
				"InputCore",
				"PropertyEditor",
				"Slate",
				"SlateCore",
			}
		);

		ShortName = "DynMatTexSetEd";
	}
}
