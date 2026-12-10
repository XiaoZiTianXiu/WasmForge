// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class UAFTestSuite : ModuleRules
	{
		public UAFTestSuite(ReadOnlyTargetRules Target) : base(Target)
		{
			
			PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"UAF",
					"RigVM",
					"UniversalObjectLocator",
				}
			);

			if (Target.bBuildEditor == true)
			{
				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"UnrealEd",
						"AssetTools",
						"SourceControl",
						"UAFUncookedOnly",
						"UAFEditor",
						"PythonScriptPlugin",
						"RenderCore",
						"RHI",
						"RigVMDeveloper",
						"Slate",
						"UAFAnimGraph",
						"UAFAnimGraphEditor",
						"WorkspaceEditor",
					}
				);
			}
		}
	}
}