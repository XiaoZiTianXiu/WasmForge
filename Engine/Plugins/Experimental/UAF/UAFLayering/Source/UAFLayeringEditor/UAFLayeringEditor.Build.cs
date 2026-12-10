// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using UnrealBuildTool.Rules;

public class UAFLayeringEditor : ModuleRules
{
	public UAFLayeringEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"Slate",
				"SlateCore",
				"WorkspaceEditor",
				"RigVMDeveloper",
				"UAFUncookedOnly",
				"InputCore"
	
				// ... add other public dependencies that you statically link with here ...
			}
		);
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"UAFAnimGraph",
				"UnrealEd",
				"AssetDefinition",
				"UAFLayering",
				"UAF",
				"RigVM",
				"EditorInteractiveToolsFramework",
				"InteractiveToolsFramework",
				"EditorFramework",
				"UAFEditor",
				"UAFLayeringUncookedOnly", 
				"TraceServices", 
				"TraceAnalysis",
				"TraceLog",
				"TraceInsights",
				"RewindDebuggerInterface",
				"PropertyEditor", 
				"GameplayInsights",
				"UAFAnimNodeEditor",
				"UAFAnimNode"

				// ... add private dependencies that you statically link with here ...	
			}
			);

		

		PrivateIncludePathModuleNames.AddRange(
			new string[]
			{
				"UAFEditor",
			}
		);
	}
}
