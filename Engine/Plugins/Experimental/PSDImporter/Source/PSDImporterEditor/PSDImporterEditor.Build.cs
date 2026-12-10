// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class PSDImporterEditor : ModuleRules
{
	public PSDImporterEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"PSDImporterCore",
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetDefinition",
				"DeveloperSettings",
				"EditorFramework",
				"EditorSubsystem",
				"Engine",
				"ImageCore",
				"InputCore",
				"MaterialEditor",
				"PSDImporter",
				"Projects",
				"SequencerCore",
				"Slate",
				"SlateCore",
				"UnrealEd",
			});

		AddEngineThirdPartyPrivateStaticDependencies(Target, "PsdSDK");
	}
}
