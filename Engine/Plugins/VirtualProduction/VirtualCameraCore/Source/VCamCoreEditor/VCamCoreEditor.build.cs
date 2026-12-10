// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class VCamCoreEditor : ModuleRules
{
	public VCamCoreEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
			}
		);
			
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetDefinition",
				"CinematicCamera",
				"CoreUObject",
				"ConcertSyncClient",
				"ConcertSyncCore", 
				"Engine",
				"EngineAssetDefinitions",
				"EditorFramework",
				"EnhancedInput",
				"InputBlueprintNodes",
				"InputCore",
				"KismetCompiler",
				"LiveLinkInterface",
				"PropertyEditor",
				"Slate",
				"SlateCore",
				"ToolWidgets",
				"UMG", 
				"UMGEditor",
				"UnrealEd",
				"VCamCore",
				"VPUtilities"
			}
		);
	}
}
