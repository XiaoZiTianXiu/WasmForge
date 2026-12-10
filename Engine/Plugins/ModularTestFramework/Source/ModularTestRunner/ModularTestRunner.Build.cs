// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ModularTestRunner : ModuleRules
{
	public ModularTestRunner(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		bool bEnableModularTestRunner = Target.bBuildEditor || Target.Configuration != UnrealTargetConfiguration.Shipping;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"ModularTestFramework",
		});

		if (bEnableModularTestRunner)
		{
			PublicDependencyModuleNames.Add("ModularTestResolver");

			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"GameFeatures",
				"Json",
				"JsonUtilities",
				"Projects",
				"AssetRegistry",
				"ControlFlows",
				"AutomationController",
				"AutomationWorker",
			});

			if (Target.bBuildEditor)
			{
				PrivateDependencyModuleNames.Add("MessageLog");
				PrivateDependencyModuleNames.Add("UnrealEd");

				// Soft dependency - include path only, no link. Python support is editor-only.
				PrivateIncludePathModuleNames.Add("PythonScriptPlugin");
			}
		}
	}
}
