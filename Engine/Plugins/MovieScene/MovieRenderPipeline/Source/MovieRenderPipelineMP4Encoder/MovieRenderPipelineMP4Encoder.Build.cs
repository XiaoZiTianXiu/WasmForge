// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class MovieRenderPipelineMP4Encoder : ModuleRules
	{
		public MovieRenderPipelineMP4Encoder(ReadOnlyTargetRules Target) : base(Target)
		{
            PublicDependencyModuleNames.AddRange(				
				new string[] {
					"MovieRenderPipelineCore",
					"MovieRenderPipelineSettings",
					"OpenColorIO",
					"SlateCore",
                });

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
                    "CoreUObject",
                    "Engine",
                }
            );
			
			// The MP4 encoder node's details customization reuses the Movie Render Graph connected-pin lock helper (editor only).
			if (Target.bBuildEditor)
			{
				PrivateDependencyModuleNames.Add("MovieRenderPipelineEditor");
			}

			if (Target.Platform.IsInGroup(UnrealPlatformGroup.Windows))
			{
				PublicDelayLoadDLLs.Add("mfreadwrite.dll");
				PublicDelayLoadDLLs.Add("mfplat.dll");
				PublicDelayLoadDLLs.Add("mfuuid.dll");

				PublicSystemLibraries.Add("mfreadwrite.lib");
				PublicSystemLibraries.Add("mfplat.lib");
				PublicSystemLibraries.Add("mfuuid.lib");

				PrivateIncludePaths.Add("MovieRenderPipelineMP4Encoder/Private/Windows/");
			}
			else if(Target.Platform.IsInGroup(UnrealPlatformGroup.Linux))
			{
				PrivateIncludePaths.Add("MovieRenderPipelineMP4Encoder/Private/GenericPlatform/");
			}
			else if(Target.Platform.IsInGroup(UnrealPlatformGroup.Apple))
			{
				PrivateIncludePaths.Add("MovieRenderPipelineMP4Encoder/Private/GenericPlatform/");
			}
        }
    }
}
