// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ModularTestFrameworkTests : ModuleRules
{
	public ModularTestFrameworkTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"Json",
			"ModularTestResolver",
			"ModularTestFramework",
			"ModularTestRunner",
			"AutomationMessages",
			"ControlFlows",
			"Projects",
			"Messaging",
			"MessagingCommon",
		});
	}
}
