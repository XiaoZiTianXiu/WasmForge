// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ToolsetRegistryEditor : ModuleRules
{
	public ToolsetRegistryEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		IWYUSupport = IWYUSupport.Full;
		bUseUnity = true;


		PublicDefinitions.Add("WITH_AIASSISTANT_EPIC_INTERNAL=1");


		PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "Private"));

		// Cross-module access to core's private headers + test fixtures, so editor-side
		// production code and tests can include "ToolsetRegistry/Foo.h" and "Tests/Bar.h"
		// without forcing those headers into the public API surface.
		PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "..", "ToolsetRegistry", "Private"));


		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"ToolsetRegistry",
				"AsyncFunctionResult",
			}
			);


		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetRegistry",
				"AssetTools",
				// UE59 compat (mcp-6): built and loadable without AIAssistant, so BeginCaptureStep finds the
				// capture-step provider in an MCP-only editor (UE6 gets it from AIAssistantEditor only).
				"AsyncFunctionResultEditor",
				"BlueprintEditorLibrary",
				"ClassViewer",
				"ContentBrowserData",
				"CoreUObject",
				"DataValidation",
				"DeveloperSettings",
				"EditorFramework",
				"EditorScriptingUtilities",
				"EditorSubsystem",
				"Engine",
				"FileSandboxCore",
				"InterchangeEngine",
				"Json",
				"JsonUtilities",
				"JsonUtilitiesEditor",
				"Kismet",
				"BlueprintGraph",
				"Projects",
				"PropertyEditor",
				"PythonScriptPlugin",
				"SourceControl",
				"SubobjectDataInterface",
				"ToolsetCore",
				"ToolsetRegistryEngine",
				"UnrealEd",
			}
			);
	}
}
