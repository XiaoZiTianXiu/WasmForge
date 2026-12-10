// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class UAFAnimNodeTestSuite : ModuleRules
	{
		public UAFAnimNodeTestSuite(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

			bAllowUETypesInNamespaces = true;

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"UAF",
					"UAFAnimGraph",
					"UAFAnimNode",
				}
			);

			if (Target.bBuildEditor == true)
			{
				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"AdvancedPreviewScene",
						"AssetRegistry",
						"UnrealEd",
						"UAFUncookedOnly",
						"UAFAnimNodeUncookedOnly",
						"UAFAnimNodeEditor",
						"UAFAnimNodeTestData",
						"UAFEditor",
						"WorkspaceEditor",
						"ControlRig",
						"RigVM",
						"RigVMDeveloper",
						"UAFControlRig",
						"GraphEditor",
						"Slate",
						"SlateCore",
					}
				);
			}
		}
	}
}
