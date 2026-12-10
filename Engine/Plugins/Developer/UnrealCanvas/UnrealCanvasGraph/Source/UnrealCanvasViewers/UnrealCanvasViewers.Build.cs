// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class UnrealCanvasViewers : ModuleRules
{
	public UnrealCanvasViewers(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// The Gaussian-splat scene-content handler links the plugin's component type directly. Same
		// directory probe, same reasoning, as UnrealCanvasAssetCache's -- a build without the plugin registers
		// no splat conversion kind either, so the two halves go missing together and a `.ply` result
		// reports "no viewer" rather than half-working.
		bool bHasGaussianSplat = System.IO.Directory.Exists(
			System.IO.Path.Combine(EngineDirectory, "Plugins", "GaussianSplat"));
		PrivateDefinitions.Add("UNREALCANVAS_HAS_GSPLAT=" + (bHasGaussianSplat ? "1" : "0"));
		if (bHasGaussianSplat)
		{
			PrivateDependencyModuleNames.Add("GaussianSplat");
		}

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			// FUnrealCanvasNavigationState carries an FJsonObject through a public header. Public rather than
			// private because a host holding one has to be able to serialise it -- the debug channel
			// publishes the carried camera, which is what lets a gate assert the restore rather than
			// assert that the picture changed.
			"Json",
			// SUnrealCanvasMediaPreview holds a UMediaPlayer/UMediaTexture, and it is a public header.
			"MediaAssets",
			"UnrealCanvasClient",
			"Slate",
			"SlateCore",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			// FImage, for capturing the 3D preview's current view as a node thumbnail.
			"ImageCore",
			// The 3D preview: FAdvancedPreviewScene gives it the SAME UAssetViewerSettings profile the
			// static-mesh editor uses, which is what makes "view it natively" a comparable claim rather
			// than a viewport with invented lighting.
			"AdvancedPreviewScene",
			// SEditorViewport / FEditorViewportClient / UDebugSkelMeshComponent all live here.
			"UnrealEd",
			// FEditorViewportClient's *base* -- FEditorViewportClientBase and FViewportCameraTransform --
			// was split out into its own module. UnrealEd's header pulls it in, so the code compiles
			// without this and only fails at link, which is why it is worth naming the reason here.
			"EditorViewport",
			// UUnrealCanvasAssetConversionCache: a glb/ply/spz result is a file on disk until
			// something imports it, and the cache is what does that -- once per (content
			// hash, recipe), shared by every editor that opens the same Unreal Canvas project.
			// Private because no public header of this module exposes a converted asset;
			// the 3D factories resolve one and hand a viewport a UObject.
			"UnrealCanvasAssetCache",
			"ImageWidgets",
			"InputCore",
			// UMediaSoundComponent is a USynthComponent.
			"AudioMixer",
			// FMediaPlayerFacade, for the time of the sound being heard.
			"MediaUtils",
			// IMediaModule + IMediaPlayerFactory: how the video factory asks what this build can play
			// rather than asserting it from a list of extensions.
			"Media",
			"Projects",
			// FUnrealCanvasTmvCache: background TMV transcodes of the clips the viewers play.
			"TmvMedia",
		});
	}
}
