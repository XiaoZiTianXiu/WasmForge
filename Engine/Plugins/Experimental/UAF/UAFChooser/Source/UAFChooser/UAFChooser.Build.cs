// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class UAFChooser : ModuleRules
	{
		public UAFChooser(ReadOnlyTargetRules Target) : base(Target)
		{
			bAllowUETypesInNamespaces = true;
			
			PublicDependencyModuleNames.AddRange(new string[] { "UAF", "Chooser"});
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"PropertyBindingUtils",
					"RigVM",
					"ControlRig",
					"Engine",
					"Chooser",
					"GameplayTags",
					"ProxyTable",
					"UAFAnimGraph",
					"UAFAnimNode", 
					"UAFMirroring",
				}
			);
			
			if (Target.bBuildEditor)
			{
				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"UAFUncookedOnly",
						"UAFEditor",
						"WorkspaceEditor",
						"UAFChooserUncookedOnly"
					}
				);
			}
			
		}
	}
}
