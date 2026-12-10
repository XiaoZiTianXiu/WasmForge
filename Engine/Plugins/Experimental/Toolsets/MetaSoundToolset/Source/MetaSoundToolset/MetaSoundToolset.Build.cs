// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MetaSoundToolset : ModuleRules
{
	public MetaSoundToolset(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// The toolset's structs live in UE::MetaSoundToolset rather than engine-wide type names.
		bAllowUETypesInNamespaces = true;

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetRegistry",
				"AssetTools",
				"AsyncFunctionResult",
				"CQTest",
				"Core",
				"CoreUObject",
				"EditorSubsystem",
				"Engine",
				"Json",
				"MetasoundEditor",
				"MetasoundEngine",
				"MetasoundFrontend",
				"MetasoundGraphCore",
				"Projects",
				"PythonScriptPlugin",
				"ToolsetRegistry",
				"ToolsetRegistryEditor",
				"UnrealEd",
			}
		);
	}
}
