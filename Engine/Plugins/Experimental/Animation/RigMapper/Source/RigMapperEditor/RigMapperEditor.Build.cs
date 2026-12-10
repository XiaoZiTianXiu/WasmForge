// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class RigMapperEditor : ModuleRules
{
	public RigMapperEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		// Authoring request/result descriptions are part of the editor scripting API.
		bForcePreserveMetaDataInShippingEditor = true;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"EditorSubsystem",
				"UnrealEd",
				"GraphEditor",
				"Engine",
				"RigMapper",
				"ToolsetCore",
				// PUBLIC, not private: Public/CrossRig/RigMapperPreviewScene.h includes AdvancedPreviewScene.h and
				// derives FRigMapperPreviewScene from FAdvancedPreviewScene. A private dependency's include paths
				// are not re-exported, so leaving this private breaks any module that depends on RigMapperEditor
				// the moment it pulls in that header - the same trap RigVMDeveloper sets with UnrealEd.
				"AdvancedPreviewScene",
				"ControlRig"
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Json",
				"EditorFramework",
				"AnimGraph",
				"AnimGraphRuntime",
				"AnimationCore",
				"BlueprintGraph",
				"ControlRigDeveloper",
				"Constraints",
				"RigVM",
				"DesktopPlatform",
				"LevelSequence",
				"MovieScene",
				"MovieSceneTracks",
				"TargetPlatform",
				"AssetTools",
				"Slate",
				"SlateCore",
				"ToolMenus",
				"ContentBrowser",
				"MessageLog",
				"InputCore",
				"Sequencer",
				"AssetRegistry",
				"PropertyEditor",
				"WorkspaceMenuStructure",
				"EditorViewport"
			});
	}
}
