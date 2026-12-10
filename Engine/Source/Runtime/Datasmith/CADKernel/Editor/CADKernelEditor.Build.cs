// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
using System.IO;

namespace UnrealBuildTool.Rules
{
	public class CADKernelEditor : ModuleRules
	{
		public CADKernelEditor(ReadOnlyTargetRules Target)
			: base(Target)
		{
			bEnableExceptions = true;
			bUseUnity = false; // TechSoftLibrary.cpp cannot be compiled with the other cpp files.
			//OptimizeCode = CodeOptimization.Never;

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"CADKernel",
					"CADKernelEngine",
					"Engine",
				}
			);

			if (Target.bBuildEditor)
			{
				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"ContentBrowser",
						"EditorFramework",
						"Slate",
						"SlateCore",
						"StaticMeshEditor",
						"ToolMenus",
					}
				);
			}
		}
	}
}