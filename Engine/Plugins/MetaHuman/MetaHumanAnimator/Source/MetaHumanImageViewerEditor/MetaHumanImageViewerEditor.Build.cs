// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MetaHumanImageViewerEditor : ModuleRules
{
	public MetaHumanImageViewerEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"EditorStyle",
			"SlateCore",
			"MediaAssets",
			"ProceduralMeshComponent",
			"MetaHumanImageViewer",
			"MetaHumanCore",
			"MetaHumanCoreTech"
		});

		PrivateDependencyModuleNames.AddRange(new string[] {
			"CoreUObject",
			"Engine",
			"Slate",
			"InputCore",
			"EditorStyle",
			"UnrealEd",
			"CaptureDataCore",
			"MetaHumanCoreEditor",
		});
	}
}
