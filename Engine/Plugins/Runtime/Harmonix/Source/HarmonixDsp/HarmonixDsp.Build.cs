// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class HarmonixDsp : ModuleRules
{
	public HarmonixDsp(ReadOnlyTargetRules Target) : base(Target)
	{
		//OptimizeCode = CodeOptimization.Never;

		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Engine",
				"Core",
				"CoreUObject",
				"DeveloperSettings",
				"HarmonixMidi",
				"AudioExtensions",
				"Harmonix"
			});
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"SignalProcessing"
			});

		if (Target.bBuildEditor == true)
		{
			PrivateDependencyModuleNames.Add("AssetRegistry");
			PrivateDependencyModuleNames.Add("UnrealEd");
		}

		AddHmxDefines();
	}

	private void AddHmxDefines()
	{
		PublicDefinitions.Add("SIMD_IN_DEBUG=1");
		PublicDefinitions.Add("FUSION_VOICE_DEBUG_DUMP_ENABLED=0");
	}
}
