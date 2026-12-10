// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class UAFAnimGraphEditor : ModuleRules
	{
		public UAFAnimGraphEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"CoreUObject",
					"Engine",
					"UnrealEd",
					"InputCore",
					"SlateCore",
					"Slate",
					"UAF", 
					"UAFEditor", 
					"UAFUncookedOnly",
					"UAFAnimGraph",
					"UAFAnimGraphUncookedOnly",
					"Settings",
					"StructUtilsEditor",
					"WorkspaceEditor", 
					"EditorWidgets", 
					"MessageLog", 
					"AssetDefinition",
					"RigVM",
					"RigVMDeveloper",
					"ToolMenus", 
					"RigVMEditor",
					"GraphEditor",
					"Persona",
					"PropertyEditor",
					"TraceAnalysis",
					"TraceLog",
					"TraceServices",
					"TraceInsights",
					"RewindDebuggerInterface",
					"GameplayInsights",
					"BlueprintGraph",
					"ToolWidgets",
					"Kismet",
					"DeveloperSettings",
				}
			);
		}
	}
}