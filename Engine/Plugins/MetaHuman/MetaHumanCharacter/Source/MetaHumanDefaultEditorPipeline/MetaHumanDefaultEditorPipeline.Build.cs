// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

public class MetaHumanDefaultEditorPipeline : ModuleRules
{
	public MetaHumanDefaultEditorPipeline(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"HairStrandsCore",
			"ChaosClothAssetEngine",
			"ChaosOutfitAssetEngine",
			"MetaHumanCharacter",
			"MetaHumanCharacterEditor",
			"MetaHumanCharacterPalette",
			"MetaHumanCharacterPaletteEditor",
			"MetaHumanDefaultPipeline",
			"MetaHumanSDKRuntime",
			"MetaHumanCoreTech",
			"TextureGraph",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"MetaHumanCoreTechLib",
			"UnrealEd",
			"SlateCore",
			"Slate",
			"Kismet",
			"SubobjectDataInterface",
			"DataflowEngine",
			"MetaHumanSDKEditor",
			"PerformanceCaptureCore",
			"IKRig",
			"FileUtilities",
			"RigLogicModule",
			"Projects",
			"RenderCore",
			"AssetTools",
			"MaterialEditor",
			"Json",
			"PluginUtils",
			"RigLogicModule",
			"ControlRigDeveloper",
			"EditorScriptingUtilities",
			"Blutility",
			"GeometryScriptingCore",
			"SkeletalMeshUtilitiesCommon",
			"ImageCore",
			"MeshBoneReduction",
			"MeshUtilities",
			"EditorWidgets",
			"PropertyEditor"
		});
	}
}
