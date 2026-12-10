// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class GaussianSplat : ModuleRules
	{
		public GaussianSplat(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

			PublicDependencyModuleNames.AddRange(new[] { "Core", "GaussianSplatShader" });

			PrivateDependencyModuleNames.AddRange(
				new[]
				{
					"CoreUObject",
					"Engine",
					"Projects",
					"RenderCore",
					"RHI"
				}
			);

			if (Target.bBuildEditor == true)
			{
				PrivateDependencyModuleNames.AddRange(
					new[]
					{
						"DerivedDataCache",
						"TargetPlatform",
						"UnrealEd"
					}
				);

				// Necessary for JacobiSVD::EigenSolver3
				PrivateIncludePathModuleNames.Add("NaniteUtilities");
			}
		}
	}
}
