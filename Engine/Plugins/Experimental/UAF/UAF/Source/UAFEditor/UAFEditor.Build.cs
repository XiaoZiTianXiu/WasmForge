// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class UAFEditor : ModuleRules
	{
		public UAFEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"ApplicationCore",
					"Engine",
					"AssetTools",
					"UnrealEd",
					"UAF",
					"UAFUncookedOnly",
					"SlateCore",
					"AnimationCore",
					"AnimGraph",
					"Slate",
					"InputCore",
					"PropertyEditor",
					"RigVM",
					"RigVMEditor",
					"RigVMDeveloper",
					"GraphEditor",
					"ToolWidgets",
					"ToolMenus",
					"AssetDefinition",
					"SourceControl", 
					"KismetWidgets",
					"StructUtilsEditor",
					"BlueprintGraph",	// For K2 Schema
					"DesktopWidgets",
					"ClassViewer",
					"ContentBrowserAssetDataSource",
					"ContentBrowserFileDataSource",
					"SubobjectEditor",
					"Settings",
					"StatusBar",
					"EditorWidgets",
					"WorkspaceEditor",
					"ContentBrowser",
					"ContentBrowserData",
					"DataHierarchyEditor",
					"UniversalObjectLocator",
					"UniversalObjectLocatorEditor",
					"UserAssetTagsEditor",
					"Kismet",
					"AdvancedWidgets", 
					"SceneOutliner",
					"EditorFramework",
					"EditorSubsystem",
					"InteractiveToolsFramework",
					"EditorInteractiveToolsFramework",
					"TraceAnalysis",
					"TraceLog",
					"TraceServices",
					"TraceInsights",
					"RewindDebuggerInterface",
					"GameplayInsights",
					"Projects",
					"Persona",
					"DeveloperSettings",
					"AdvancedPreviewScene",
					"HierarchyTableRuntime",
					"HierarchyTableEditor",
					"HierarchyTableAnimationRuntime",
					"PropertyBindingUtils",
					"CurveEditor",
				}
			);
			
			bAllowUETypesInNamespaces = true; 
		}
	}
}