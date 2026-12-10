// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class NaniteDisplacedMesh : ModuleRules
	{
		public NaniteDisplacedMesh(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"ImageCore",
					"GeometryCore",
					"RenderCore",
					"RHI",
					"SlateCore",
				}
			);

			if (Target.bBuildEditor)
			{
				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"AssetTools",
						"DerivedDataCache",
						"ImageCore",
						"MeshBuilder",
						"MeshBuilderCommon",
						"MeshDescription",
						"MeshUtilities",
						"MeshUtilitiesCommon",
						"NaniteUtilities",
						"RawMesh",
						"StaticMeshDescription",
					}
				);

				PrivateIncludePathModuleNames.Add("NaniteBuilder");
				DynamicallyLoadedModuleNames.Add("NaniteBuilder");
			}
		}
	}
}
