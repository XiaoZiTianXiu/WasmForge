// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;
using System.IO;

public class GPUReshapeUE : ModuleRules
{
	public GPUReshapeUE(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.CPlusPlus;
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core"
			}
		);

		bDisableStaticAnalysis = true;
		bUseUnity = false;

		PublicSystemIncludePaths.Add(Path.Combine(ModuleDirectory, "Include"));
	}
}
