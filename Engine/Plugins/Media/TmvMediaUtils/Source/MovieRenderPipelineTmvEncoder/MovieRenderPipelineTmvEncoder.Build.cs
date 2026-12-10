// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class MovieRenderPipelineTmvEncoder : ModuleRules
	{
		public MovieRenderPipelineTmvEncoder(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"ImageCore",
					"MovieRenderPipelineCore",
					"OpenColorIO",
					"RHI",
					"SlateCore",
					"TmvMedia",
				}
			);

			// Todo: other platforms
			if (Target.Platform == UnrealTargetPlatform.Win64)
			{
				PrivateDependencyModuleNames.Add("ApvMedia");
			}
		}
	}
}
