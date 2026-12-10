// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;

namespace UnrealBuildTool.Rules
{
	using System.IO;

	public class BlackmagicMedia : ModuleRules
	{
		public BlackmagicMedia(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
			IWYUSupport = IWYUSupport.None;

			DynamicallyLoadedModuleNames.AddRange(
				new string[] {
					"Media",
				});

			PublicDependencyModuleNames.AddRange(
				new string[] {
					"Core",
					"CoreUObject",
					"MediaAssets",
					"MediaIOCore",
					"RHI",
					"TimeManagement",
					"RenderCore"
				});

			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"BlackmagicCore",
					"Engine",
					"MediaUtils",
					"OpenColorIO",
					"Projects",
					"SlateCore"
                });

			PrivateIncludePathModuleNames.AddRange(
				new string[] {
					"Media",
				});
		}
	}
}
