// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

namespace UnrealBuildTool.Rules
{
	public class DynamicWind : ModuleRules
	{
		public DynamicWind(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

			PrivateIncludePaths.AddRange(
				new string[] {
					Path.Combine(GetModuleDirectory("Renderer"), "Private"),
					Path.Combine(PluginDirectory, "Shaders")
				}
			);

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"DeveloperSettings"
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Projects",
					"CoreUObject",
					"Engine",
					"SlateCore",
					"Slate",
					"RenderCore",
					"Renderer",
					"RHICore",
					"RHI",
					"RHI",
					"SlateCore",
					"Foliage",
					"Json"
				}
			);

			if (Target.bBuildEditor)
			{
				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"DerivedDataCache",
						"TargetPlatform",
						"ImageCore",
						"MeshBuilder",
						"MeshBuilderCommon",
						"MeshDescription",
						"MeshUtilities",
						"MeshUtilitiesCommon",
						"NaniteUtilities",
						"RawMesh",
						"StaticMeshDescription",
						"SkeletalMeshDescription",
					}
				);

				PrivateIncludePathModuleNames.Add("NaniteBuilder");
				DynamicallyLoadedModuleNames.Add("NaniteBuilder");
			}
		}
	}
}
