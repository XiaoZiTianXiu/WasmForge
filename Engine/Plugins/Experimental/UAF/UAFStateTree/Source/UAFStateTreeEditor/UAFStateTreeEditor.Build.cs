// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class UAFStateTreeEditor : ModuleRules
	{
		public UAFStateTreeEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
				    "UAFStateTree",
				    "MessageLog",
				    "EditorInteractiveToolsFramework",
				    "InteractiveToolsFramework",
				    "EditorFramework",
				    "UAF",
				    "UnrealEd",
				    "AssetDefinition",
					"UAFAnimGraph",
				    "RigVM",
				    "StructUtilsEditor",
				    "PropertyEditor",
					"ToolMenus",
					"UAFAnimNodeEditor",
					"UAFAnimNode"
			    });

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"WorkspaceEditor",
					"StateTreeEditorModule",
					"StateTreeModule",
					"PropertyBindingUtils",
					"UAFStateTreeUncookedOnly",
					"UAFEditor",
					"SlateCore",
					"EditorSubsystem",
					"Engine",
					"Slate",
					"RigVMDeveloper",
					"UAFUncookedOnly"
				}
			);
		}
	}
}