// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class UAFAnimGraphTestSuite : ModuleRules
	{
		public UAFAnimGraphTestSuite(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
			bDisableStaticAnalysis = true;

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"CQTest",
					"Engine",
					"UAF",
					"UAFTestSuite",
					"UAFAnimGraph",
					"RigVM", 
					"PythonScriptPlugin",
				}
			);

			if (Target.bBuildEditor == true)
			{
				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"UnrealEd",
						"UAFUncookedOnly",
						"UAFEditor",
						"RigVMDeveloper",
						"UAFAnimGraphEditor",
						"UAFAnimGraphUncookedOnly",
					}
				);
			}
		}
	}
}