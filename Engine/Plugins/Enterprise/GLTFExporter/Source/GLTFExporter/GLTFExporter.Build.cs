// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class GLTFExporter : ModuleRules
{
	public GLTFExporter(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
			}
		);

		if (Target.Platform == UnrealTargetPlatform.Win64 || Target.Platform == UnrealTargetPlatform.Linux || Target.Platform == UnrealTargetPlatform.Mac)
		{
			PublicDefinitions.Add("GLTF_EXPORT_ENABLE=1");

			PrivateIncludePathModuleNames.AddRange(
				new string[]
				{
					"InterchangeImport",
				}
			);
		}
		else
		{
			PublicDefinitions.Add("GLTF_EXPORT_ENABLE=0");
		}

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Json",
				"RenderCore",
				"RHI",
				"ImageWrapper",
				"LevelSequence",
				"MovieScene",
				"MovieSceneTracks",
				"VariantManagerContent",
				"Projects",
				"EngineSettings",
				"Analytics",
				"Landscape",
				"InterchangeEngine",
				"InterchangeCore",
				"InterchangeFactoryNodes",
				"SkeletalMeshDescription"
			}
		);

		if (Target.bBuildEditor)
		{
			// TODO: remove this when we no longer need to include MaterialBakingStructures.h in GLTFMeshData.h
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"MaterialBaking",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"UnrealEd",
					"MessageLog",
					"Slate",
					"SlateCore",
					"MainFrame",
					"InputCore",
					"EditorStyle",
					"PropertyEditor",
					"ToolMenus",
					"ToolWidgets",
					"ContentBrowser",
					"MaterialUtilities",
					"MeshMergeUtilities",
					"MeshDescription",
					"StaticMeshDescription",
					"MeshMergeUtilities",
				}
			);
		}

		bDisableAutoRTFMInstrumentation = true;
	}
}
