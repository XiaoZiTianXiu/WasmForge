// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class AvfMediaCapture : ModuleRules
	{
		public AvfMediaCapture(ReadOnlyTargetRules Target) : base(Target)
		{
			bRequiresPlatformSDK = true;

			DynamicallyLoadedModuleNames.AddRange(
				new string[] {
					"Media",
				});

			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"Core",
					"Engine",
					"ApplicationCore",
					"MediaUtils",
					"RenderCore",
					"RHI",
					"MetalRHI",
					"AvfMedia"
				});
			
			if (Target.bBuildEditor)
			{
				PrivateDependencyModuleNames.AddRange(new string[] {
					"UnrealEd", 
					"CoreUObject"
				});
			}

			AddEngineThirdPartyPrivateStaticDependencies(Target, "MetalCPP");
			
			PrivateIncludePathModuleNames.AddRange(
				new string[] {
					"Media",
				});


			PublicFrameworks.AddRange(
				new string[] {
					"CoreMedia",
					"CoreVideo",
					"AVFoundation",
					"AudioToolbox",
					"MediaToolbox",
					"QuartzCore"
				});
		}
	}
}
