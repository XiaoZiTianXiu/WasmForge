// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class WidgetFinder : ModuleRules
{
	public WidgetFinder(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new[]
		{
			"AsyncFunctionResult",
			"Core",
			"CoreUObject",
			"Engine",
			"ToolsetCore",
			"WidgetFinderCore",
		});

		// Editor-only surfacing and traits live in WidgetFinderEditor, which depends on this module, not the reverse.
		PrivateDependencyModuleNames.AddRange(new[]
		{
			"ApplicationCore",
			"InputCore",
			"Json",
			"JsonUtilities",
			"Slate",
			"SlateCore",
			"ToolsetRegistry",
			"WidgetHelper",
		});
	}
}
