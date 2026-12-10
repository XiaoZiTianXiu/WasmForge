// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class UAFStateTree : ModuleRules
	{
		public UAFStateTree(ReadOnlyTargetRules Target) : base(Target)
		{
			bAllowUETypesInNamespaces = true;
			
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"RigVM",
					"UAFAnimGraph",
					"UAFAnimNode",
					"UAFDefaultNotifies"
				});

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"StateTreeModule",
					"Engine",
					"GameplayTags",
					"UAF",
					"HierarchyTableRuntime",
					"HierarchyTableAnimationRuntime",
				}
			);

			if (Target.bBuildEditor == true)
			{
				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"UAFAnimGraph",
						"UAFAnimGraphUncookedOnly",
						"UAFEditor",
						"UAFUncookedOnly",
						"RigVMDeveloper",
						"StateTreeEditorModule",
						"UnrealEd"
					});
			}
		}
	}
}