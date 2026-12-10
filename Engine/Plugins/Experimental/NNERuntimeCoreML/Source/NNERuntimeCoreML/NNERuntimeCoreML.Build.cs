// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class NNERuntimeCoreML : ModuleRules
{
	public NNERuntimeCoreML( ReadOnlyTargetRules Target ) : base( Target )
	{
		bRequiresPlatformSDK = true;
		
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"NNE",
			"NNERuntimeCoreMLUtils",
			"Projects"
		});

		if (Target.Platform == UnrealTargetPlatform.Mac || Target.Type == TargetType.Editor)
		{
			PublicDefinitions.Add("WITH_NNE_RUNTIME_COREML");
		}
		
		if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			PublicFrameworks.AddRange(new string[] { "CoreML" });
		}
	}
}
