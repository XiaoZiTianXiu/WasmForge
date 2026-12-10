// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;

namespace UnrealBuildTool.Rules
{
    public class MutableTools : ModuleRules
    {
        public MutableTools(ReadOnlyTargetRules Target) : base(Target)
		{
			ShortName = "MuT";

			DefaultBuildSettings = BuildSettingsVersion.Latest;
			IWYUSupport = IWYUSupport.KeepAsIsForNow;

			PrivateIncludePathModuleNames.AddRange(
                new string[] {
					"Landscape",
				}
			);

			PublicDependencyModuleNames.AddRange(
                new string[] {
					"MutableRuntime",
					"Core",
					"CoreUObject",
					"GeometryCore",
					"ImageCore",
					"TextureCompressor",
					"TextureBuildUtilities",
					"Engine",
				}
			);
		}
	}
}
