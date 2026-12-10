// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MetaHumanPipelineCore : ModuleRules
{
	public MetaHumanPipelineCore(ReadOnlyTargetRules Target) : base(Target)
	{
		bool bUseOpenCV = false;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Eigen",
		});

		PrivateDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"EventLoop",
			"ModelingOperators",
			"NNE",
			"SpeechAnimationSolver",
			"AudioPlatformConfiguration",
			"CaptureDataCore",
			"MetaHumanCoreTech",
			"MetaHumanCaptureData",
			"Projects"
		});

		if (Target.Type == TargetType.Editor)
		{
			PrivateDependencyModuleNames.Add("UnrealEd");
		}

		if (bUseOpenCV)
		{
			PrivateDefinitions.Add("USE_OPENCV");
			PrivateDependencyModuleNames.Add("OpenCVHelper");
			PrivateDependencyModuleNames.Add("OpenCV");
		}
	}
}
