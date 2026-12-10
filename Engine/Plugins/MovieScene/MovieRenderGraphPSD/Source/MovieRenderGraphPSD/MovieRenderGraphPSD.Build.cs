// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MovieRenderGraphPSD : ModuleRules
{
	public MovieRenderGraphPSD(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"MovieRenderPipelineCore",
				"MovieRenderPipelineRenderPasses",
				"SlateCore",
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Engine",
				"ImageCore",
				"ImageWriteQueue",
				"OpenColorIO",
				"OpenColorIOWrapper",
			});

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.Add("PropertyEditor");
		}

		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PrivateDependencyModuleNames.Add("PsdSDK");
			PrivateDefinitions.Add("WITH_MOVIEGRAPH_PSD=1");
		}
		else
		{
			PrivateDefinitions.Add("WITH_MOVIEGRAPH_PSD=0");
		}
	}
}
