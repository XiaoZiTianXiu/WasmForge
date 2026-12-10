// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class DetailPoseModelEditor : ModuleRules
	{
		public DetailPoseModelEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core"
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"InputCore",
					"UnrealEd",
					"CoreUObject",
					"Engine",
					"Slate",
					"SlateCore",
					"Projects",
					"MLDeformerFramework",
					"MLDeformerFrameworkEditor",
					"DetailPoseModel",
					"NeuralMorphModel",
					"NeuralMorphModelEditor",
					"PropertyEditor",
					"ToolWidgets",
					"DeveloperSettings",
					"GeometryCache",
					"RenderCore",
					"RHI"
				}
			);

			PrivateIncludePathModuleNames.AddRange(
				new string[]
				{
				}
			);
		}
	}
}
