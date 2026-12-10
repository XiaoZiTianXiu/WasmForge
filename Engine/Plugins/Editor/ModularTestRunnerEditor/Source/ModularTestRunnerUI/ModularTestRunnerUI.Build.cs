// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

public class ModularTestRunnerUI : ModuleRules
{
	public ModularTestRunnerUI(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange([
			"SlateCore",
			"ModularTestResolver",
			"ModularTestFramework",
			"AutomationTest"
		]);

		PrivateDependencyModuleNames.AddRange([
			"Core",
			"CoreUObject",
			"Engine",
			"Slate",
			"UnrealEd",
			"InputCore",
			"ModularTestRunner",
			"AutomationController",
			"WorkspaceMenuStructure",
			"Projects",
			"PropertyEditor",
			"ToolMenus",
			"ToolWidgets",
			"ApplicationCore",
			"AIAssistantEditor",
			"AsyncFunctionResult",
			"ToolsetRegistry",
			"ModularTestToolset"
		]);

		// ModularTestToolset.h is a Private header of its own module.
		PrivateIncludePaths.Add(Path.Combine(GetModuleDirectory("ModularTestToolset"), "Private"));
	}
}
