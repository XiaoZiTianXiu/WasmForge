// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

/**
 * The Movie Render Graph half of Unreal Canvas: preset resolution, variable overrides, output-resolution
 * conforming, the memory output node, and the async sequence render itself.
 *
 * Its own module because there are now two hosts for it. This code was written inside UnrealCanvasBridge,
 * where the MCP tools live, and the Canvas node editor needs exactly the same render -- but taking a
 * dependency on UnrealCanvasBridge to get it would drag Python, WebBrowser, OpenCV and AIAssistant into an
 * editor that wants none of them. That is not a hypothetical: UnrealCanvasAssetCache was moved out of
 * UnrealCanvasBridge into this plugin for that precise reason, and UnrealCanvasBridge.Build.cs still carries the
 * note explaining why. This is the same move for the same reason.
 *
 * The line it draws: everything here is about producing frames, and nothing here knows who asked. No
 * ModelContextProtocol, no Unreal Canvas node graph, no HTTP -- the extracted files referenced none of them
 * already, which is what made the split a move rather than a rewrite.
 */
public class UnrealCanvasRender : ModuleRules
{
	public UnrealCanvasRender(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			// The output nodes ARE UMovieGraphNodes and the render entry point takes a
			// UMovieGraphConfig, so these are in the public headers rather than behind them.
			"MovieRenderPipelineCore",
			"MovieRenderPipelineRenderPasses",
			"LevelSequence",
			// FJsonDomBuilder and the Params object the render reads its overrides from.
			"Json",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			// GEditor, the queue subsystem, and the editor world the job renders against.
			"UnrealEd",
			"MovieRenderPipelineEditor",
			// MRG's H.264 output node, which MakeOutputNodeForFormat finds by script path, as it does the
			// TMV node.
			"MovieRenderPipelineMP4Encoder",
			"MovieScene",
			"MovieSceneTracks",
			"CinematicCamera",
			// ULevelSequenceEditorBlueprintLibrary::GetBoundObjects, which is how a sequence's
			// possessables are resolved against the live editor world.
			"LevelSequenceEditor",
			"Sequencer",
			// FLevelEditorViewportClient, for the pilot snapshot taken around a render.
			"LevelEditor",
			"AssetRegistry",
			"JsonUtilities",
			"ImageCore",
			"ImageWrapper",
			"Slate",
			"SlateCore",
			// MovieGraphImageSequenceOutputNode.h, for MRG's PNG node, includes MoviePipelineEXROutput.h.
			"Imath",
			"UEOpenExr",
		});

		// UnrealCanvasExternalNames.h: header-only constants, so no link dependency.
		PrivateIncludePathModuleNames.Add("UnrealCanvasClient");
	}
}
