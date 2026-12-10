// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

// UE 5.9 compat: a shim for UE6's EditorViewport module. UE6 moved viewport types out of UnrealEd into this
// module (55635292, 55639942); 5.9 keeps them in UnrealEd. Modules that name "EditorViewport" (UE6's EditorToolset and
// SceneCaptureToolset) get UnrealEd through the public dependency and UE6's include paths through Public/.
// UE6-only types (FEditorViewportClientBase, IEditorModeInteractionContext, FViewportHoverEffects) are not provided.
[SupportedTargetTypes(TargetType.Editor, TargetType.Program)]
public class EditorViewport : ModuleRules
{
	public EditorViewport(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"Engine",
				"InputCore",
				"Slate",
				"SlateCore",
				"EditorFramework",
				"UnrealEd",
			}
		);
	}
}
