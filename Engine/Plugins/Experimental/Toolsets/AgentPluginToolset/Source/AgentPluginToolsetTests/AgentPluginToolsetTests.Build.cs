// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AgentPluginToolsetTests : ModuleRules
{
	public AgentPluginToolsetTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AgentPluginToolset",
				"AgentPluginToolsetEditor",
				"AsyncFunctionResult",
				"Core",
				"CoreUObject",
				"Settings",
				"Slate",
				"SlateCore",
				"ToolsetRegistry",
			}
		);
	}
}
