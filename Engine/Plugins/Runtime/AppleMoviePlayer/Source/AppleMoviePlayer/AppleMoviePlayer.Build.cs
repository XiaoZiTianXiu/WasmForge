// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class AppleMoviePlayer : ModuleRules
	{
        public AppleMoviePlayer(ReadOnlyTargetRules Target) : base(Target)
		{
			bRequiresPlatformSDK = true;
			PublicDependencyModuleNames.AddRange(
				new string[] {
					"Core",
				    "CoreUObject",
				    "Engine",
                    "MoviePlayer",
                    "RenderCore",
                    "RHI",
                    "Slate",
					"ApplicationCore",
					"MetalRHI"
				}
			);

			AddEngineThirdPartyPrivateStaticDependencies(Target, "MetalCPP");
        
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"SlateCore",
				}
			);

			if (Target.Platform == UnrealTargetPlatform.Mac)
			{
				PublicFrameworks.AddRange(
					new string[] {
						"QuartzCore"
					}
				);
			}
		}
	}
}
