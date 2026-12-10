// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class UnrealCanvasGraphEditor : ModuleRules
{
	public UnrealCanvasGraphEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// UnrealCanvasViewers is linked for the preview-registry API only. This module must never name a
		// concrete viewer, and must never contain a Unreal Canvas node kind literal: everything it knows
		// about kinds comes from the server's node-kind manifest and service schema at runtime.
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"UnrealCanvasClient",
			"UnrealCanvasViewers",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			// The clipboard, for copying a generation's error message off a node.
			"ApplicationCore",
			// The node toolbar's "import to Content Browser", which promotes a cached conversion into
			// user content and then reveals it. Both halves are the cache's own operation
			// (UUnrealCanvasAssetConversionCache::PromoteEntry) -- this module only asks whether the extension
			// is one the cache knows, which is a capability question, not a node-kind one.
			"ContentBrowser",
			// The system Save dialog behind the node toolbar's Save.
			"DesktopPlatform",
			// FEditorUndoClient, which lives here rather than in UnrealEd -- the graph view listens for
			// undo so a restored node position moves the picture and not just the data.
			"EditorFramework",
			"GraphEditor",
			"InputCore",
			// The canvas document IS the parsed JSON -- this module reads it directly rather than
			// through a struct mirror, which is what keeps unmodelled fields intact.
			"Json",
			// The node toolbar's Content Browser import. Named here rather than inherited: UnrealCanvasViewers
			// depends on it PRIVATELY, and correctly so -- no public header of that module exposes a
			// converted asset.
			"UnrealCanvasAssetCache",
			"Projects",
			"Slate",
			"SlateCore",
			"ToolMenus",
			"UnrealEd",
			"WorkspaceMenuStructure",
		});
	}
}
