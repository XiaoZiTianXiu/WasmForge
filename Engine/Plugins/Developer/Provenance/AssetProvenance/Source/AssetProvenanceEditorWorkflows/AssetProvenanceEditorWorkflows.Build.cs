// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AssetProvenanceEditorWorkflows : ModuleRules
{
	public AssetProvenanceEditorWorkflows(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				// UProvenanceEditorWorkflowSettings is declared in a public header.
				"DeveloperSettings",
			}
			);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetProvenance",
				"Engine",
				"Slate",
				"SlateCore",
				// SCustomDialog, for asking whether an existing provenance sidecar may be overwritten.
				"ToolWidgets",
				// UImportSubsystem, for hearing about every asset an import creates, and UFactory / UAssetImportData, for
				// finding the file it was created from.
				"UnrealEd",
			}
			);
	}
}
