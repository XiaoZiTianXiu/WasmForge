// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class UAFUncookedOnly : ModuleRules
	{
		public UAFUncookedOnly(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"RigVM",
					"RigVMDeveloper",
					"UAF",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"BlueprintGraph",	// For K2 schema
					"AnimationCore",
					"AnimGraph",
					"Kismet",
					"Slate",
					"SlateCore",
					"StructUtilsEditor",
					"PropertyBindingUtils",
					"ToolMenus",
					"UniversalObjectLocator", 
					"UniversalObjectLocatorEditor",
					"WorkspaceEditor",
					"MessageLog", 
					"AdvancedWidgets",
				}
			);

			if(Target.bWithLiveCoding)
			{
				PrivateDependencyModuleNames.Add("LiveCoding");
			}
			
			if (Target.bBuildEditor)
			{
				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"UnrealEd",
						"SourceControl",
						"AssetTools",
					}
				);

				PublicDependencyModuleNames.AddRange(
					new string[]
					{
						"WorkspaceEditor",
					}
				);
				
				PrivateIncludePathModuleNames.AddRange(
					new string[]
					{
						"UAFEditor",
					}
				);

				DynamicallyLoadedModuleNames.AddRange(
					new string[]
					{
						"UAFEditor",
					}
				);
			}
		}
	}
}
