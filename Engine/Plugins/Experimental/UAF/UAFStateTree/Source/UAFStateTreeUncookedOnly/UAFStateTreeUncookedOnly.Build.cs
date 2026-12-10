// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class UAFStateTreeUncookedOnly : ModuleRules
	{
		public UAFStateTreeUncookedOnly(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"StateTreeEditorModule",
				"PropertyBindingUtils",
				"RigVM",
				"RigVMDeveloper"
			});

			if (Target.bBuildEditor)
			{
				// GEditor / IsPlaySessionInProgress() for the PIE guard in RecompileVM.
				PrivateDependencyModuleNames.Add("UnrealEd");
			}
			
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"StateTreeModule",
					"Engine",
					"WorkspaceEditor",
					"SlateCore",
					"UAF",
					"UAFUncookedOnly",
					"UAFStateTree",
					"UAFAnimGraph",
					"UAFAnimNode",
					"UAFAnimGraphUncookedOnly"
				}
			);
		}
	}
}