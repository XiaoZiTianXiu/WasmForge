// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class NNERuntimeLiteRT : ModuleRules
{
	public NNERuntimeLiteRT(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"NNE",
			// "NNELiteRT",
			// "NNELiteRTAbseil",
			// "NNELiteRTCxx",
			"Projects"
		});

		PublicDefinitions.Add("WITH_NNE_RUNTIME_LITERT=0");
	}
}
