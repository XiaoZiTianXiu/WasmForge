// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class AvidDNxMedia : ModuleRules
	{
		public AvidDNxMedia(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"MovieSceneCapture",
					"Projects",
					"MovieRenderPipelineCore",
					"SlateCore",
					"OpenColorIO",
				}
			);

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
                    "DNxHR",
                    "DNxMXF",
                    "DNxUncompressed"
                }
			);
        }
    }
}
