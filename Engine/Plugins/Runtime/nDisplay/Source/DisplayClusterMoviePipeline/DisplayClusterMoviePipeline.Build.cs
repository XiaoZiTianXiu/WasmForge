// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class DisplayClusterMoviePipeline : ModuleRules
{
	public DisplayClusterMoviePipeline(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"Engine",
				"Json",
				"Imath",
				"UEOpenExr", // Needed for multilayer EXRs
				"UEOpenExrRTTI", // Needed for EXR metadata
				"Renderer", // Needed for the OCIO view extension (post-process pass callbacks)
				"DisplayCluster"
			}
		);

		PublicDependencyModuleNames.AddRange(
			new string[] {
				"MovieRenderPipelineCore",
				"MovieRenderPipelineRenderPasses",
				"CinematicCamera",
				"MovieScene",
				"LevelSequence",
				"ImageWriteQueue",
				"RenderCore",
				"RHI",
				"ActorLayerUtilities",
				"OpenColorIO",
				"DisplayCluster",
				"DisplayClusterConfiguration",
			}
		);
	}
}
