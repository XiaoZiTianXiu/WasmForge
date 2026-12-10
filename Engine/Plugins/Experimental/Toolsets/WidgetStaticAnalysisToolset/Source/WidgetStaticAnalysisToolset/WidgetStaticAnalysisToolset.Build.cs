// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class WidgetStaticAnalysisToolset : ModuleRules
{
	public WidgetStaticAnalysisToolset(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"ToolsetRegistry",
				"ToolsetRegistryEditor",
				"UMG",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"UnrealEd",
				"Slate",
				"SlateCore",
				"UMGEditor",
				"Kismet",
				"AssetRegistry",
				"DataValidation",
				"FieldNotification",
				"MessageLog",
				"BlueprintGraph",
				"MovieScene",
				"MovieSceneTracks",
				"ModelViewViewModel",
				"ModelViewViewModelBlueprint",
				"ModelViewViewModelEditor",
			}
		);
	}
}
